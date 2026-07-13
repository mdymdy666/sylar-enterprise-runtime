#include "dashboard_service.h"

namespace enterprise_ops
{
namespace services
{

DashboardService::DashboardService(repositories::EnterpriseRepository::ptr repo)
    : m_repo(repo)
{
}

dto::Json DashboardService::summary(int64_t tenant_id)
{
    repositories::RepositoryStats stats = m_repo->stats(tenant_id);
    repositories::ListOptions recent_options;
    recent_options.page.page = 1;
    recent_options.page.page_size = 6;
    recent_options.page.sort_by = "id";
    recent_options.page.sort_dir = "DESC";
    repositories::ListOptions low_options;
    low_options.page.page_size = 8;
    low_options.status = "LOW";
    auto recent_orders = m_repo->listOrders(tenant_id, recent_options);
    auto low_stock = m_repo->listInventory(tenant_id, low_options);
    auto risk_rules = m_repo->listRiskRules(tenant_id);

    dto::Json out;
    out["stats"] = {
        {"orders_total", stats.orders_total},
        {"risk_orders", stats.risk_orders},
        {"low_stock", stats.low_stock},
        {"avg_latency_ms", stats.avg_latency_ms}};
    out["recent_orders"] = dto::Array(recent_orders);
    out["low_stock_items"] = dto::Array(low_stock);
    out["risk_rules"] = dto::Array(risk_rules);
    return out;
}

} // namespace services
} // namespace enterprise_ops
