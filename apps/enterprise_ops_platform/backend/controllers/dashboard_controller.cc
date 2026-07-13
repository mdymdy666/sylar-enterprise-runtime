#include "controllers.h"
#include "controller_utils.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterDashboardRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    app.service().getRouter()->addGet("/api/dashboard/summary",
                                      [&ctx](sylar::netservice::Context::ptr c) {
                                          dto::WriteJson(c, sylar::http::HttpStatus::OK,
                                                         dto::Success(ctx.dashboard->summary(CurrentTenant(c))));
                                          return 0;
                                      });
}

} // namespace controllers
} // namespace enterprise_ops
