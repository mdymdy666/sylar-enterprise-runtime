#include "controller_utils.h"

namespace enterprise_ops
{
namespace controllers
{

int64_t CurrentTenant(sylar::netservice::Context::ptr ctx)
{
    sylar::security::Principal p;
    if (sylar::security::SecurityMiddleware::GetPrincipal(ctx, p) && p.tenant_id)
    {
        return p.tenant_id;
    }
    return 1;
}

int64_t CurrentUserId(sylar::netservice::Context::ptr ctx)
{
    sylar::security::Principal p;
    if (sylar::security::SecurityMiddleware::GetPrincipal(ctx, p))
    {
        return p.user_id;
    }
    return 0;
}

bool RequirePermission(sylar::netservice::Context::ptr ctx,
                       const std::string &permission)
{
    sylar::security::Principal p;
    if (sylar::security::SecurityMiddleware::GetPrincipal(ctx, p) &&
        p.hasPermission(permission))
    {
        return true;
    }
    WriteError(ctx, sylar::http::HttpStatus::FORBIDDEN, "FORBIDDEN",
               "missing permission " + permission);
    return false;
}

std::string BearerToken(sylar::netservice::Context::ptr ctx)
{
    std::string auth = ctx->getHeader("Authorization", "");
    if (auth.rfind("Bearer ", 0) == 0)
    {
        return auth.substr(7);
    }
    return "";
}

void WriteError(sylar::netservice::Context::ptr ctx,
                sylar::http::HttpStatus status,
                const std::string &code,
                const std::string &message)
{
    dto::WriteJson(ctx, status, dto::Error(code, message, ctx->getTraceId()));
}

repositories::ListOptions ListOptionsFromContext(sylar::netservice::Context::ptr ctx)
{
    repositories::ListOptions options;
    options.page = dto::PageFromContext(ctx);
    options.q = ctx->getParam("q", "");
    options.status = ctx->getParam("status", "");
    options.action = ctx->getParam("action", "");
    options.result = ctx->getParam("result", "");
    try
    {
        options.user_id = std::stoll(ctx->getParam("user_id", "0"));
    }
    catch (...)
    {
        options.user_id = 0;
    }
    return options;
}

} // namespace controllers
} // namespace enterprise_ops
