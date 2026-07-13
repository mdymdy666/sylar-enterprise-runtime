#include "controllers.h"
#include "controller_utils.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterAuthRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();

    router->addPost("/api/auth/login", [&ctx](sylar::netservice::Context::ptr c) {
        dto::Json body;
        std::string error;
        if (!dto::ParseBody(c, body, &error))
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST, "BAD_JSON", error);
            return 0;
        }
        std::string username = body.value("username", "");
        std::string password = body.value("password", "");
        uint64_t begin = sylar::GetCurrentMS();
        auto result = ctx.auth->login(username, password);
        if (!result.ok)
        {
            ctx.audit->record(c, "auth.login", "user", username, "DENIED",
                              result.message, sylar::GetCurrentMS() - begin);
            WriteError(c, sylar::http::HttpStatus::UNAUTHORIZED,
                       "LOGIN_FAILED", result.message);
            return 0;
        }
        sylar::security::SecurityMiddleware::SetPrincipal(c, result.principal);
        ctx.audit->record(c, "auth.login", "user", username, "OK", "login ok",
                          sylar::GetCurrentMS() - begin);
        dto::Json out;
        out["token"] = result.token;
        out["principal"] = dto::ToJson(result.principal);
        dto::WriteJson(c, sylar::http::HttpStatus::OK, dto::Success(out));
        return 0;
    });

    router->addPost("/api/auth/logout", [&ctx](sylar::netservice::Context::ptr c) {
        uint64_t begin = sylar::GetCurrentMS();
        ctx.auth->logout(BearerToken(c));
        ctx.audit->record(c, "auth.logout", "token", "current", "OK",
                          "logout ok", sylar::GetCurrentMS() - begin);
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"logged_out", true}}));
        return 0;
    });

    router->addGet("/api/me", [](sylar::netservice::Context::ptr c) {
        sylar::security::Principal p;
        if (!sylar::security::SecurityMiddleware::GetPrincipal(c, p))
        {
            WriteError(c, sylar::http::HttpStatus::UNAUTHORIZED,
                       "UNAUTHORIZED", "missing principal");
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(dto::ToJson(p)));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
