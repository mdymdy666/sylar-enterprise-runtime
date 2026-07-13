#include "controllers.h"
#include "controller_utils.h"
#include "../dto/validators.h"
#include "security/security.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterUserRoleRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();

    router->addGet("/api/users", [&ctx](sylar::netservice::Context::ptr c) {
        auto users = ctx.users->listUsers(CurrentTenant(c), ListOptionsFromContext(c));
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", dto::Array(users)}}));
        return 0;
    });

    router->addPost("/api/users", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "user:write"))
        {
            return 0;
        }
        dto::Json body;
        std::string parse_error;
        if (!dto::ParseBody(c, body, &parse_error))
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST, "BAD_JSON", parse_error);
            return 0;
        }
        models::User user;
        user.tenant_id = CurrentTenant(c);
        user.username = body.value("username", "");
        user.display_name = body.value("display_name", user.username);
        user.email = body.value("email", "");
        user.password_salt = user.username + "_salt";
        user.password_hash = sylar::security::HashPassword(body.value("password", "password"),
                                                           user.password_salt);
        std::vector<std::string> roles;
        if (body.contains("roles"))
        {
            roles = body["roles"].get<std::vector<std::string>>();
        }
        auto validation = dto::ValidateUserCreate(user, body.value("password", "password"), roles);
        if (!validation.ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "VALIDATION_FAILED", validation.message());
            return 0;
        }
        auto created = ctx.users->createUser(c, user, roles);
        if (!created.id)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "CREATE_USER_FAILED", "create user failed");
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::CREATED,
                       dto::Success(dto::ToJson(created)));
        return 0;
    });

    router->addGet("/api/roles", [&ctx](sylar::netservice::Context::ptr c) {
        dto::Json out;
        out["items"] = dto::Array(ctx.users->listRoles(CurrentTenant(c)));
        out["permissions"] = dto::Array(ctx.users->listPermissions(CurrentTenant(c)));
        dto::WriteJson(c, sylar::http::HttpStatus::OK, dto::Success(out));
        return 0;
    });

    router->addPost("/api/roles", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "role:write"))
        {
            return 0;
        }
        dto::Json body;
        std::string parse_error;
        if (!dto::ParseBody(c, body, &parse_error))
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST, "BAD_JSON", parse_error);
            return 0;
        }
        models::Role role;
        role.tenant_id = CurrentTenant(c);
        role.code = body.value("code", "");
        role.name = body.value("name", role.code);
        role.description = body.value("description", "");
        std::vector<std::string> permissions;
        if (body.contains("permissions"))
        {
            permissions = body["permissions"].get<std::vector<std::string>>();
        }
        auto created = ctx.users->createRole(c, role, permissions);
        if (!created.id)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "CREATE_ROLE_FAILED", "create role failed");
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::CREATED,
                       dto::Success(dto::ToJson(created)));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
