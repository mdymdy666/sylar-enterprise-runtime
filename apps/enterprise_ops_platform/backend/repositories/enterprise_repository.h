#ifndef ENTERPRISE_OPS_REPOSITORIES_ENTERPRISE_REPOSITORY_H
#define ENTERPRISE_OPS_REPOSITORIES_ENTERPRISE_REPOSITORY_H

#include "../models/entities.h"
#include "audit/audit.h"
#include "db/pool.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

/*
 * 模块架构说明：EnterpriseRepository 是企业应用的数据访问层。
 *
 * 解决的问题：
 * - controller/service 不直接写 SQL，而是通过 repository 完成 migration、seed、查询、事务写入。
 * - 将订单、库存、权限、风控、审计等表的 SQL 集中，便于学习和排障。
 *
 * 下层依赖：
 * - sylar::db::SQLiteConnectionPool、TransactionGuard、MigrationRunner、分页/排序 helper。
 *
 * 上层服务：
 * - AuthService 查用户/权限；OrderService 创建和流转订单；InventoryService 调整库存；
 *   RiskService 读取规则；AuditLogger 写审计；Dashboard/Analytics 读聚合数据。
 *
 * 重要边界：
 * - 当前实现是 SQLite-only。
 * - 所有关键写操作都应开启事务，失败时 rollback，成功时 commit。
 * - 订单状态流转和库存扣减在 transitionOrder/createOrder 中集中保护。
 */
namespace enterprise_ops
{
namespace repositories
{

struct ListOptions
{
    sylar::db::PageRequest page;
    std::string q;
    std::string status;
    std::string action;
    std::string result;
    int64_t user_id = 0;
};

struct OrderLineInput
{
    std::string sku;
    std::string warehouse_code;
    int64_t quantity = 0;
};

struct CreateOrderInput
{
    int64_t tenant_id = 1;
    int64_t customer_user_id = 0;
    std::string customer_name;
    std::vector<OrderLineInput> items;
};

struct RepositoryStats
{
    int64_t orders_total = 0;
    int64_t risk_orders = 0;
    int64_t low_stock = 0;
    double avg_latency_ms = 0;
};

struct UserRoleAssignment
{
    int64_t user_id = 0;
    std::string username;
    int64_t role_id = 0;
    std::string role_code;
    std::string role_name;
    std::string status;
};

struct RolePermissionAssignment
{
    int64_t role_id = 0;
    std::string role_code;
    int64_t permission_id = 0;
    std::string permission_code;
    std::string resource;
    std::string action;
    std::string status;
};

struct PermissionMatrixRow
{
    std::string role_code;
    std::string role_name;
    std::string permission_code;
    std::string resource;
    std::string action;
    bool granted = false;
};

struct OrderStatusMetric
{
    std::string status;
    std::string payment_status;
    int64_t count = 0;
    double amount = 0;
};

struct RiskProductMetric
{
    std::string sku;
    std::string product_name;
    int64_t order_count = 0;
    int64_t quantity = 0;
    double amount = 0;
    int64_t max_risk_score = 0;
};

struct InventoryCoverageMetric
{
    std::string category;
    int64_t sku_count = 0;
    int64_t available_qty = 0;
    int64_t reserved_qty = 0;
    int64_t safety_stock = 0;
    int64_t low_stock_count = 0;
};

/*
 * EnterpriseRepository 持有连接池，是应用中唯一直接接触业务 SQL 的核心类。
 * 它是线程安全使用的入口：每个方法从连接池借连接，方法结束归还；单个 PooledConnection 不跨请求共享。
 */
class EnterpriseRepository
{
public:
    typedef std::shared_ptr<EnterpriseRepository> ptr;

    explicit EnterpriseRepository(const std::string &db_path = "/tmp/enterprise_ops.sqlite");

    // 初始化连接池、执行幂等 migration、seed 默认租户/角色/权限/商品/仓库/库存/风控规则。
    bool initialize(std::string *error = nullptr);
    sylar::db::SQLiteConnectionPool::ptr pool() const { return m_pool; }

    std::vector<models::Tenant> listTenants();
    std::vector<models::Permission> listPermissions(int64_t tenant_id);
    std::vector<models::User> listUsers(int64_t tenant_id,
                                        const ListOptions &options);
    models::User getUser(int64_t user_id);
    models::User findUserByUsername(const std::string &username);
    models::User createUser(const models::User &user,
                            const std::vector<std::string> &roles);

    std::vector<models::Role> listRoles(int64_t tenant_id);
    models::Role createRole(const models::Role &role,
                            const std::vector<std::string> &permissions);
    std::vector<UserRoleAssignment> listUserRoles(int64_t tenant_id,
                                                  int64_t user_id);
    std::vector<RolePermissionAssignment> listRolePermissions(int64_t tenant_id,
                                                              int64_t role_id);
    std::vector<PermissionMatrixRow> permissionMatrix(int64_t tenant_id);
    bool assignRoleToUser(int64_t tenant_id, int64_t user_id,
                          const std::string &role_code,
                          std::string *error = nullptr);
    bool revokeRoleFromUser(int64_t tenant_id, int64_t user_id,
                            const std::string &role_code,
                            std::string *error = nullptr);
    bool grantPermissionToRole(int64_t tenant_id,
                               const std::string &role_code,
                               const std::string &permission_code,
                               std::string *error = nullptr);
    bool revokePermissionFromRole(int64_t tenant_id,
                                  const std::string &role_code,
                                  const std::string &permission_code,
                                  std::string *error = nullptr);

    std::vector<models::Product> listProducts(int64_t tenant_id,
                                              const ListOptions &options);
    models::Product getProductBySku(int64_t tenant_id, const std::string &sku);
    models::Product createProduct(const models::Product &product);

    std::vector<models::Warehouse> listWarehouses(int64_t tenant_id);
    std::vector<models::Inventory> listInventory(int64_t tenant_id,
                                                 const ListOptions &options);
    models::Inventory getInventoryBySku(int64_t tenant_id,
                                        const std::string &sku,
                                        const std::string &warehouse_code);
    bool adjustInventory(int64_t tenant_id, const std::string &sku,
                         const std::string &warehouse_code,
                         int64_t delta_available,
                         const std::string &reason,
                         std::string *error = nullptr);
    bool reserveInventory(sylar::db::Connection::ptr conn, int64_t tenant_id,
                          const std::vector<OrderLineInput> &items,
                          std::string *error = nullptr);
    bool releaseInventory(sylar::db::Connection::ptr conn, int64_t tenant_id,
                          const std::vector<models::OrderItem> &items,
                          std::string *error = nullptr);
    bool shipInventory(sylar::db::Connection::ptr conn, int64_t tenant_id,
                       const std::vector<models::OrderItem> &items,
                       std::string *error = nullptr);

    std::vector<models::RiskRule> listRiskRules(int64_t tenant_id);
    models::RiskRule createRiskRule(const models::RiskRule &rule);

    // 创建订单是组合写路径：订单主表、订单明细、风险分数、可选库存预占必须在事务内完成。
    models::Order createOrder(const CreateOrderInput &input,
                              const std::string &initial_status,
                              int risk_score,
                              const std::string &risk_reason,
                              bool reserve,
                              std::string *error = nullptr);
    std::vector<models::Order> listOrders(int64_t tenant_id,
                                          const ListOptions &options);
    models::Order getOrder(int64_t tenant_id, int64_t order_id);
    // 状态流转集中校验：禁止非法跳转，并在 approve/ship 时处理库存预占或扣减。
    bool transitionOrder(int64_t tenant_id, int64_t order_id,
                         const std::string &to_status,
                         const std::string &payment_status,
                         bool reserve_on_approve,
                         bool ship_on_transition,
                         std::string *error = nullptr);

    bool appendAudit(const models::AuditEventRecord &event);
    bool appendAudit(const sylar::audit::AuditEvent &event);
    std::vector<models::AuditEventRecord> listAudit(int64_t tenant_id,
                                                    const ListOptions &options);
    RepositoryStats stats(int64_t tenant_id);
    std::vector<OrderStatusMetric> orderStatusMetrics(int64_t tenant_id);
    std::vector<RiskProductMetric> topRiskProducts(int64_t tenant_id,
                                                   int limit);
    std::vector<InventoryCoverageMetric> inventoryCoverage(int64_t tenant_id);

private:
    sylar::db::PooledConnection acquire();
    sylar::db::MigrationRunner buildMigrations();
    bool seed(std::string *error);
    bool seedPermissions(sylar::db::Connection::ptr conn);
    bool seedUsersAndRoles(sylar::db::Connection::ptr conn);
    bool seedCatalog(sylar::db::Connection::ptr conn);
    int64_t scalarInt(sylar::db::Connection::ptr conn, const std::string &sql);
    std::vector<std::string> userRoles(sylar::db::Connection::ptr conn,
                                       int64_t user_id);
    std::vector<std::string> rolePermissions(sylar::db::Connection::ptr conn,
                                             int64_t role_id);
    std::vector<std::string> userPermissions(sylar::db::Connection::ptr conn,
                                             int64_t user_id);
    models::Order mapOrder(sylar::db::Connection::ptr conn,
                           sylar::db::ResultSet::ptr rs,
                           bool with_items);
    std::vector<models::OrderItem> orderItems(sylar::db::Connection::ptr conn,
                                              int64_t order_id);
    std::vector<OrderLineInput> orderLineInputs(const std::vector<models::OrderItem> &items);

private:
    std::string m_dbPath;
    sylar::db::SQLiteConnectionPool::ptr m_pool;
};

} // namespace repositories
} // namespace enterprise_ops

#endif
