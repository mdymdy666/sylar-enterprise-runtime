#include "controllers.h"
#include "controller_utils.h"

namespace enterprise_ops
{
namespace controllers
{

namespace
{

static int AnalyticsLimit(sylar::netservice::Context::ptr c)
{
    int limit = 8;
    try
    {
        limit = std::stoi(c->getParam("limit", "8"));
    }
    catch (...)
    {
        limit = 8;
    }
    if (limit <= 0)
    {
        return 8;
    }
    return limit > 50 ? 50 : limit;
}

} // namespace

void RegisterAnalyticsRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();

    router->addGet("/api/analytics/summary", [&ctx](sylar::netservice::Context::ptr c) {
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(ctx.analytics->summary(CurrentTenant(c))));
        return 0;
    });

    router->addGet("/api/analytics/orders/by-status", [&ctx](sylar::netservice::Context::ptr c) {
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(ctx.analytics->orderStatus(CurrentTenant(c))));
        return 0;
    });

    router->addGet("/api/analytics/risk/top-products", [&ctx](sylar::netservice::Context::ptr c) {
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(ctx.analytics->riskProducts(CurrentTenant(c), AnalyticsLimit(c))));
        return 0;
    });

    router->addGet("/api/analytics/inventory/coverage", [&ctx](sylar::netservice::Context::ptr c) {
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(ctx.analytics->inventoryCoverage(CurrentTenant(c))));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
