#include "order_service.h"

namespace enterprise_ops
{
namespace services
{

OrderService::OrderService(repositories::EnterpriseRepository::ptr repo,
                           RiskService::ptr risk,
                           AuditLogger::ptr audit)
    : m_repo(repo),
      m_risk(risk),
      m_audit(audit)
{
    m_orderCreated = sylar::metrics::MetricsMgr::GetInstance()->counter(
        "enterprise_orders_created", "orders created by enterprise app");
    m_orderRejected = sylar::metrics::MetricsMgr::GetInstance()->counter(
        "enterprise_orders_rejected", "orders rejected by risk reviewers");
    m_orderLatency = sylar::metrics::MetricsMgr::GetInstance()->summary(
        "enterprise_order_operation_latency_ms", "order service operation latency");
}

models::Order OrderService::create(sylar::netservice::Context::ptr ctx,
                                   const repositories::CreateOrderInput &input,
                                   std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    double total = 0;
    for (auto &line : input.items)
    {
        models::Product product = m_repo->getProductBySku(input.tenant_id, line.sku);
        if (!product.id)
        {
            if (error)
            {
                *error = "unknown product " + line.sku;
            }
            audit(ctx, "order.create", 0, false, error ? *error : "unknown", begin);
            return models::Order();
        }
        total += product.unit_price * line.quantity;
    }
    RiskDecision decision = m_risk->evaluate(input.tenant_id, total, input.items);
    std::string status = decision.requires_review ? "PENDING_REVIEW" : "APPROVED";
    // 高风险订单先进入人工审核，不预占库存；普通订单直接 APPROVED 并在仓储层事务内预占库存。
    // 这样可以避免风险订单长期占用库存，也能让库存变更和订单创建保持同一事务边界。
    bool reserve = !decision.requires_review;
    models::Order order = m_repo->createOrder(input, status, decision.score,
                                              decision.reason, reserve, error);
    bool ok = order.id != 0;
    if (ok)
    {
        m_orderCreated->inc();
    }
    audit(ctx, "order.create", order.id, ok,
          ok ? ("status=" + order.status + ", risk=" + std::to_string(order.risk_score))
             : (error ? *error : "create failed"),
          begin);
    return order;
}

OrderPreview OrderService::preview(sylar::netservice::Context::ptr ctx,
                                   const repositories::CreateOrderInput &input)
{
    uint64_t begin = sylar::GetCurrentMS();
    OrderPreview out;
    out.tenant_id = input.tenant_id;
    out.customer_user_id = input.customer_user_id;
    out.customer_name = input.customer_name;
    out.can_create = true;
    if (input.items.empty())
    {
        out.can_create = false;
        out.warnings.push_back("order must contain at least one item");
    }
    for (auto &line : input.items)
    {
        OrderLinePreview item;
        item.sku = line.sku;
        item.warehouse_code = line.warehouse_code;
        item.quantity = line.quantity;
        if (line.quantity <= 0)
        {
            item.message = "quantity must be greater than zero";
            out.can_create = false;
            out.warnings.push_back(item.sku + ": " + item.message);
            out.lines.push_back(item);
            continue;
        }
        models::Product product = m_repo->getProductBySku(input.tenant_id, line.sku);
        item.product_found = product.id != 0;
        if (!item.product_found)
        {
            item.message = "product not found";
            out.can_create = false;
            out.warnings.push_back(line.sku + ": product not found");
            out.lines.push_back(item);
            continue;
        }
        item.product_name = product.name;
        item.unit_price = product.unit_price;
        item.line_amount = product.unit_price * line.quantity;
        out.total_amount += item.line_amount;
        models::Inventory inventory = m_repo->getInventoryBySku(input.tenant_id,
                                                                line.sku,
                                                                line.warehouse_code);
        item.inventory_found = inventory.id != 0;
        item.available_qty = inventory.available_qty;
        item.reserved_qty = inventory.reserved_qty;
        item.enough_inventory = item.inventory_found &&
                                inventory.available_qty >= line.quantity;
        if (!item.inventory_found)
        {
            item.message = "inventory not found";
            out.can_create = false;
            out.warnings.push_back(line.sku + "@" + line.warehouse_code + ": inventory not found");
        }
        else if (!item.enough_inventory)
        {
            item.message = "insufficient inventory";
            out.can_create = false;
            out.warnings.push_back(line.sku + "@" + line.warehouse_code + ": insufficient inventory");
        }
        else if (inventory.available_qty - line.quantity <= inventory.safety_stock)
        {
            item.message = "will reach safety stock threshold";
            out.warnings.push_back(line.sku + "@" + line.warehouse_code + ": will reach safety stock threshold");
        }
        else
        {
            item.message = "ok";
        }
        out.lines.push_back(item);
    }
    out.risk = m_risk->evaluate(input.tenant_id, out.total_amount, input.items);
    out.expected_status = out.risk.requires_review ? "PENDING_REVIEW" : "APPROVED";
    if (out.risk.requires_review)
    {
        out.warnings.push_back("risk review required: " + out.risk.reason);
    }
    audit(ctx, "order.preview", 0, out.can_create,
          out.can_create ? ("expected_status=" + out.expected_status)
                         : "preview blocked",
          begin);
    return out;
}

std::vector<models::Order> OrderService::list(int64_t tenant_id,
                                              const repositories::ListOptions &options)
{
    return m_repo->listOrders(tenant_id, options);
}

models::Order OrderService::get(int64_t tenant_id, int64_t order_id)
{
    return m_repo->getOrder(tenant_id, order_id);
}

bool OrderService::approve(sylar::netservice::Context::ptr ctx,
                           int64_t tenant_id, int64_t order_id,
                           std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->transitionOrder(tenant_id, order_id, "APPROVED", "",
                                      true, false, error);
    audit(ctx, "order.approve", order_id, ok, ok ? "approved" : (error ? *error : "failed"), begin);
    return ok;
}

bool OrderService::reject(sylar::netservice::Context::ptr ctx,
                          int64_t tenant_id, int64_t order_id,
                          const std::string &reason,
                          std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->transitionOrder(tenant_id, order_id, "REJECTED", "",
                                      false, false, error);
    if (ok)
    {
        m_orderRejected->inc();
    }
    audit(ctx, "order.reject", order_id, ok, ok ? reason : (error ? *error : "failed"), begin);
    return ok;
}

bool OrderService::pay(sylar::netservice::Context::ptr ctx,
                       int64_t tenant_id, int64_t order_id,
                       std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->transitionOrder(tenant_id, order_id, "PAID", "PAID",
                                      false, false, error);
    audit(ctx, "order.pay", order_id, ok, ok ? "paid" : (error ? *error : "failed"), begin);
    return ok;
}

bool OrderService::ship(sylar::netservice::Context::ptr ctx,
                        int64_t tenant_id, int64_t order_id,
                        std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->transitionOrder(tenant_id, order_id, "SHIPPED", "",
                                      false, true, error);
    audit(ctx, "order.ship", order_id, ok, ok ? "shipped" : (error ? *error : "failed"), begin);
    return ok;
}

void OrderService::audit(sylar::netservice::Context::ptr ctx,
                         const std::string &action,
                         int64_t order_id,
                         bool ok,
                         const std::string &detail,
                         uint64_t begin)
{
    uint64_t duration = sylar::GetCurrentMS() - begin;
    m_orderLatency->observe((double)duration);
    if (m_audit)
    {
        m_audit->record(ctx, action, "order", std::to_string(order_id),
                        ok ? "OK" : "ERROR", detail, duration);
    }
}

} // namespace services
} // namespace enterprise_ops
