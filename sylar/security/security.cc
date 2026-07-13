#include "security.h"
#include "../util.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace sylar
{
namespace security
{

namespace
{

static uint64_t Fnv1a64(const std::string &value)
{
    uint64_t hash = 1469598103934665603ull;
    for (unsigned char c : value)
    {
        hash ^= c;
        hash *= 1099511628211ull;
    }
    return hash;
}

static std::string Hex64(uint64_t value)
{
    std::stringstream ss;
    ss << std::hex << std::setw(16) << std::setfill('0') << value;
    return ss.str();
}

static std::vector<std::string> SplitPath(const std::string &path)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : path)
    {
        if (c == '/')
        {
            if (!cur.empty())
            {
                out.push_back(cur);
                cur.clear();
            }
        }
        else
        {
            cur.push_back(c);
        }
    }
    if (!cur.empty())
    {
        out.push_back(cur);
    }
    return out;
}

static http::HttpStatus StatusFromInt(int status)
{
    switch (status)
    {
    case 400:
        return http::HttpStatus::BAD_REQUEST;
    case 401:
        return http::HttpStatus::UNAUTHORIZED;
    case 403:
        return http::HttpStatus::FORBIDDEN;
    default:
        return http::HttpStatus::UNAUTHORIZED;
    }
}

} // namespace

bool Principal::hasRole(const std::string &role) const
{
    return roles.find(role) != roles.end();
}

bool Principal::hasPermission(const std::string &permission) const
{
    if (permissions.find("*") != permissions.end())
    {
        return true;
    }
    return permissions.find(permission) != permissions.end();
}

std::string Principal::toJson() const
{
    std::stringstream ss;
    ss << "{\"authenticated\":" << (authenticated ? "true" : "false")
       << ",\"subject\":\"" << netservice::JsonEscape(subject)
       << "\",\"tenant_id\":" << tenant_id
       << ",\"user_id\":" << user_id
       << ",\"display_name\":\"" << netservice::JsonEscape(display_name)
       << "\",\"roles\":[";
    bool first = true;
    for (auto &i : roles)
    {
        if (!first)
        {
            ss << ",";
        }
        first = false;
        ss << "\"" << netservice::JsonEscape(i) << "\"";
    }
    ss << "],\"permissions\":[";
    first = true;
    for (auto &i : permissions)
    {
        if (!first)
        {
            ss << ",";
        }
        first = false;
        ss << "\"" << netservice::JsonEscape(i) << "\"";
    }
    ss << "]}";
    return ss.str();
}

AuthResult AuthResult::Success(const Principal &principal)
{
    AuthResult result;
    result.ok = true;
    result.status = 200;
    result.code = "OK";
    result.message = "ok";
    result.principal = principal;
    result.principal.authenticated = true;
    return result;
}

AuthResult AuthResult::Failure(int status, const std::string &code,
                               const std::string &message)
{
    AuthResult result;
    result.ok = false;
    result.status = status;
    result.code = code;
    result.message = message;
    return result;
}

void RbacAuthorizer::grantRole(const std::string &role,
                               const std::string &permission)
{
    Mutex::Lock lock(m_mutex);
    m_rolePermissions[role].insert(permission);
}

void RbacAuthorizer::grantUser(const std::string &subject,
                               const std::string &permission)
{
    Mutex::Lock lock(m_mutex);
    m_userPermissions[subject].insert(permission);
}

void RbacAuthorizer::revokeRole(const std::string &role,
                                const std::string &permission)
{
    Mutex::Lock lock(m_mutex);
    auto it = m_rolePermissions.find(role);
    if (it != m_rolePermissions.end())
    {
        it->second.erase(permission);
    }
}

bool RbacAuthorizer::authorize(const Principal &principal,
                               const std::string &resource,
                               const std::string &action,
                               std::string *reason)
{
    if (!principal.authenticated)
    {
        if (reason)
        {
            *reason = "principal is not authenticated";
        }
        return false;
    }
    std::string permission = makePermission(resource, action);
    std::set<std::string> effective = permissionsFor(principal);
    if (effective.find("*") != effective.end() ||
        effective.find(permission) != effective.end() ||
        principal.permissions.find("*") != principal.permissions.end() ||
        principal.permissions.find(permission) != principal.permissions.end())
    {
        return true;
    }
    if (reason)
    {
        *reason = "missing permission " + permission;
    }
    return false;
}

std::set<std::string> RbacAuthorizer::permissionsFor(const Principal &principal) const
{
    Mutex::Lock lock(m_mutex);
    std::set<std::string> out = principal.permissions;
    for (auto &role : principal.roles)
    {
        auto it = m_rolePermissions.find(role);
        if (it != m_rolePermissions.end())
        {
            out.insert(it->second.begin(), it->second.end());
        }
    }
    auto user = m_userPermissions.find(principal.subject);
    if (user != m_userPermissions.end())
    {
        out.insert(user->second.begin(), user->second.end());
    }
    return out;
}

std::string RbacAuthorizer::makePermission(const std::string &resource,
                                           const std::string &action)
{
    if (resource.empty() || action.empty())
    {
        return resource + action;
    }
    return resource + ":" + action;
}

void ApiKeyAuthenticator::addKey(const std::string &api_key,
                                 const Principal &principal)
{
    Mutex::Lock lock(m_mutex);
    m_keys[api_key] = principal;
}

void ApiKeyAuthenticator::removeKey(const std::string &api_key)
{
    Mutex::Lock lock(m_mutex);
    m_keys.erase(api_key);
}

AuthResult ApiKeyAuthenticator::authenticate(const Credential &credential)
{
    if (credential.type != Credential::API_KEY)
    {
        return AuthResult::Failure(401, "UNSUPPORTED_CREDENTIAL",
                                   "api key credential required");
    }
    Mutex::Lock lock(m_mutex);
    auto it = m_keys.find(credential.value);
    if (it == m_keys.end())
    {
        return AuthResult::Failure(401, "INVALID_API_KEY", "invalid api key");
    }
    return AuthResult::Success(it->second);
}

void BearerTokenAuthenticator::addToken(const std::string &token,
                                        const Principal &principal,
                                        uint64_t expires_at_ms)
{
    Mutex::Lock lock(m_mutex);
    Entry entry;
    entry.principal = principal;
    entry.expires_at_ms = expires_at_ms;
    m_tokens[token] = entry;
}

void BearerTokenAuthenticator::revokeToken(const std::string &token)
{
    Mutex::Lock lock(m_mutex);
    m_tokens.erase(token);
}

bool BearerTokenAuthenticator::hasToken(const std::string &token) const
{
    Mutex::Lock lock(m_mutex);
    return m_tokens.find(token) != m_tokens.end();
}

AuthResult BearerTokenAuthenticator::authenticate(const Credential &credential)
{
    if (credential.type != Credential::BEARER)
    {
        return AuthResult::Failure(401, "UNSUPPORTED_CREDENTIAL",
                                   "bearer token credential required");
    }
    Mutex::Lock lock(m_mutex);
    auto it = m_tokens.find(credential.value);
    if (it == m_tokens.end())
    {
        return AuthResult::Failure(401, "INVALID_TOKEN", "invalid token");
    }
    uint64_t now = sylar::GetCurrentMS();
    if (it->second.expires_at_ms && it->second.expires_at_ms < now)
    {
        m_tokens.erase(it);
        return AuthResult::Failure(401, "TOKEN_EXPIRED", "token expired");
    }
    return AuthResult::Success(it->second.principal);
}

SignatureVerifier::SignatureVerifier()
{
}

void SignatureVerifier::setSecretLookup(SecretLookup lookup)
{
    Mutex::Lock lock(m_mutex);
    m_lookup = lookup;
}

void SignatureVerifier::addSecret(const std::string &key_id,
                                  const std::string &secret)
{
    Mutex::Lock lock(m_mutex);
    m_staticSecrets[key_id] = secret;
}

std::string SignatureVerifier::sign(const std::string &secret,
                                    const std::string &timestamp,
                                    const std::string &nonce,
                                    const std::string &method,
                                    const std::string &path,
                                    const std::string &body) const
{
    std::string canonical = secret + "\n" + timestamp + "\n" + nonce + "\n" +
                            method + "\n" + path + "\n" + body;
    uint64_t a = Fnv1a64(canonical);
    uint64_t b = Fnv1a64(canonical + "#" + secret);
    return Hex64(a) + Hex64(b);
}

AuthResult SignatureVerifier::verify(const Credential &credential,
                                     Principal *principal)
{
    if (credential.type != Credential::SIGNATURE)
    {
        return AuthResult::Failure(401, "UNSUPPORTED_CREDENTIAL",
                                   "signature credential required");
    }
    if (credential.key_id.empty() || credential.timestamp.empty() ||
        credential.nonce.empty() || credential.signature.empty())
    {
        return AuthResult::Failure(400, "BAD_SIGNATURE_HEADERS",
                                   "missing signature headers");
    }
    uint64_t now = sylar::GetCurrentMS();
    uint64_t ts = 0;
    try
    {
        ts = std::stoull(credential.timestamp);
    }
    catch (...)
    {
        return AuthResult::Failure(400, "BAD_SIGNATURE_TIMESTAMP",
                                   "invalid signature timestamp");
    }
    uint64_t delta = now > ts ? now - ts : ts - now;
    if (delta > m_allowedSkewMs)
    {
        return AuthResult::Failure(401, "SIGNATURE_EXPIRED",
                                   "signature timestamp outside allowed skew");
    }

    std::string secret;
    if (!lookupSecret(credential.key_id, &secret))
    {
        return AuthResult::Failure(401, "UNKNOWN_SIGNATURE_KEY",
                                   "unknown signature key");
    }
    std::string expected = sign(secret, credential.timestamp, credential.nonce,
                                credential.method, credential.path,
                                credential.body);
    if (expected != credential.signature)
    {
        return AuthResult::Failure(401, "INVALID_SIGNATURE",
                                   "invalid signature");
    }

    {
        Mutex::Lock lock(m_mutex);
        pruneReplayCache(now);
        std::string key = replayKey(credential);
        if (m_seenNonces.find(key) != m_seenNonces.end())
        {
            return AuthResult::Failure(401, "SIGNATURE_REPLAY",
                                       "signature nonce already used");
        }
        m_seenNonces[key] = now;
    }

    if (principal)
    {
        principal->subject = credential.key_id;
        principal->authenticated = true;
    }
    Principal p;
    p.subject = credential.key_id;
    p.authenticated = true;
    return AuthResult::Success(principal ? *principal : p);
}

void SignatureVerifier::pruneReplayCache(uint64_t now_ms)
{
    for (auto it = m_seenNonces.begin(); it != m_seenNonces.end();)
    {
        if (it->second + m_replayWindowMs < now_ms)
        {
            it = m_seenNonces.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

bool SignatureVerifier::lookupSecret(const std::string &key_id,
                                     std::string *secret) const
{
    SecretLookup lookup;
    {
        Mutex::Lock lock(m_mutex);
        auto it = m_staticSecrets.find(key_id);
        if (it != m_staticSecrets.end())
        {
            if (secret)
            {
                *secret = it->second;
            }
            return true;
        }
        lookup = m_lookup;
    }
    if (lookup)
    {
        return lookup(key_id, secret);
    }
    return false;
}

std::string SignatureVerifier::replayKey(const Credential &credential) const
{
    return credential.key_id + ":" + credential.nonce;
}

SignatureAuthenticator::SignatureAuthenticator(SignatureVerifier::ptr verifier)
    : m_verifier(verifier ? verifier : SignatureVerifier::ptr(new SignatureVerifier))
{
}

void SignatureAuthenticator::setPrincipalLookup(PrincipalLookup lookup)
{
    m_lookup = lookup;
}

AuthResult SignatureAuthenticator::authenticate(const Credential &credential)
{
    Principal principal;
    if (m_lookup)
    {
        m_lookup(credential.key_id, &principal);
    }
    AuthResult result = m_verifier->verify(credential, &principal);
    if (result.ok && m_lookup)
    {
        Principal loaded;
        if (m_lookup(credential.key_id, &loaded))
        {
            result.principal = loaded;
            result.principal.authenticated = true;
        }
    }
    return result;
}

void SecurityMiddleware::addAuthenticator(IAuthenticator::ptr authenticator)
{
    if (!authenticator)
    {
        return;
    }
    Mutex::Lock lock(m_mutex);
    m_authenticators.push_back(authenticator);
}

void SecurityMiddleware::setAuthorizer(IAuthorizer::ptr authorizer)
{
    Mutex::Lock lock(m_mutex);
    m_authorizer = authorizer;
}

void SecurityMiddleware::addPublicPath(const std::string &pattern)
{
    RoutePolicy policy;
    policy.pattern = pattern;
    policy.public_access = true;
    Mutex::Lock lock(m_mutex);
    m_policies.push_back(policy);
}

void SecurityMiddleware::require(const std::string &pattern,
                                 const std::string &resource,
                                 const std::string &action)
{
    RoutePolicy policy;
    policy.pattern = pattern;
    policy.resource = resource;
    policy.action = action;
    policy.public_access = false;
    Mutex::Lock lock(m_mutex);
    m_policies.push_back(policy);
}

bool SecurityMiddleware::isPublicPath(const std::string &path) const
{
    Mutex::Lock lock(m_mutex);
    for (auto &i : m_policies)
    {
        if (i.public_access && patternMatch(i.pattern, path))
        {
            return true;
        }
    }
    return false;
}

netservice::HttpService::Middleware SecurityMiddleware::toMiddleware()
{
    return [this](netservice::Context::ptr ctx,
                  netservice::HttpService::Next next) {
        return handle(ctx, next) ? 0 : 0;
    };
}

bool SecurityMiddleware::GetPrincipal(netservice::Context::ptr ctx,
                                      Principal &principal)
{
    return ctx && ctx->getAttributeEx<Principal>("security.principal",
                                                 principal);
}

void SecurityMiddleware::SetPrincipal(netservice::Context::ptr ctx,
                                      const Principal &principal)
{
    if (!ctx)
    {
        return;
    }
    ctx->setAttributeEx<Principal>("security.principal", principal);
    ctx->setAttribute("security.subject", principal.subject);
    ctx->setAttribute("security.tenant_id", std::to_string(principal.tenant_id));
    ctx->setAttribute("security.user_id", std::to_string(principal.user_id));
}

std::string SecurityMiddleware::JsonError(int status, const std::string &code,
                                          const std::string &message,
                                          const std::string &trace_id)
{
    std::stringstream ss;
    ss << "{\"success\":false,\"error\":{\"status\":" << status
       << ",\"code\":\"" << netservice::JsonEscape(code)
       << "\",\"message\":\"" << netservice::JsonEscape(message)
       << "\",\"trace_id\":\"" << netservice::JsonEscape(trace_id)
       << "\"}}";
    return ss.str();
}

bool SecurityMiddleware::handle(netservice::Context::ptr ctx,
                                const netservice::HttpService::Next &next)
{
    std::string path = ctx->getRequest()->getPath();
    RoutePolicy policy = findPolicy(path);
    if (policy.public_access || isPublicPath(path))
    {
        next();
        return true;
    }

    std::vector<IAuthenticator::ptr> authenticators;
    IAuthorizer::ptr authorizer;
    {
        Mutex::Lock lock(m_mutex);
        authenticators = m_authenticators;
        authorizer = m_authorizer;
    }
    Credential credential = extractCredential(ctx);
    if (credential.type == Credential::UNKNOWN)
    {
        writeError(ctx, http::HttpStatus::UNAUTHORIZED, "MISSING_CREDENTIAL",
                   "missing credential");
        return false;
    }

    AuthResult last = AuthResult::Failure(401, "UNAUTHORIZED", "unauthorized");
    for (auto &authenticator : authenticators)
    {
        if (!authenticator)
        {
            continue;
        }
        AuthResult result = authenticator->authenticate(credential);
        if (!result.ok &&
            result.code == "UNSUPPORTED_CREDENTIAL")
        {
            continue;
        }
        last = result;
        if (result.ok)
        {
            SetPrincipal(ctx, result.principal);
            if (authorizer && !policy.resource.empty())
            {
                std::string reason;
                if (!authorizer->authorize(result.principal, policy.resource,
                                           policy.action, &reason))
                {
                    writeError(ctx, http::HttpStatus::FORBIDDEN,
                               "FORBIDDEN", reason);
                    return false;
                }
            }
            next();
            return true;
        }
    }

    writeError(ctx, StatusFromInt(last.status), last.code, last.message);
    return false;
}

Credential SecurityMiddleware::extractCredential(netservice::Context::ptr ctx) const
{
    Credential credential;
    auto req = ctx->getRequest();
    std::string authorization = req->getHeader("Authorization");
    if (authorization.rfind("Bearer ", 0) == 0)
    {
        credential.type = Credential::BEARER;
        credential.value = authorization.substr(7);
        return credential;
    }
    std::string api_key = req->getHeader("X-API-Key");
    if (!api_key.empty())
    {
        credential.type = Credential::API_KEY;
        credential.value = api_key;
        return credential;
    }
    std::string key_id = req->getHeader("X-Signature-Key");
    std::string signature = req->getHeader("X-Signature");
    if (!key_id.empty() || !signature.empty())
    {
        credential.type = Credential::SIGNATURE;
        credential.key_id = key_id;
        credential.timestamp = req->getHeader("X-Signature-Timestamp");
        credential.nonce = req->getHeader("X-Signature-Nonce");
        credential.signature = signature;
        credential.method = http::HttpMethodToString(req->getMethod());
        credential.path = req->getPath();
        credential.body = req->getBody();
        return credential;
    }
    return credential;
}

RoutePolicy SecurityMiddleware::findPolicy(const std::string &path) const
{
    Mutex::Lock lock(m_mutex);
    RoutePolicy best;
    size_t best_len = 0;
    for (auto &policy : m_policies)
    {
        if (patternMatch(policy.pattern, path) && policy.pattern.size() >= best_len)
        {
            best = policy;
            best_len = policy.pattern.size();
        }
    }
    return best;
}

bool SecurityMiddleware::patternMatch(const std::string &pattern,
                                      const std::string &path) const
{
    if (pattern.empty() || pattern == "*")
    {
        return true;
    }
    if (pattern == path)
    {
        return true;
    }
    if (pattern.size() > 1 && pattern.back() == '*')
    {
        return path.rfind(pattern.substr(0, pattern.size() - 1), 0) == 0;
    }
    std::vector<std::string> ps = SplitPath(pattern);
    std::vector<std::string> xs = SplitPath(path);
    if (ps.size() != xs.size())
    {
        return false;
    }
    for (size_t i = 0; i < ps.size(); ++i)
    {
        if (ps[i] == "*" || (ps[i].size() > 1 && ps[i][0] == ':') ||
            (ps[i].size() > 2 && ps[i].front() == '{' && ps[i].back() == '}'))
        {
            continue;
        }
        if (ps[i] != xs[i])
        {
            return false;
        }
    }
    return true;
}

void SecurityMiddleware::writeError(netservice::Context::ptr ctx,
                                    http::HttpStatus status,
                                    const std::string &code,
                                    const std::string &message) const
{
    ctx->json(status, JsonError((int)status, code, message, ctx->getTraceId()));
}

std::string HashPassword(const std::string &password, const std::string &salt)
{
    return Hex64(Fnv1a64("pwd:" + salt + ":" + password)) +
           Hex64(Fnv1a64(password + ":" + salt + ":sylar"));
}

bool VerifyPassword(const std::string &password, const std::string &salt,
                    const std::string &hash)
{
    return HashPassword(password, salt) == hash;
}

std::string GenerateToken(const std::string &subject, uint64_t seed)
{
    uint64_t now = sylar::GetCurrentUS();
    std::string base = subject + ":" + std::to_string(now) + ":" +
                       std::to_string(seed);
    return "tok_" + Hex64(Fnv1a64(base)) + Hex64(Fnv1a64(base + "#"));
}

} // namespace security
} // namespace sylar
