#include "controllers.h"
#include "controller_utils.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterAuditRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    app.service().getRouter()->addGet("/api/audit/events", [&ctx](sylar::netservice::Context::ptr c) {
        auto events = ctx.repo->listAudit(CurrentTenant(c), ListOptionsFromContext(c));
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", dto::Array(events)}}));
        return 0;
    });

}

} // namespace controllers
} // namespace enterprise_ops
