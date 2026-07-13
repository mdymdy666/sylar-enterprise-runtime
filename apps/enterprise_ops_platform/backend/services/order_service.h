#ifndef ENTERPRISE_OPS_SERVICES_ORDER_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_ORDER_SERVICE_H

#include "audit_logger.h"
#include "risk_service.h"
#include "metrics/metrics.h"

/*
 * 模块架构说明：OrderService 是订单履约业务编排层。
 *
 * 解决的问题：
 * - controller 只负责 HTTP 入参/出参，repository 只负责 SQL，订单业务规则需要一个中间层统一编排。
 * - 本类把商品校验、金额计算、风控决策、库存预占、状态流转、审计和指标串成业务闭环。
 *
 * 调用链：
 * - OrderController -> OrderService::create/approve/reject/pay/ship -> EnterpriseRepository。
 * - create 会先调用 RiskService，再决定 PENDING_REVIEW 或 APPROVED。
 * - audit 私有函数统一记录结果和耗时，避免每个 public 方法重复审计代码。
 */
namespace enterprise_ops
{
namespace services
{

struct OrderLinePreview
{
    std::string sku;
    std::string product_name;
    std::string warehouse_code;
    int64_t quantity = 0;
    int64_t available_qty = 0;
    int64_t reserved_qty = 0;
    double unit_price = 0;
    double line_amount = 0;
    bool product_found = false;
    bool inventory_found = false;
    bool enough_inventory = false;
    std::string message;
};

struct OrderPreview
{
    int64_t tenant_id = 0;
    int64_t customer_user_id = 0;
    std::string customer_name;
    double total_amount = 0;
    RiskDecision risk;
    bool can_create = false;
    std::string expected_status;
    std::vector<OrderLinePreview> lines;
    std::vector<std::string> warnings;
};

/*
 * OrderService 持有 repository/risk/audit/metrics 指针，不拥有数据库连接。
 * 每个方法按一次业务操作执行，内部不保存请求状态，因此可被多个请求并发调用。
 */
class OrderService
{
public:
    typedef std::shared_ptr<OrderService> ptr;

    OrderService(repositories::EnterpriseRepository::ptr repo,
                 RiskService::ptr risk,
                 AuditLogger::ptr audit);

    models::Order create(sylar::netservice::Context::ptr ctx,
                         const repositories::CreateOrderInput &input,
                         std::string *error);
    OrderPreview preview(sylar::netservice::Context::ptr ctx,
                         const repositories::CreateOrderInput &input);
    std::vector<models::Order> list(int64_t tenant_id,
                                    const repositories::ListOptions &options);
    models::Order get(int64_t tenant_id, int64_t order_id);
    bool approve(sylar::netservice::Context::ptr ctx,
                 int64_t tenant_id, int64_t order_id,
                 std::string *error);
    bool reject(sylar::netservice::Context::ptr ctx,
                int64_t tenant_id, int64_t order_id,
                const std::string &reason,
                std::string *error);
    bool pay(sylar::netservice::Context::ptr ctx,
             int64_t tenant_id, int64_t order_id,
             std::string *error);
    bool ship(sylar::netservice::Context::ptr ctx,
              int64_t tenant_id, int64_t order_id,
              std::string *error);

private:
    void audit(sylar::netservice::Context::ptr ctx,
               const std::string &action,
               int64_t order_id,
               bool ok,
               const std::string &detail,
               uint64_t begin);

private:
    repositories::EnterpriseRepository::ptr m_repo;
    RiskService::ptr m_risk;
    AuditLogger::ptr m_audit;
    sylar::metrics::Counter::ptr m_orderCreated;
    sylar::metrics::Counter::ptr m_orderRejected;
    sylar::metrics::Summary::ptr m_orderLatency;
};

} // namespace services
} // namespace enterprise_ops

#endif
