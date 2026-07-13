#include "../sylar/audit/audit.h"
/*
 * 学习说明：test_audit 验证内存/文件审计 sink、最近事件查询和 HTTP 审计 helper。
 * 重点观察审计既要可查最近记录，又不能无限占用内存。
 */

#include <assert.h>
#include <cstdio>

void test_memory_and_file_sink()
{
    sylar::audit::MemoryAuditSink::ptr memory(
        new sylar::audit::MemoryAuditSink(3));
    sylar::audit::AuditEvent e;
    e.trace_id = "t1";
    e.tenant_id = 1;
    e.user_id = 2;
    e.actor = "alice";
    e.action = "orders.create";
    e.result = "OK";
    assert(memory->append(e));
    e.action = "orders.reject";
    e.result = "DENIED";
    assert(memory->append(e));

    sylar::audit::AuditQuery q;
    q.tenant_id = 1;
    q.result = "DENIED";
    auto events = memory->recent(q);
    assert(events.size() == 1);
    assert(events[0].action == "orders.reject");

    const char *path = "/tmp/sylar_audit_test.log";
    std::remove(path);
    sylar::audit::FileAuditSink file(path, memory);
    assert(file.append(e));
    events = file.recent(sylar::audit::AuditQuery());
    assert(!events.empty());
}

void test_service_helpers()
{
    sylar::audit::AuditService svc;
    sylar::audit::MemoryAuditSink::ptr memory(
        new sylar::audit::MemoryAuditSink(10));
    svc.addSink(memory);
    sylar::audit::AuditEvent e;
    e.action = "security.login";
    e.result = "OK";
    assert(svc.append(e));
    auto recent = svc.recent();
    assert(recent.size() == 1);
    assert(recent[0].id == 1);
    std::string json = sylar::audit::RecentEventsJson(recent);
    assert(json.find("security.login") != std::string::npos);
}

void test_http_audit_middleware()
{
    sylar::audit::AuditService::ptr svc(new sylar::audit::AuditService);
    sylar::audit::MemoryAuditSink::ptr memory(
        new sylar::audit::MemoryAuditSink(10));
    svc->addSink(memory);

    sylar::netservice::HttpService service;
    service.addMiddleware(sylar::audit::MakeHttpAuditMiddleware(svc));
    service.getRouter()->addGet("/ping", [](sylar::netservice::Context::ptr ctx) {
        ctx->text(sylar::http::HttpStatus::OK, "pong");
        return 0;
    });

    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    req->setPath("/ping");
    req->setMethod(sylar::http::HttpMethod::GET);
    sylar::netservice::Context::ptr ctx(
        new sylar::netservice::Context(req, rsp, nullptr));
    assert(service.handle(ctx) == 0);
    assert(memory->size() == 1);
}

int main()
{
    test_memory_and_file_sink();
    test_service_helpers();
    test_http_audit_middleware();
    return 0;
}
