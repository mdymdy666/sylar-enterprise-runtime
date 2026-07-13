#include "application.h"
#include "../controllers/controllers.h"
#include "address.h"
#include "config.h"
#include "log.h"
#include <yaml-cpp/yaml.h>

namespace enterprise_ops
{
namespace bootstrap
{

namespace
{

static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("enterprise_ops");

} // namespace

EnterpriseOpsApplication::EnterpriseOpsApplication(sylar::IOManager *worker,
                                                   sylar::IOManager *accept_worker)
    : m_service(true, worker, accept_worker)
{
}

bool EnterpriseOpsApplication::initialize(const AppConfig &config,
                                          std::string *error)
{
    m_config = config;
    m_ctx.metrics = sylar::metrics::MetricsRegistry::ptr(
        sylar::metrics::MetricsMgr::GetInstance(),
        [](sylar::metrics::MetricsRegistry *) {});
    m_ctx.repo.reset(new repositories::EnterpriseRepository(m_config.db_path));
    if (!m_ctx.repo->initialize(error))
    {
        return false;
    }

    sylar::audit::AuditMgr::GetInstance()->clearSinks();
    m_ctx.memory_audit.reset(new sylar::audit::MemoryAuditSink(2000));
    sylar::audit::AuditMgr::GetInstance()->addSink(m_ctx.memory_audit);
    sylar::audit::AuditMgr::GetInstance()->addSink(
        sylar::audit::AuditSink::ptr(new sylar::audit::FileAuditSink(m_config.audit_file, m_ctx.memory_audit)));

    m_ctx.audit.reset(new services::AuditLogger(m_ctx.repo));
    m_ctx.bearer.reset(new sylar::security::BearerTokenAuthenticator);
    m_ctx.auth.reset(new services::AuthService(m_ctx.repo, m_ctx.bearer));
    m_ctx.analytics.reset(new services::AnalyticsService(m_ctx.repo));
    m_ctx.risk.reset(new services::RiskService(m_ctx.repo));
    m_ctx.catalog.reset(new services::CatalogService(m_ctx.repo, m_ctx.audit));
    m_ctx.dashboard.reset(new services::DashboardService(m_ctx.repo));
    m_ctx.reports.reset(new services::ReportService(m_ctx.repo));
    m_ctx.inventory.reset(new services::InventoryService(m_ctx.repo, m_ctx.audit));
    m_ctx.orders.reset(new services::OrderService(m_ctx.repo, m_ctx.risk, m_ctx.audit));
    m_ctx.permissions.reset(new services::PermissionService(m_ctx.repo, m_ctx.audit));
    m_ctx.users.reset(new services::UserService(m_ctx.repo, m_ctx.audit));
    m_ctx.security.reset(new sylar::security::SecurityMiddleware);
    m_ctx.health.reset(new sylar::admin::HealthRegistry);

    installMiddleware();
    installSecurityPolicies();
    installHealthChecks();
    installRoutes();
    return true;
}

bool EnterpriseOpsApplication::start()
{
    std::stringstream address;
    address << m_config.host << ":" << m_config.port;
    if (!m_service.bind(address.str()))
    {
        SYLAR_LOG_ERROR(g_logger) << "bind failed address=" << address.str();
        return false;
    }
    return m_service.start();
}

bool EnterpriseOpsApplication::stop()
{
    return m_service.stop();
}

void EnterpriseOpsApplication::installMiddleware()
{
    m_service.addMiddleware([](sylar::netservice::Context::ptr ctx,
                               sylar::netservice::HttpService::Next next) {
        ctx->setHeader("Access-Control-Allow-Origin", "*");
        ctx->setHeader("Access-Control-Allow-Headers",
                       "Authorization, Content-Type, X-Client-Id, X-Trace-Id");
        ctx->setHeader("Access-Control-Allow-Methods",
                       "GET, POST, PUT, DELETE, OPTIONS");
        if (ctx->getRequest()->getMethod() == sylar::http::HttpMethod::OPTIONS)
        {
            ctx->text(sylar::http::HttpStatus::OK, "");
            return 0;
        }
        return next();
    });
    sylar::governance::BodySizeLimiter body(m_config.max_body_bytes);
    m_service.addMiddleware(body.toMiddleware());
    m_service.addMiddleware(sylar::governance::MakeRateLimitMiddleware(
        sylar::governance::RateLimiter::ptr(new sylar::governance::RateLimiter(
            m_config.rate_limit_requests, m_config.rate_limit_window_ms))));
    m_service.addMiddleware(sylar::governance::MakeConcurrencyMiddleware(
        sylar::governance::ConcurrencyLimiter::ptr(
            new sylar::governance::ConcurrencyLimiter(m_config.max_concurrent))));
    m_service.addMiddleware(sylar::audit::MakeHttpAuditMiddleware(
        sylar::audit::AuditService::ptr(sylar::audit::AuditMgr::GetInstance(),
                                        [](sylar::audit::AuditService *) {})));
}

void EnterpriseOpsApplication::installSecurityPolicies()
{
    m_ctx.security->addAuthenticator(m_ctx.bearer);
    m_ctx.security->setAuthorizer(
        sylar::security::IAuthorizer::ptr(new sylar::security::RbacAuthorizer));
    m_ctx.security->addPublicPath("/api/auth/login");

    m_ctx.security->require("/api/me", "tenant", "read");
    m_ctx.security->require("/api/dashboard/summary", "tenant", "read");
    m_ctx.security->require("/api/analytics/*", "tenant", "read");
    m_ctx.security->require("/api/auth/logout", "tenant", "read");
    m_ctx.security->require("/api/tenants", "tenant", "read");
    m_ctx.security->require("/api/users", "user", "read");
    m_ctx.security->require("/api/roles", "role", "read");
    m_ctx.security->require("/api/permissions", "role", "read");
    m_ctx.security->require("/api/permissions/matrix", "role", "read");
    m_ctx.security->require("/api/users/{id}/roles", "role", "read");
    m_ctx.security->require("/api/users/{id}/roles/assign", "role", "write");
    m_ctx.security->require("/api/users/{id}/roles/revoke", "role", "write");
    m_ctx.security->require("/api/roles/{id}/permissions", "role", "read");
    m_ctx.security->require("/api/roles/{id}/permissions/grant", "role", "write");
    m_ctx.security->require("/api/roles/{id}/permissions/revoke", "role", "write");
    m_ctx.security->require("/api/products", "product", "read");
    m_ctx.security->require("/api/inventory", "inventory", "read");
    m_ctx.security->require("/api/inventory/adjust", "inventory", "write");
    m_ctx.security->require("/api/orders", "order", "read");
    m_ctx.security->require("/api/orders/preview", "order", "write");
    m_ctx.security->require("/api/orders/{id}", "order", "read");
    m_ctx.security->require("/api/orders/{id}/approve", "order", "review");
    m_ctx.security->require("/api/orders/{id}/reject", "order", "review");
    m_ctx.security->require("/api/orders/{id}/pay", "order", "pay");
    m_ctx.security->require("/api/orders/{id}/ship", "order", "ship");
    m_ctx.security->require("/api/risk/rules", "risk", "read");
    m_ctx.security->require("/api/audit/events", "audit", "read");
    m_ctx.security->require("/api/reports/*", "audit", "read");
    m_ctx.security->require("/admin/*", "admin", "read");
    m_service.addMiddleware(m_ctx.security->toMiddleware());
}

void EnterpriseOpsApplication::installHealthChecks()
{
    m_ctx.health->registerCheck("database", [this]() {
        auto stats = m_ctx.repo->stats(1);
        (void)stats;
        return sylar::admin::MakeStaticHealth("database", true, "sqlite reachable");
    });
    m_ctx.health->registerCheck("risk_rpc", [this]() {
        bool ok = m_ctx.risk && m_ctx.risk->registry()->hasHandler("risk", "evaluate");
        return sylar::admin::MakeStaticHealth("risk_rpc", ok,
                                              ok ? "risk rpc handler registered" : "missing risk rpc handler");
    });
    m_ctx.health->registerCheck("security", [this]() {
        bool ok = (bool)m_ctx.security && (bool)m_ctx.bearer;
        return sylar::admin::MakeStaticHealth("security", ok,
                                              ok ? "security middleware active" : "security disabled");
    });
}

void EnterpriseOpsApplication::installRoutes()
{
    controllers::RegisterAuthRoutes(*this);
    controllers::RegisterDashboardRoutes(*this);
    controllers::RegisterAnalyticsRoutes(*this);
    controllers::RegisterTenantRoutes(*this);
    controllers::RegisterUserRoleRoutes(*this);
    controllers::RegisterPermissionRoutes(*this);
    controllers::RegisterProductRoutes(*this);
    controllers::RegisterInventoryRoutes(*this);
    controllers::RegisterOrderRoutes(*this);
    controllers::RegisterRiskRoutes(*this);
    controllers::RegisterAuditRoutes(*this);
    controllers::RegisterReportRoutes(*this);

    m_ctx.admin_installer.reset(new sylar::admin::AdminRouteInstaller(
        m_ctx.health, m_ctx.metrics,
        sylar::audit::AuditService::ptr(sylar::audit::AuditMgr::GetInstance(),
                                        [](sylar::audit::AuditService *) {})));
    m_ctx.admin_installer->install(m_service);
}

AppConfig LoadConfig(const std::string &path)
{
    AppConfig config;
    if (path.empty())
    {
        return config;
    }
    try
    {
        YAML::Node root = YAML::LoadFile(path);
        YAML::Node app = root["enterprise_ops"];
        if (!app)
        {
            return config;
        }
        if (app["host"])
        {
            config.host = app["host"].as<std::string>();
        }
        if (app["port"])
        {
            config.port = app["port"].as<int>();
        }
        if (app["db_path"])
        {
            config.db_path = app["db_path"].as<std::string>();
        }
        if (app["audit_file"])
        {
            config.audit_file = app["audit_file"].as<std::string>();
        }
        if (app["max_body_bytes"])
        {
            config.max_body_bytes = app["max_body_bytes"].as<size_t>();
        }
        if (app["rate_limit_requests"])
        {
            config.rate_limit_requests = app["rate_limit_requests"].as<size_t>();
        }
        if (app["rate_limit_window_ms"])
        {
            config.rate_limit_window_ms = app["rate_limit_window_ms"].as<uint64_t>();
        }
        if (app["max_concurrent"])
        {
            config.max_concurrent = app["max_concurrent"].as<size_t>();
        }
    }
    catch (std::exception &e)
    {
        SYLAR_LOG_ERROR(g_logger) << "load config failed path=" << path
                                  << " error=" << e.what();
    }
    return config;
}

} // namespace bootstrap
} // namespace enterprise_ops
