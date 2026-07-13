#include "entities.h"

#include <sstream>

namespace enterprise_ops
{
namespace models
{

std::string ToString(OrderStatus status)
{
    switch (status)
    {
    case OrderStatus::PENDING_REVIEW:
        return "PENDING_REVIEW";
    case OrderStatus::APPROVED:
        return "APPROVED";
    case OrderStatus::REJECTED:
        return "REJECTED";
    case OrderStatus::PAID:
        return "PAID";
    case OrderStatus::SHIPPED:
        return "SHIPPED";
    case OrderStatus::CANCELLED:
        return "CANCELLED";
    }
    return "PENDING_REVIEW";
}

OrderStatus OrderStatusFromString(const std::string &value)
{
    if (value == "APPROVED")
    {
        return OrderStatus::APPROVED;
    }
    if (value == "REJECTED")
    {
        return OrderStatus::REJECTED;
    }
    if (value == "PAID")
    {
        return OrderStatus::PAID;
    }
    if (value == "SHIPPED")
    {
        return OrderStatus::SHIPPED;
    }
    if (value == "CANCELLED")
    {
        return OrderStatus::CANCELLED;
    }
    return OrderStatus::PENDING_REVIEW;
}

std::string ToString(PaymentStatus status)
{
    switch (status)
    {
    case PaymentStatus::UNPAID:
        return "UNPAID";
    case PaymentStatus::PAID:
        return "PAID";
    case PaymentStatus::REFUNDED:
        return "REFUNDED";
    }
    return "UNPAID";
}

bool IsValidOrderTransition(const std::string &from, const std::string &to)
{
    if (from == to)
    {
        return true;
    }
    // 订单状态机必须集中约束，不能让 controller/service 随意改状态。
    // 例如未支付订单不能直接发货，已拒绝订单也不能再审批通过，这能保护库存和财务数据一致性。
    if (from == "PENDING_REVIEW")
    {
        return to == "APPROVED" || to == "REJECTED" || to == "CANCELLED";
    }
    if (from == "APPROVED")
    {
        return to == "PAID" || to == "CANCELLED";
    }
    if (from == "PAID")
    {
        return to == "SHIPPED";
    }
    return false;
}

std::string NextOrderNo(int64_t tenant_id, int64_t sequence)
{
    std::stringstream ss;
    ss << "EO-" << tenant_id << "-";
    ss.width(8);
    ss.fill('0');
    ss << sequence;
    return ss.str();
}

sylar::orm::Table::ptr ProductOrmTable()
{
    sylar::orm::Table::ptr table(new sylar::orm::Table("products"));
    table->addColumn(sylar::orm::Column("id", "INTEGER", true, true, false))
         .addColumn(sylar::orm::Column("tenant_id", "INTEGER", false, false, false))
         .addColumn(sylar::orm::Column("sku", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("name", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("category", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("unit_price", "REAL", false, false, false, "0"))
         .addColumn(sylar::orm::Column("status", "TEXT", false, false, false, "'ACTIVE'"))
         .addColumn(sylar::orm::Column("version", "INTEGER", false, false, false, "1"))
         .addColumn(sylar::orm::Column("created_at", "INTEGER", false, false, false))
         .addColumn(sylar::orm::Column("updated_at", "INTEGER", false, false, false));
    return table;
}

sylar::orm::Table::ptr AuditOrmTable()
{
    sylar::orm::Table::ptr table(new sylar::orm::Table("audit_events"));
    table->addColumn(sylar::orm::Column("id", "INTEGER", true, true, false))
         .addColumn(sylar::orm::Column("tenant_id", "INTEGER", false, false, false))
         .addColumn(sylar::orm::Column("user_id", "INTEGER", false, false, false))
         .addColumn(sylar::orm::Column("trace_id", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("actor", "TEXT", false, false, true))
         .addColumn(sylar::orm::Column("action", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("target_type", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("target_id", "TEXT", false, false, true))
         .addColumn(sylar::orm::Column("result", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("duration_ms", "INTEGER", false, false, false, "0"))
         .addColumn(sylar::orm::Column("detail", "TEXT", false, false, true))
         .addColumn(sylar::orm::Column("created_at", "INTEGER", false, false, false))
         .addColumn(sylar::orm::Column("updated_at", "INTEGER", false, false, false));
    return table;
}

} // namespace models
} // namespace enterprise_ops
