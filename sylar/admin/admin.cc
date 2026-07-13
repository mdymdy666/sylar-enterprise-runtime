#include "admin.h"
#include "../util.h"

#include <sstream>

namespace sylar
{
namespace admin
{

std::string HealthCheckResult::toJson() const
{
    std::stringstream ss;
    ss << "{\"name\":\"" << netservice::JsonEscape(name)
       << "\",\"healthy\":" << (healthy ? "true" : "false")
       << ",\"status\":\"" << netservice::JsonEscape(status)
       << "\",\"message\":\"" << netservice::JsonEscape(message)
       << "\",\"latency_ms\":" << latency_ms << "}";
    return ss.str();
}

bool HealthRegistry::registerCheck(const std::string &name, Check check)
{
    if (name.empty() || !check)
    {
        return false;
    }
    Mutex::Lock lock(m_mutex);
    if (m_checks.find(name) != m_checks.end())
    {
        return false;
    }
    m_checks[name] = check;
    return true;
}

bool HealthRegistry::unregisterCheck(const std::string &name)
{
    Mutex::Lock lock(m_mutex);
    return m_checks.erase(name) > 0;
}

std::vector<HealthCheckResult> HealthRegistry::runChecks() const
{
    std::map<std::string, Check> checks;
    {
        Mutex::Lock lock(m_mutex);
        checks = m_checks;
    }
    std::vector<HealthCheckResult> out;
    for (auto &i : checks)
    {
        uint64_t begin = sylar::GetCurrentMS();
        HealthCheckResult result;
        try
        {
            result = i.second();
        }
        catch (std::exception &e)
        {
            result.name = i.first;
            result.healthy = false;
            result.status = "DOWN";
            result.message = e.what();
        }
        catch (...)
        {
            result.name = i.first;
            result.healthy = false;
            result.status = "DOWN";
            result.message = "unknown health check exception";
        }
        if (result.name.empty())
        {
            result.name = i.first;
        }
        result.latency_ms = sylar::GetCurrentMS() - begin;
        out.push_back(result);
    }
    return out;
}

std::string HealthRegistry::healthJson() const
{
    std::vector<HealthCheckResult> checks = runChecks();
    bool healthy = true;
    for (auto &i : checks)
    {
        healthy = healthy && i.healthy;
    }
    std::stringstream ss;
    ss << "{\"status\":\"" << (healthy ? "UP" : "DOWN")
       << "\",\"healthy\":" << (healthy ? "true" : "false")
       << ",\"time_ms\":" << sylar::GetCurrentMS()
       << ",\"checks\":[";
    for (size_t i = 0; i < checks.size(); ++i)
    {
        if (i)
        {
            ss << ",";
        }
        ss << checks[i].toJson();
    }
    ss << "]}";
    return ss.str();
}

void HealthRegistry::clear()
{
    Mutex::Lock lock(m_mutex);
    m_checks.clear();
}

AdminRouteInstaller::AdminRouteInstaller(HealthRegistry::ptr health,
                                         metrics::MetricsRegistry::ptr registry,
                                         audit::AuditService::ptr audit_service)
    : m_health(health ? health : HealthRegistry::ptr(HealthMgr::GetInstance(), [](HealthRegistry *) {})),
      m_metrics(registry ? registry : metrics::MetricsRegistry::ptr(metrics::MetricsMgr::GetInstance(), [](metrics::MetricsRegistry *) {})),
      m_audit(audit_service ? audit_service : audit::AuditService::ptr(audit::AuditMgr::GetInstance(), [](audit::AuditService *) {}))
{
}

void AdminRouteInstaller::install(netservice::HttpService &service)
{
    install(service.getRouter());
}

void AdminRouteInstaller::install(netservice::Router::ptr router)
{
    if (!router)
    {
        return;
    }
    HealthRegistry::ptr health_registry = m_health;
    metrics::MetricsRegistry::ptr metrics_registry = m_metrics;
    audit::AuditService::ptr audit_service = m_audit;
    router->addGetSafe("/admin/health",
                       [health_registry](netservice::Context::ptr ctx) {
                           std::string body = health_registry ? health_registry->healthJson()
                                                              : "{\"status\":\"UNKNOWN\",\"checks\":[]}";
                           ctx->json(http::HttpStatus::OK, body);
                           return 0;
                       },
                       "admin.health");
    router->addGetSafe("/admin/metrics",
                       [metrics_registry](netservice::Context::ptr ctx) {
                           std::string body = metrics_registry ? metrics_registry->exportText() : "";
                           ctx->text(http::HttpStatus::OK, body, "text/plain");
                           return 0;
                       },
                       "admin.metrics");
    router->addGetSafe("/admin/audit/recent",
                       [audit_service](netservice::Context::ptr ctx) {
                           audit::AuditQuery query;
                           try
                           {
                               query.limit = std::stoul(ctx->getParam("limit", "50"));
                           }
                           catch (...)
                           {
                               query.limit = 50;
                           }
                           std::string body = audit_service ? audit::RecentEventsJson(audit_service->recent(query))
                                                            : "{\"events\":[]}";
                           ctx->json(http::HttpStatus::OK, body);
                           return 0;
                       },
                       "admin.audit.recent");
}

int32_t AdminRouteInstaller::health(netservice::Context::ptr ctx)
{
    std::string body = m_health ? m_health->healthJson()
                                : "{\"status\":\"UNKNOWN\",\"checks\":[]}";
    ctx->json(http::HttpStatus::OK, body);
    return 0;
}

int32_t AdminRouteInstaller::metrics(netservice::Context::ptr ctx)
{
    std::string body = m_metrics ? m_metrics->exportText() : "";
    ctx->text(http::HttpStatus::OK, body, "text/plain");
    return 0;
}

int32_t AdminRouteInstaller::recentAudit(netservice::Context::ptr ctx)
{
    audit::AuditQuery query;
    query.limit = (size_t)ctx->getParam("limit", "50").empty()
                      ? 50
                      : std::stoul(ctx->getParam("limit", "50"));
    std::string body = m_audit ? audit::RecentEventsJson(m_audit->recent(query))
                               : "{\"events\":[]}";
    ctx->json(http::HttpStatus::OK, body);
    return 0;
}

HealthCheckResult MakeStaticHealth(const std::string &name,
                                   bool healthy,
                                   const std::string &message)
{
    HealthCheckResult result;
    result.name = name;
    result.healthy = healthy;
    result.status = healthy ? "UP" : "DOWN";
    result.message = message;
    return result;
}

} // namespace admin
} // namespace sylar
