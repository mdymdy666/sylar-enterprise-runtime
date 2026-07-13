#ifndef SYLAR_SECURITY_SECURITY_H
#define SYLAR_SECURITY_SECURITY_H

#include "../netservice/netservice.h"
#include "../thread.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/security 是应用级认证与授权层。
 *
 * 解决的问题：
 * - HTTP/RPC/企业应用需要统一 Principal、Credential、认证器、授权器和 401/403 JSON 响应。
 * - 原 sylar 网络层不关心用户身份，本模块把身份放入 netservice::Context。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 netservice 和 Mutex。
 * - 上层由 Enterprise Ops 登录、controller 权限校验、admin 路由保护和安全测试使用。
 *
 * 主要调用链：
 * - SecurityMiddleware -> extractCredential -> IAuthenticator::authenticate -> IAuthorizer::authorize。
 * - AuthService 登录成功 -> BearerTokenAuthenticator::addToken -> 后续请求 Authorization: Bearer。
 *
 * 已知边界：
 * - HashPassword/GenerateToken 是本地验证用简化实现，不是生产级密码学。
 * - Bearer token 保存在进程内，服务重启后失效；生产应接入集中式 session/token 存储。
 */
namespace sylar
{
namespace security
{

// Principal 是认证后的主体快照，包含租户、用户、角色、权限和扩展属性。
struct Principal
{
    typedef std::shared_ptr<Principal> ptr;

    bool authenticated = false;
    std::string subject;
    int64_t tenant_id = 0;
    int64_t user_id = 0;
    std::string display_name;
    std::set<std::string> roles;
    std::set<std::string> permissions;
    std::map<std::string, std::string> attributes;

    bool hasRole(const std::string &role) const;
    bool hasPermission(const std::string &permission) const;
    std::string toJson() const;
};

// Credential 是从 HTTP/RPC 请求提取出的凭证载体，可表示 Bearer、API key 或签名请求。
struct Credential
{
    enum Type
    {
        UNKNOWN = 0,
        BEARER,
        API_KEY,
        SIGNATURE
    };

    Type type = UNKNOWN;
    std::string value;
    std::string key_id;
    std::string timestamp;
    std::string nonce;
    std::string signature;
    std::string method;
    std::string path;
    std::string body;
};

struct AuthResult
{
    bool ok = false;
    int status = 401;
    std::string code = "UNAUTHORIZED";
    std::string message = "unauthorized";
    Principal principal;

    static AuthResult Success(const Principal &principal);
    static AuthResult Failure(int status, const std::string &code,
                              const std::string &message);
};

// IAuthenticator 是认证器接口，只回答“凭证是否能换成 Principal”。
class IAuthenticator
{
public:
    typedef std::shared_ptr<IAuthenticator> ptr;
    virtual ~IAuthenticator() {}

    virtual AuthResult authenticate(const Credential &credential) = 0;
};

// IAuthorizer 是授权器接口，只回答“某 Principal 能否对资源执行动作”。
class IAuthorizer
{
public:
    typedef std::shared_ptr<IAuthorizer> ptr;
    virtual ~IAuthorizer() {}

    virtual bool authorize(const Principal &principal,
                           const std::string &resource,
                           const std::string &action,
                           std::string *reason = nullptr) = 0;
};

/*
 * RbacAuthorizer 实现角色/用户权限判断。
 * grant/revoke 由管理或初始化路径调用，authorize 是请求热路径，内部用 Mutex 保护权限表。
 */
class RbacAuthorizer : public IAuthorizer
{
public:
    typedef std::shared_ptr<RbacAuthorizer> ptr;

    void grantRole(const std::string &role, const std::string &permission);
    void grantUser(const std::string &subject, const std::string &permission);
    void revokeRole(const std::string &role, const std::string &permission);
    bool authorize(const Principal &principal, const std::string &resource,
                   const std::string &action,
                   std::string *reason = nullptr) override;
    std::set<std::string> permissionsFor(const Principal &principal) const;

private:
    static std::string makePermission(const std::string &resource,
                                      const std::string &action);

private:
    mutable Mutex m_mutex;
    std::map<std::string, std::set<std::string>> m_rolePermissions;
    std::map<std::string, std::set<std::string>> m_userPermissions;
};

// ApiKeyAuthenticator 用于服务间或脚本访问的静态 key 认证，key 表在进程内维护。
class ApiKeyAuthenticator : public IAuthenticator
{
public:
    typedef std::shared_ptr<ApiKeyAuthenticator> ptr;

    void addKey(const std::string &api_key, const Principal &principal);
    void removeKey(const std::string &api_key);
    AuthResult authenticate(const Credential &credential) override;

private:
    mutable Mutex m_mutex;
    std::map<std::string, Principal> m_keys;
};

/*
 * BearerTokenAuthenticator 管理登录后颁发的进程内 token。
 * authenticate 会检查过期时间并清理过期 token，避免无界保存失效会话。
 */
class BearerTokenAuthenticator : public IAuthenticator
{
public:
    typedef std::shared_ptr<BearerTokenAuthenticator> ptr;

    void addToken(const std::string &token, const Principal &principal,
                  uint64_t expires_at_ms = 0);
    void revokeToken(const std::string &token);
    bool hasToken(const std::string &token) const;
    AuthResult authenticate(const Credential &credential) override;

private:
    struct Entry
    {
        Principal principal;
        uint64_t expires_at_ms = 0;
    };

private:
    mutable Mutex m_mutex;
    std::map<std::string, Entry> m_tokens;
};

/*
 * SignatureVerifier 校验带 timestamp/nonce/signature 的请求。
 * 它维护 replay cache 防重放；生产环境应替换为更严格的签名算法和密钥管理。
 */
class SignatureVerifier
{
public:
    typedef std::shared_ptr<SignatureVerifier> ptr;
    typedef std::function<bool(const std::string &, std::string *)> SecretLookup;

    SignatureVerifier();

    void setSecretLookup(SecretLookup lookup);
    void addSecret(const std::string &key_id, const std::string &secret);
    void setAllowedSkewMs(uint64_t value) { m_allowedSkewMs = value; }
    void setReplayWindowMs(uint64_t value) { m_replayWindowMs = value; }
    std::string sign(const std::string &secret, const std::string &timestamp,
                     const std::string &nonce, const std::string &method,
                     const std::string &path, const std::string &body) const;
    AuthResult verify(const Credential &credential, Principal *principal = nullptr);
    void pruneReplayCache(uint64_t now_ms);

private:
    bool lookupSecret(const std::string &key_id, std::string *secret) const;
    std::string replayKey(const Credential &credential) const;

private:
    mutable Mutex m_mutex;
    SecretLookup m_lookup;
    std::map<std::string, std::string> m_staticSecrets;
    std::map<std::string, uint64_t> m_seenNonces;
    uint64_t m_allowedSkewMs = 300000;
    uint64_t m_replayWindowMs = 600000;
};

class SignatureAuthenticator : public IAuthenticator
{
public:
    typedef std::shared_ptr<SignatureAuthenticator> ptr;
    typedef std::function<bool(const std::string &, Principal *)> PrincipalLookup;

    explicit SignatureAuthenticator(SignatureVerifier::ptr verifier = nullptr);

    void setPrincipalLookup(PrincipalLookup lookup);
    SignatureVerifier::ptr getVerifier() const { return m_verifier; }
    AuthResult authenticate(const Credential &credential) override;

private:
    SignatureVerifier::ptr m_verifier;
    PrincipalLookup m_lookup;
};

struct RoutePolicy
{
    std::string pattern;
    std::string resource;
    std::string action;
    bool public_access = false;
};

/*
 * SecurityMiddleware 是 netservice 中间件。
 * 它根据路径策略决定公共访问、认证和授权，并把 Principal 写入 Context 供 controller 使用。
 */
class SecurityMiddleware
{
public:
    typedef std::shared_ptr<SecurityMiddleware> ptr;

    void addAuthenticator(IAuthenticator::ptr authenticator);
    void setAuthorizer(IAuthorizer::ptr authorizer);
    void addPublicPath(const std::string &pattern);
    void require(const std::string &pattern, const std::string &resource,
                 const std::string &action);
    bool isPublicPath(const std::string &path) const;
    netservice::HttpService::Middleware toMiddleware();

    static bool GetPrincipal(netservice::Context::ptr ctx, Principal &principal);
    static void SetPrincipal(netservice::Context::ptr ctx,
                             const Principal &principal);
    static std::string JsonError(int status, const std::string &code,
                                 const std::string &message,
                                 const std::string &trace_id);

private:
    bool handle(netservice::Context::ptr ctx,
                const netservice::HttpService::Next &next);
    Credential extractCredential(netservice::Context::ptr ctx) const;
    RoutePolicy findPolicy(const std::string &path) const;
    bool patternMatch(const std::string &pattern, const std::string &path) const;
    void writeError(netservice::Context::ptr ctx, http::HttpStatus status,
                    const std::string &code,
                    const std::string &message) const;

private:
    mutable Mutex m_mutex;
    std::vector<IAuthenticator::ptr> m_authenticators;
    IAuthorizer::ptr m_authorizer;
    std::vector<RoutePolicy> m_policies;
};

std::string HashPassword(const std::string &password, const std::string &salt);
bool VerifyPassword(const std::string &password, const std::string &salt,
                    const std::string &hash);
std::string GenerateToken(const std::string &subject, uint64_t seed = 0);

} // namespace security
} // namespace sylar

#endif
