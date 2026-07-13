#include "../sylar/admin/admin.h"
/*
 * 学习说明：test_admin 验证健康检查 registry、metrics 导出和最近审计 admin 路由。
 * 它展示 admin 模块如何把 audit/metrics/health 三个横切能力挂到 HTTP 路由上。
 */

#include <assert.h>

static sylar::netservice::Context::ptr make_ctx(const std::string &path)
{
    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    req->setPath(path);
    req->setMethod(sylar::http::HttpMethod::GET);
    return sylar::netservice::Context::ptr(
        new sylar::netservice::Context(req, rsp, nullptr));
}

void test_health_registry()
{
    sylar::admin::HealthRegistry registry;
    assert(registry.registerCheck("self", []() {
        return sylar::admin::MakeStaticHealth("self", true, "ok");
    }));
    assert(!registry.registerCheck("self", []() {
        return sylar::admin::MakeStaticHealth("self", true, "dupe");
    }));
    std::string json = registry.healthJson();
    assert(json.find("\"status\":\"UP\"") != std::string::npos);
    assert(json.find("\"self\"") != std::string::npos);
}

void test_admin_routes()
{
    sylar::admin::HealthRegistry::ptr health(new sylar::admin::HealthRegistry);
    health->registerCheck("unit", []() {
        return sylar::admin::MakeStaticHealth("unit", true, "ok");
    });
    sylar::metrics::MetricsRegistry::ptr metrics(new sylar::metrics::MetricsRegistry);
    metrics->counter("unit_requests")->inc();
    sylar::audit::AuditService::ptr audit(new sylar::audit::AuditService);
    sylar::audit::MemoryAuditSink::ptr sink(new sylar::audit::MemoryAuditSink);
    audit->addSink(sink);
    sylar::audit::AuditEvent event;
    event.action = "unit";
    event.result = "OK";
    audit->append(event);

    sylar::netservice::HttpService service;
    sylar::admin::AdminRouteInstaller installer(health, metrics, audit);
    installer.install(service);

    auto ctx = make_ctx("/admin/health");
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::OK);
    assert(ctx->getResponse()->getBody().find("\"unit\"") != std::string::npos);

    ctx = make_ctx("/admin/metrics");
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getBody().find("unit_requests") != std::string::npos);

    ctx = make_ctx("/admin/audit/recent");
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getBody().find("\"unit\"") != std::string::npos);
}

int main()
{
    test_health_registry();
    test_admin_routes();
    return 0;
}
