#include "controllers.h"
#include "controller_utils.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterTenantRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    app.service().getRouter()->addGet("/api/tenants", [&ctx](sylar::netservice::Context::ptr c) {
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", dto::Array(ctx.repo->listTenants())}}));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
