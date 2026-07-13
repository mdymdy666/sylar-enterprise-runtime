#include "controllers.h"
#include "controller_utils.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterReportRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();

    router->addGet("/api/reports/orders.csv", [&ctx](sylar::netservice::Context::ptr c) {
        c->setHeader("Content-Disposition", "attachment; filename=orders.csv");
        c->text(sylar::http::HttpStatus::OK,
                ctx.reports->ordersCsv(CurrentTenant(c)), "text/csv");
        return 0;
    });

    router->addGet("/api/reports/inventory.csv", [&ctx](sylar::netservice::Context::ptr c) {
        c->setHeader("Content-Disposition", "attachment; filename=inventory.csv");
        c->text(sylar::http::HttpStatus::OK,
                ctx.reports->inventoryCsv(CurrentTenant(c)), "text/csv");
        return 0;
    });

    router->addGet("/api/reports/audit.csv", [&ctx](sylar::netservice::Context::ptr c) {
        c->setHeader("Content-Disposition", "attachment; filename=audit.csv");
        c->text(sylar::http::HttpStatus::OK,
                ctx.reports->auditCsv(CurrentTenant(c)), "text/csv");
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
