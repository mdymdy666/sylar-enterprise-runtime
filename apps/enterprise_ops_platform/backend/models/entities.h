#ifndef ENTERPRISE_OPS_MODELS_ENTITIES_H
#define ENTERPRISE_OPS_MODELS_ENTITIES_H

#include "orm/orm.h"

#include <stdint.h>
#include <string>
#include <vector>

namespace enterprise_ops
{
namespace models
{

enum class OrderStatus
{
    PENDING_REVIEW,
    APPROVED,
    REJECTED,
    PAID,
    SHIPPED,
    CANCELLED
};

enum class PaymentStatus
{
    UNPAID,
    PAID,
    REFUNDED
};

struct Tenant
{
    int64_t id = 0;
    std::string code;
    std::string name;
    std::string status;
};

struct User
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    std::string username;
    std::string display_name;
    std::string email;
    std::string password_salt;
    std::string password_hash;
    std::string status;
    int version = 0;
    std::vector<std::string> roles;
    std::vector<std::string> permissions;
};

struct Role
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    std::string code;
    std::string name;
    std::string description;
    std::vector<std::string> permissions;
};

struct Permission
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    std::string code;
    std::string name;
    std::string resource;
    std::string action;
};

struct Product
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    std::string sku;
    std::string name;
    std::string category;
    double unit_price = 0;
    std::string status;
    int version = 0;
};

struct Warehouse
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    std::string code;
    std::string name;
    std::string region;
    std::string status;
};

struct Inventory
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    int64_t product_id = 0;
    int64_t warehouse_id = 0;
    std::string sku;
    std::string product_name;
    std::string warehouse_code;
    int64_t available_qty = 0;
    int64_t reserved_qty = 0;
    int64_t safety_stock = 0;
    std::string status;
    int version = 0;
};

struct OrderItem
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    int64_t order_id = 0;
    int64_t product_id = 0;
    int64_t warehouse_id = 0;
    std::string sku;
    std::string product_name;
    int64_t quantity = 0;
    double unit_price = 0;
    double line_amount = 0;
    std::string status;
};

struct Order
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    std::string order_no;
    int64_t customer_user_id = 0;
    std::string customer_name;
    std::string status;
    std::string payment_status;
    double total_amount = 0;
    int risk_score = 0;
    std::string risk_reason;
    int version = 0;
    std::vector<OrderItem> items;
};

struct RiskRule
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    std::string code;
    std::string name;
    std::string field;
    std::string op;
    double threshold = 0;
    int score = 0;
    std::string status;
    int version = 0;
};

struct AuditEventRecord
{
    int64_t id = 0;
    int64_t tenant_id = 0;
    int64_t user_id = 0;
    std::string trace_id;
    std::string actor;
    std::string action;
    std::string target_type;
    std::string target_id;
    std::string result;
    int64_t duration_ms = 0;
    std::string detail;
    int64_t created_at = 0;
};

std::string ToString(OrderStatus status);
OrderStatus OrderStatusFromString(const std::string &value);
std::string ToString(PaymentStatus status);
bool IsValidOrderTransition(const std::string &from, const std::string &to);
std::string NextOrderNo(int64_t tenant_id, int64_t sequence);

sylar::orm::Table::ptr ProductOrmTable();
sylar::orm::Table::ptr AuditOrmTable();

} // namespace models
} // namespace enterprise_ops

#endif
