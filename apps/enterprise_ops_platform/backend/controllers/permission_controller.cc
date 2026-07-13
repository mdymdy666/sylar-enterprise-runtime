#include "controllers.h"
#include "controller_utils.h"

namespace enterprise_ops
{
namespace controllers
{

namespace
{

static int64_t RouteId(sylar::netservice::Context::ptr c)
{
    try
    {
        return std::stoll(c->getRouteParam("id", "0"));
    }
    catch (...)
    {
        return 0;
    }
}

static dto::Json ToJson(const repositories::UserRoleAssignment &row)
{
    return {
        {"user_id", row.user_id},
        {"username", row.username},
        {"role_id", row.role_id},
        {"role_code", row.role_code},
        {"role_name", row.role_name},
        {"status", row.status}};
}

static dto::Json ToJson(const repositories::RolePermissionAssignment &row)
{
    return {
        {"role_id", row.role_id},
        {"role_code", row.role_code},
        {"permission_id", row.permission_id},
        {"permission_code", row.permission_code},
        {"resource", row.resource},
        {"action", row.action},
        {"status", row.status}};
}

static dto::Json ToJson(const repositories::PermissionMatrixRow &row)
{
    return {
        {"role_code", row.role_code},
        {"role_name", row.role_name},
        {"permission_code", row.permission_code},
        {"resource", row.resource},
        {"action", row.action},
        {"granted", row.granted}};
}

template <class T>
static dto::Json ToArray(const std::vector<T> &rows)
{
    dto::Json out = dto::Json::array();
    for (auto &row : rows)
    {
        out.push_back(ToJson(row));
    }
    return out;
}

static std::string RoleCodeById(bootstrap::ApplicationContext &ctx,
                                int64_t tenant_id,
                                int64_t role_id)
{
    auto roles = ctx.users->listRoles(tenant_id);
    for (auto &role : roles)
    {
        if (role.id == role_id)
        {
            return role.code;
        }
    }
    return "";
}

} // namespace

void RegisterPermissionRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();

    router->addGet("/api/permissions", [&ctx](sylar::netservice::Context::ptr c) {
        auto permissions = ctx.permissions->listPermissions(CurrentTenant(c));
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", dto::Array(permissions)}}));
        return 0;
    });

    router->addGet("/api/permissions/matrix", [&ctx](sylar::netservice::Context::ptr c) {
        dto::Json out;
        out["items"] = ToArray(ctx.permissions->matrix(CurrentTenant(c)));
        dto::WriteJson(c, sylar::http::HttpStatus::OK, dto::Success(out));
        return 0;
    });

    router->addGet("/api/users/{id}/roles", [&ctx](sylar::netservice::Context::ptr c) {
        int64_t user_id = RouteId(c);
        if (!user_id)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "BAD_USER_ID", "user id is required");
            return 0;
        }
        auto rows = ctx.permissions->listUserRoles(CurrentTenant(c), user_id);
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", ToArray(rows)}}));
        return 0;
    });

    router->addPost("/api/users/{id}/roles/assign", [&ctx](sylar::netservice::Context::ptr c) {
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
        std::string role_code = body.value("role_code", "");
        if (role_code.empty())
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "ROLE_REQUIRED", "role_code is required");
            return 0;
        }
        std::string error;
        bool ok = ctx.permissions->assignRole(c, CurrentTenant(c), RouteId(c), role_code, &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "ASSIGN_ROLE_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", ToArray(ctx.permissions->listUserRoles(CurrentTenant(c), RouteId(c)))}}));
        return 0;
    });

    router->addPost("/api/users/{id}/roles/revoke", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "role:write"))
        {
            return 0;
        }
        dto::Json body;
        dto::ParseBody(c, body, nullptr);
        std::string role_code = body.value("role_code", "");
        if (role_code.empty())
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "ROLE_REQUIRED", "role_code is required");
            return 0;
        }
        std::string error;
        bool ok = ctx.permissions->revokeRole(c, CurrentTenant(c), RouteId(c), role_code, &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "REVOKE_ROLE_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", ToArray(ctx.permissions->listUserRoles(CurrentTenant(c), RouteId(c)))}}));
        return 0;
    });

    router->addGet("/api/roles/{id}/permissions", [&ctx](sylar::netservice::Context::ptr c) {
        int64_t role_id = RouteId(c);
        if (!role_id)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "BAD_ROLE_ID", "role id is required");
            return 0;
        }
        auto rows = ctx.permissions->listRolePermissions(CurrentTenant(c), role_id);
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", ToArray(rows)}}));
        return 0;
    });

    router->addPost("/api/roles/{id}/permissions/grant", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "role:write"))
        {
            return 0;
        }
        dto::Json body;
        dto::ParseBody(c, body, nullptr);
        std::string permission_code = body.value("permission_code", "");
        std::string role_code = body.value("role_code", "");
        if (role_code.empty())
        {
            role_code = RoleCodeById(ctx, CurrentTenant(c), RouteId(c));
        }
        if (role_code.empty() || permission_code.empty())
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "PERMISSION_REQUIRED", "role_code and permission_code are required");
            return 0;
        }
        std::string error;
        bool ok = ctx.permissions->grantPermission(c, CurrentTenant(c),
                                                   role_code, permission_code, &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "GRANT_PERMISSION_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", ToArray(ctx.permissions->matrix(CurrentTenant(c)))}}));
        return 0;
    });

    router->addPost("/api/roles/{id}/permissions/revoke", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "role:write"))
        {
            return 0;
        }
        dto::Json body;
        dto::ParseBody(c, body, nullptr);
        std::string permission_code = body.value("permission_code", "");
        std::string role_code = body.value("role_code", "");
        if (role_code.empty())
        {
            role_code = RoleCodeById(ctx, CurrentTenant(c), RouteId(c));
        }
        if (role_code.empty() || permission_code.empty())
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "PERMISSION_REQUIRED", "role_code and permission_code are required");
            return 0;
        }
        std::string error;
        bool ok = ctx.permissions->revokePermission(c, CurrentTenant(c),
                                                    role_code, permission_code, &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "REVOKE_PERMISSION_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", ToArray(ctx.permissions->matrix(CurrentTenant(c)))}}));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
