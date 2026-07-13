#include "analytics_service.h"

namespace enterprise_ops
{
namespace services
{

AnalyticsService::AnalyticsService(repositories::EnterpriseRepository::ptr repo)
    : m_repo(repo)
{
}

dto::Json AnalyticsService::summary(int64_t tenant_id)
{
    dto::Json out;
    out["orders"] = orderStatus(tenant_id)["items"];
    out["risk_products"] = riskProducts(tenant_id, 8)["items"];
    out["inventory_coverage"] = inventoryCoverage(tenant_id)["items"];
    return out;
}

dto::Json AnalyticsService::orderStatus(int64_t tenant_id)
{
    dto::Json items = dto::Json::array();
    auto rows = m_repo->orderStatusMetrics(tenant_id);
    double total_amount = 0;
    int64_t total_count = 0;
    for (auto &row : rows)
    {
        total_amount += row.amount;
        total_count += row.count;
        items.push_back(statusMetric(row));
    }
    return {
        {"items", items},
        {"total_count", total_count},
        {"total_amount", total_amount}};
}

dto::Json AnalyticsService::riskProducts(int64_t tenant_id, int limit)
{
    dto::Json items = dto::Json::array();
    auto rows = m_repo->topRiskProducts(tenant_id, limit);
    for (auto &row : rows)
    {
        items.push_back(riskProductMetric(row));
    }
    return {{"items", items}};
}

dto::Json AnalyticsService::inventoryCoverage(int64_t tenant_id)
{
    dto::Json items = dto::Json::array();
    auto rows = m_repo->inventoryCoverage(tenant_id);
    int64_t available = 0;
    int64_t reserved = 0;
    int64_t safety = 0;
    int64_t low = 0;
    for (auto &row : rows)
    {
        available += row.available_qty;
        reserved += row.reserved_qty;
        safety += row.safety_stock;
        low += row.low_stock_count;
        items.push_back(coverageMetric(row));
    }
    return {
        {"items", items},
        {"available_qty", available},
        {"reserved_qty", reserved},
        {"safety_stock", safety},
        {"low_stock_count", low}};
}

dto::Json AnalyticsService::statusMetric(const repositories::OrderStatusMetric &row)
{
    return {
        {"status", row.status},
        {"payment_status", row.payment_status},
        {"count", row.count},
        {"amount", row.amount}};
}

dto::Json AnalyticsService::riskProductMetric(const repositories::RiskProductMetric &row)
{
    return {
        {"sku", row.sku},
        {"product_name", row.product_name},
        {"order_count", row.order_count},
        {"quantity", row.quantity},
        {"amount", row.amount},
        {"max_risk_score", row.max_risk_score}};
}

dto::Json AnalyticsService::coverageMetric(const repositories::InventoryCoverageMetric &row)
{
    double pressure = 0;
    if (row.safety_stock > 0)
    {
        pressure = (double)(row.safety_stock - row.available_qty) /
                   (double)row.safety_stock;
    }
    return {
        {"category", row.category},
        {"sku_count", row.sku_count},
        {"available_qty", row.available_qty},
        {"reserved_qty", row.reserved_qty},
        {"safety_stock", row.safety_stock},
        {"low_stock_count", row.low_stock_count},
        {"coverage_ratio", row.safety_stock > 0
                               ? (double)row.available_qty / (double)row.safety_stock
                               : 0},
        {"pressure", pressure}};
}

} // namespace services
} // namespace enterprise_ops
