#ifndef ENTERPRISE_OPS_BOOTSTRAP_APPLICATION_H
#define ENTERPRISE_OPS_BOOTSTRAP_APPLICATION_H

#include "../services/auth_service.h"
#include "../services/analytics_service.h"
#include "../services/catalog_service.h"
#include "../services/dashboard_service.h"
#include "../services/inventory_service.h"
#include "../services/order_service.h"
#include "../services/permission_service.h"
#include "../services/report_service.h"
#include "../services/user_service.h"
#include "admin/admin.h"
#include "governance/governance.h"
#include "iomanager.h"
#include "netservice/netservice.h"

/*
 * 模块架构说明：EnterpriseOpsApplication 是企业应用的组合根。
 *
 * 解决的问题：
 * - 把 sylar 新增框架能力真正串起来：netservice 路由、安全中间件、治理、审计、指标、
 *   admin health、SQLite repository、业务 service 和 controller。
 *
 * 主要调用链：
 * - main -> LoadConfig -> EnterpriseOpsApplication::initialize -> migration/seed -> installMiddleware
 *   -> installSecurityPolicies -> installHealthChecks -> installRoutes -> start。
 * - 测试可直接 initialize 后调用 service().handle，绕开网络端口，验证完整业务闭环。
 *
 * 所有权关系：
 * - ApplicationContext 持有 repository/service/security/metrics/audit 等 shared_ptr。
 * - controller 注册 lambda 时捕获 ApplicationContext 引用，因此应用对象必须活到服务停止后。
 */
namespace enterprise_ops
{
namespace bootstrap
{

// AppConfig 是应用配置快照，来自 enterprise_ops.yml；生产环境应替换默认路径和安全参数。
struct AppConfig
{
    std::string host = "0.0.0.0";
    int port = 8090;
    std::string db_path = "/tmp/enterprise_ops_platform.sqlite";
    std::string audit_file = "/tmp/enterprise_ops_audit.log";
    size_t max_body_bytes = 1024 * 1024;
    size_t rate_limit_requests = 200;
    uint64_t rate_limit_window_ms = 60000;
    size_t max_concurrent = 128;
};

// ApplicationContext 是依赖容器，controller/service 通过它共享框架和业务对象。
struct ApplicationContext
{
    repositories::EnterpriseRepository::ptr repo;
    services::AuditLogger::ptr audit;
    services::AuthService::ptr auth;
    services::AnalyticsService::ptr analytics;
    services::RiskService::ptr risk;
    services::CatalogService::ptr catalog;
    services::DashboardService::ptr dashboard;
    services::ReportService::ptr reports;
    services::InventoryService::ptr inventory;
    services::OrderService::ptr orders;
    services::PermissionService::ptr permissions;
    services::UserService::ptr users;
    sylar::security::SecurityMiddleware::ptr security;
    sylar::security::BearerTokenAuthenticator::ptr bearer;
    sylar::admin::HealthRegistry::ptr health;
    sylar::metrics::MetricsRegistry::ptr metrics;
    sylar::audit::MemoryAuditSink::ptr memory_audit;
    std::shared_ptr<sylar::admin::AdminRouteInstaller> admin_installer;
};

/*
 * EnterpriseOpsApplication 封装应用生命周期。
 * initialize 可能创建数据库、跑 migration、seed 初始数据并注册路由；start/stop 控制 HTTP 服务。
 */
class EnterpriseOpsApplication
{
public:
    typedef std::shared_ptr<EnterpriseOpsApplication> ptr;

    EnterpriseOpsApplication(sylar::IOManager *worker = sylar::IOManager::GetThis(),
                             sylar::IOManager *accept_worker = sylar::IOManager::GetThis());

    bool initialize(const AppConfig &config, std::string *error = nullptr);
    bool start();
    bool stop();
    sylar::netservice::HttpService &service() { return m_service; }
    ApplicationContext &context() { return m_ctx; }
    const AppConfig &config() const { return m_config; }

private:
    void installMiddleware();
    void installSecurityPolicies();
    void installHealthChecks();
    void installRoutes();

private:
    AppConfig m_config;
    sylar::netservice::HttpService m_service;
    ApplicationContext m_ctx;
};

AppConfig LoadConfig(const std::string &path);

} // namespace bootstrap
} // namespace enterprise_ops

#endif
