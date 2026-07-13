#include "../sylar/sylar.h"

#include <assert.h>
#include <memory>
#include <set>
#include <string>

namespace
{

class TokenPolicyFilter : public sylar::netservice::IHttpFilter
{
public:
    typedef std::shared_ptr<TokenPolicyFilter> ptr;

    explicit TokenPolicyFilter(const std::set<std::string> &tokens)
        : m_tokens(tokens)
    {
    }

    bool before(sylar::netservice::Context::ptr ctx) override
    {
        const std::string token = ctx->getHeader("X-Access-Token");
        {
            sylar::Mutex::Lock lock(m_mutex);
            ++m_seen;
        }

        if (m_tokens.find(token) == m_tokens.end())
        {
            ctx->json(sylar::http::HttpStatus::UNAUTHORIZED,
                      sylar::netservice::MakeJsonError(401, "invalid token",
                                                       ctx->getTraceId()));
            return false;
        }

        ctx->setAttribute("user.auth", "ok");
        ctx->setAttribute("user.token", token);
        ctx->setAttributeEx<std::string>("user.role", "tenant_admin");
        return true;
    }

    void after(sylar::netservice::Context::ptr ctx, int32_t result) override
    {
        (void)result;
        ctx->setHeader("X-Policy-Checked", "1");
    }

    uint64_t getSeen()
    {
        sylar::Mutex::Lock lock(m_mutex);
        return m_seen;
    }

private:
    sylar::Mutex m_mutex;
    std::set<std::string> m_tokens;
    uint64_t m_seen = 0;
};

class TenantHelloRoutes
{
public:
    explicit TenantHelloRoutes(const std::string &prefix)
        : m_prefix(prefix)
    {
    }

    void registerTo(sylar::netservice::Router::ptr router) const
    {
        router->addGet(m_prefix + "/{tenant}/hello/:name",
                       [](sylar::netservice::Context::ptr ctx) {
                           assert(ctx->getAttribute("user.auth") == "ok");
                           std::string body = "{\"tenant\":\"" +
                                              sylar::netservice::JsonEscape(
                                                  ctx->getRouteParam("tenant")) +
                                              "\",\"name\":\"" +
                                              sylar::netservice::JsonEscape(
                                                  ctx->getRouteParam("name")) +
                                              "\",\"token\":\"" +
                                              sylar::netservice::JsonEscape(
                                                  ctx->getAttribute("user.token")) +
                                              "\"}";
                           ctx->json(sylar::http::HttpStatus::OK, body);
                           return 0;
                       },
                       "tenant_hello");
    }

private:
    std::string m_prefix;
};

sylar::netservice::Context::ptr make_context(const std::string &path,
                                             const std::string &token)
{
    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    req->setMethod(sylar::http::HttpMethod::GET);
    req->setPath(path);
    if (!token.empty())
    {
        req->setHeader("X-Access-Token", token);
    }
    return sylar::netservice::Context::ptr(
        new sylar::netservice::Context(req, rsp, nullptr));
}

} // namespace

int main()
{
    sylar::InitUtil();

    sylar::netservice::HttpService service;
    TokenPolicyFilter::ptr policy(
        new TokenPolicyFilter(std::set<std::string>{"token-a"}));
    service.addFilter(policy);

    sylar::netservice::HttpService::MiddlewareSpec audit;
    audit.name = "user.audit";
    audit.order = 100;
    audit.middleware = [](sylar::netservice::Context::ptr ctx,
                          sylar::netservice::HttpService::Next next) {
        ctx->setAttribute("user.audit", "visited");
        return next();
    };
    assert(service.addMiddleware(audit));

    sylar::netservice::RouteGroup api = service.group("/api");
    assert(api.addGet("/{tenant}/hello/:name",
                      [](sylar::netservice::Context::ptr ctx) {
                          assert(ctx->getAttribute("user.auth") == "ok");
                          assert(ctx->getAttribute("user.audit") == "visited");
                          std::string role;
                          assert(ctx->getAttributeEx<std::string>("user.role",
                                                                  role));
                          std::string body = "{\"tenant\":\"" +
                                             sylar::netservice::JsonEscape(
                                                 ctx->getRouteParam("tenant")) +
                                             "\",\"name\":\"" +
                                             sylar::netservice::JsonEscape(
                                                 ctx->getRouteParam("name")) +
                                             "\",\"role\":\"" +
                                             sylar::netservice::JsonEscape(role) +
                                             "\"}";
                          ctx->json(sylar::http::HttpStatus::OK, body);
                          return 0;
                      },
                      "tenant_hello"));

    auto ok = make_context("/api/acme/hello/alice", "token-a");
    assert(service.handle(ok) == 0);
    assert(ok->getResponse()->getStatus() == sylar::http::HttpStatus::OK);
    assert(ok->getResponse()->getBody().find("\"tenant\":\"acme\"") !=
           std::string::npos);
    assert(ok->getResponse()->getBody().find("\"name\":\"alice\"") !=
           std::string::npos);
    assert(ok->getResponse()->getHeader("X-Policy-Checked") == "1");

    auto denied = make_context("/api/acme/hello/bob", "wrong-token");
    assert(service.handle(denied) == 0);
    assert(denied->getResponse()->getStatus() ==
           sylar::http::HttpStatus::UNAUTHORIZED);
    assert(denied->getResponse()->getBody().find("invalid token") !=
           std::string::npos);
    assert(denied->getResponse()->getHeader("X-Policy-Checked") == "1");

    assert(policy->getSeen() == 2);
    return 0;
}
