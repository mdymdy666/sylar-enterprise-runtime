#ifndef SYLAR_ADMIN_ADMIN_H
#define SYLAR_ADMIN_ADMIN_H

#include "../audit/audit.h"
#include "../metrics/metrics.h"
#include "../netservice/netservice.h"
#include "../singleton.h"
#include "../thread.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/admin 提供应用管理端路由。
 *
 * 解决的问题：
 * - 企业应用需要统一暴露 /admin/health、/admin/metrics、/admin/audit/recent。
 * - 这些能力横跨 health registry、metrics registry 和 audit service。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 netservice、metrics、audit。
 * - 上层由 EnterpriseOpsApplication 安装，并由前端健康页面和测试访问。
 *
 * 主要调用链：
 * - AdminRouteInstaller::install -> Router 注册管理路由。
 * - /admin/health -> HealthRegistry::runChecks -> DB/RPC/security 检查。
 */
namespace sylar
{
namespace admin
{

// HealthCheckResult 是单个健康检查的结构化结果，最终会拼入 healthJson。
struct HealthCheckResult
{
    std::string name;
    bool healthy = true;
    std::string status = "UP";
    std::string message;
    uint64_t latency_ms = 0;

    std::string toJson() const;
};

// HealthRegistry 保存健康检查回调；runChecks 会逐个执行并记录耗时。
class HealthRegistry
{
public:
    typedef std::shared_ptr<HealthRegistry> ptr;
    typedef std::function<HealthCheckResult()> Check;

    bool registerCheck(const std::string &name, Check check);
    bool unregisterCheck(const std::string &name);
    std::vector<HealthCheckResult> runChecks() const;
    std::string healthJson() const;
    void clear();

private:
    mutable Mutex m_mutex;
    std::map<std::string, Check> m_checks;
};

typedef sylar::Singleton<HealthRegistry> HealthMgr;

// AdminRouteInstaller 把 health/metrics/audit 三类管理能力挂到 netservice Router。
class AdminRouteInstaller
{
public:
    AdminRouteInstaller(HealthRegistry::ptr health = nullptr,
                        metrics::MetricsRegistry::ptr metrics = nullptr,
                        audit::AuditService::ptr audit = nullptr);

    void install(netservice::HttpService &service);
    void install(netservice::Router::ptr router);

private:
    int32_t health(netservice::Context::ptr ctx);
    int32_t metrics(netservice::Context::ptr ctx);
    int32_t recentAudit(netservice::Context::ptr ctx);

private:
    HealthRegistry::ptr m_health;
    metrics::MetricsRegistry::ptr m_metrics;
    audit::AuditService::ptr m_audit;
};

HealthCheckResult MakeStaticHealth(const std::string &name,
                                   bool healthy,
                                   const std::string &message);

} // namespace admin
} // namespace sylar

#endif
