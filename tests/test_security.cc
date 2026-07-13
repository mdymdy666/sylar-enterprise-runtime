#include "../sylar/security/security.h"
/*
 * 学习说明：test_security 覆盖 Principal、RBAC、API key、Bearer token、签名过期和防重放。
 * 它帮助读者区分认证 authenticate 和授权 authorize 两个阶段。
 */

#include <assert.h>

static sylar::netservice::Context::ptr make_ctx(const std::string &path,
                                                sylar::http::HttpMethod method)
{
    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    req->setPath(path);
    req->setMethod(method);
    return sylar::netservice::Context::ptr(
        new sylar::netservice::Context(req, rsp, nullptr));
}

static sylar::security::Principal make_admin()
{
    sylar::security::Principal p;
    p.authenticated = true;
    p.subject = "admin@example.com";
    p.tenant_id = 1;
    p.user_id = 7;
    p.display_name = "Admin";
    p.roles.insert("admin");
    return p;
}

void test_bearer_and_rbac()
{
    sylar::security::Principal admin = make_admin();
    sylar::security::BearerTokenAuthenticator::ptr bearer(
        new sylar::security::BearerTokenAuthenticator);
    bearer->addToken("good", admin, sylar::GetCurrentMS() + 60000);

    sylar::security::Credential c;
    c.type = sylar::security::Credential::BEARER;
    c.value = "good";
    auto result = bearer->authenticate(c);
    assert(result.ok);
    assert(result.principal.subject == admin.subject);

    c.value = "bad";
    result = bearer->authenticate(c);
    assert(!result.ok);
    assert(result.status == 401);

    bearer->addToken("expired", admin, sylar::GetCurrentMS() - 1);
    c.value = "expired";
    result = bearer->authenticate(c);
    assert(!result.ok);
    assert(result.code == "TOKEN_EXPIRED");
    assert(!bearer->hasToken("expired"));

    sylar::security::RbacAuthorizer::ptr rbac(
        new sylar::security::RbacAuthorizer);
    std::string reason;
    assert(!rbac->authorize(admin, "orders", "read", &reason));
    assert(reason.find("orders:read") != std::string::npos);
    rbac->grantRole("admin", "orders:read");
    assert(rbac->authorize(admin, "orders", "read", &reason));
}

void test_security_middleware()
{
    sylar::netservice::HttpService service;
    sylar::security::SecurityMiddleware middleware;

    sylar::security::BearerTokenAuthenticator::ptr bearer(
        new sylar::security::BearerTokenAuthenticator);
    bearer->addToken("good", make_admin(), sylar::GetCurrentMS() + 60000);
    middleware.addAuthenticator(bearer);

    sylar::security::RbacAuthorizer::ptr rbac(
        new sylar::security::RbacAuthorizer);
    rbac->grantRole("admin", "orders:read");
    middleware.setAuthorizer(rbac);
    middleware.addPublicPath("/public");
    middleware.require("/secure", "orders", "read");
    middleware.require("/denied", "orders", "write");

    service.addMiddleware(middleware.toMiddleware());
    service.getRouter()->addGet("/public", [](sylar::netservice::Context::ptr ctx) {
        ctx->json(sylar::http::HttpStatus::OK, "{\"public\":true}");
        return 0;
    });
    service.getRouter()->addGet("/secure", [](sylar::netservice::Context::ptr ctx) {
        sylar::security::Principal p;
        assert(sylar::security::SecurityMiddleware::GetPrincipal(ctx, p));
        assert(p.subject == "admin@example.com");
        ctx->json(sylar::http::HttpStatus::OK, p.toJson());
        return 0;
    });
    service.getRouter()->addGet("/denied", [](sylar::netservice::Context::ptr ctx) {
        ctx->json(sylar::http::HttpStatus::OK, "{}");
        return 0;
    });

    auto ctx = make_ctx("/public", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::OK);

    ctx = make_ctx("/secure", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::UNAUTHORIZED);

    ctx = make_ctx("/secure", sylar::http::HttpMethod::GET);
    ctx->getRequest()->setHeader("Authorization", "Bearer good");
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::OK);

    ctx = make_ctx("/denied", sylar::http::HttpMethod::GET);
    ctx->getRequest()->setHeader("Authorization", "Bearer good");
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::FORBIDDEN);
}

void test_signature_expiry_and_replay()
{
    sylar::security::SignatureVerifier::ptr verifier(
        new sylar::security::SignatureVerifier);
    verifier->setAllowedSkewMs(1000);
    verifier->addSecret("robot", "secret");

    sylar::security::Credential c;
    c.type = sylar::security::Credential::SIGNATURE;
    c.key_id = "robot";
    c.timestamp = std::to_string(sylar::GetCurrentMS());
    c.nonce = "n1";
    c.method = "POST";
    c.path = "/api/orders";
    c.body = "{\"x\":1}";
    c.signature = verifier->sign("secret", c.timestamp, c.nonce,
                                 c.method, c.path, c.body);
    auto result = verifier->verify(c);
    assert(result.ok);

    result = verifier->verify(c);
    assert(!result.ok);
    assert(result.code == "SIGNATURE_REPLAY");

    c.nonce = "n2";
    c.timestamp = std::to_string(sylar::GetCurrentMS() - 5000);
    c.signature = verifier->sign("secret", c.timestamp, c.nonce,
                                 c.method, c.path, c.body);
    result = verifier->verify(c);
    assert(!result.ok);
    assert(result.code == "SIGNATURE_EXPIRED");
}

void test_signature_dynamic_secret_lookup()
{
    sylar::security::SignatureVerifier::ptr verifier(
        new sylar::security::SignatureVerifier);
    verifier->setAllowedSkewMs(1000);

    bool lookup_called = false;
    verifier->setSecretLookup([&lookup_called](const std::string &key_id,
                                                std::string *secret) {
        lookup_called = true;
        if (key_id != "dynamic-robot")
        {
            return false;
        }
        if (secret)
        {
            *secret = "dynamic-secret";
        }
        return true;
    });

    sylar::security::Credential c;
    c.type = sylar::security::Credential::SIGNATURE;
    c.key_id = "dynamic-robot";
    c.timestamp = std::to_string(sylar::GetCurrentMS());
    c.nonce = "dynamic-n1";
    c.method = "GET";
    c.path = "/api/health";
    c.body = "";
    c.signature = verifier->sign("dynamic-secret", c.timestamp, c.nonce,
                                 c.method, c.path, c.body);

    sylar::security::Principal principal;
    auto result = verifier->verify(c, &principal);
    assert(result.ok);
    assert(lookup_called);
    assert(principal.subject == "dynamic-robot");

    lookup_called = false;
    c.key_id = "missing-robot";
    c.nonce = "dynamic-n2";
    c.timestamp = std::to_string(sylar::GetCurrentMS());
    c.signature = verifier->sign("dynamic-secret", c.timestamp, c.nonce,
                                 c.method, c.path, c.body);
    result = verifier->verify(c);
    assert(!result.ok);
    assert(result.code == "UNKNOWN_SIGNATURE_KEY");
    assert(lookup_called);
}

int main()
{
    test_bearer_and_rbac();
    test_security_middleware();
    test_signature_expiry_and_replay();
    test_signature_dynamic_secret_lookup();
    return 0;
}
