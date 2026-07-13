#include "../sylar/netservice/netservice.h"
/*
 * 学习说明：test_netservice 验证应用级 HTTP 封装：路由匹配、路径参数、中间件、过滤器和错误处理。
 * 阅读时建议把每个断言对应到 HttpService::handle -> middleware -> Router::handle 的调用链。
 */

#include <assert.h>
#include <sstream>
#include <thread>
#include <vector>
#include <yaml-cpp/yaml.h>

sylar::netservice::Context::ptr make_ctx(const std::string &path,
                                         sylar::http::HttpMethod method)
{
    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    req->setPath(path);
    req->setMethod(method);
    return sylar::netservice::Context::ptr(
        new sylar::netservice::Context(req, rsp, nullptr));
}

void test_router()
{
    sylar::netservice::Router router;
    bool called = false;
    router.addGet("/users/{id}", [&](sylar::netservice::Context::ptr ctx) {
        called = true;
        assert(ctx->getRouteParam("id") == "42");
        ctx->json(sylar::http::HttpStatus::OK, "{\"ok\":true}");
        return 0;
    });

    auto ctx = make_ctx("/users/42", sylar::http::HttpMethod::GET);
    assert(router.handle(ctx) == 0);
    assert(called);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::OK);
    assert(ctx->getResponse()->getHeader("X-Trace-Id") == ctx->getTraceId());

    ctx = make_ctx("/users/42", sylar::http::HttpMethod::POST);
    assert(router.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::METHOD_NOT_ALLOWED);

    ctx = make_ctx("/missing", sylar::http::HttpMethod::GET);
    assert(router.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::NOT_FOUND);

    router.addGet("/files/*", [](sylar::netservice::Context::ptr ctx) {
        ctx->text(sylar::http::HttpStatus::OK, "wildcard");
        return 0;
    });
    ctx = make_ctx("/files/a/b/c", sylar::http::HttpMethod::GET);
    assert(router.handle(ctx) == 0);
    assert(ctx->getResponse()->getBody() == "wildcard");
}

void test_service_middleware_and_config()
{
    sylar::netservice::HttpService service;
    std::string order;

    service.addMiddleware([&](sylar::netservice::Context::ptr ctx,
                              sylar::netservice::HttpService::Next next) {
        order += "A";
        ctx->setAttribute("mw", "ok");
        int32_t rt = next();
        order += "B";
        return rt;
    });

    service.getRouter()->addGet("/ping", [&](sylar::netservice::Context::ptr ctx) {
        assert(ctx->getAttribute("mw") == "ok");
        order += "H";
        ctx->text(sylar::http::HttpStatus::OK, "pong");
        return 0;
    });

    auto ctx = make_ctx("/ping", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getBody() == "pong");
    assert(order == "AHB");

    YAML::Node node = YAML::Load(
        "netservice:\n"
        "  error:\n"
        "    detail: true\n");
    service.reloadConfig(node);
    service.getRouter()->addGet("/throw", [](sylar::netservice::Context::ptr) {
        throw std::runtime_error("visible error");
        return 0;
    });
    ctx = make_ctx("/throw", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::INTERNAL_SERVER_ERROR);
    assert(ctx->getResponse()->getBody().find("visible error") != std::string::npos);

    YAML::Node missing = YAML::Load("netservice:\n  trace:\n    enabled: false\n");
    service.reloadConfig(missing);
    ctx = make_ctx("/ping", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getBody() == "pong");
    assert(service.stop());
    assert(service.stop());
}

void test_service_concurrent_user_extension()
{
    sylar::netservice::HttpService service;
    sylar::Mutex mutex;
    int calls = 0;

    service.addMiddleware([&](sylar::netservice::Context::ptr ctx,
                              sylar::netservice::HttpService::Next next) {
        ctx->setAttribute("tenant", "unit");
        return next();
    });

    service.getRouter()->addGet("/concurrent/{id}",
                                [&](sylar::netservice::Context::ptr ctx) {
                                    assert(ctx->getAttribute("tenant") == "unit");
                                    assert(!ctx->getRouteParam("id").empty());
                                    {
                                        sylar::Mutex::Lock lock(mutex);
                                        ++calls;
                                    }
                                    ctx->json(sylar::http::HttpStatus::OK,
                                              "{\"ok\":true}");
                                    return 0;
                                });

    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
    {
        threads.push_back(std::thread([&service, i]() {
            auto ctx = make_ctx("/concurrent/" + std::to_string(i),
                                sylar::http::HttpMethod::GET);
            assert(service.handle(ctx) == 0);
            assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::OK);
        }));
    }
    for (auto &i : threads)
    {
        i.join();
    }
    assert(calls == 8);
}

void test_error_helpers()
{
    std::string escaped = sylar::netservice::JsonEscape("a\"b\\c\n");
    assert(escaped == "a\\\"b\\\\c\\n");
    std::string body = sylar::netservice::MakeJsonError(400, "bad \"input\"", "t1");
    assert(body.find("\\\"input\\\"") != std::string::npos);
}

class UnitErrorHandler : public sylar::netservice::IErrorHandler
{
public:
    typedef std::shared_ptr<UnitErrorHandler> ptr;

    void handle(sylar::netservice::Context::ptr ctx,
                sylar::http::HttpStatus status,
                const std::string &message) override
    {
        std::stringstream ss;
        ss << "{\"status\":" << (int)status
           << ",\"message\":\"" << sylar::netservice::JsonEscape(message)
           << "\",\"custom\":true}";
        ctx->json(status, ss.str());
    }
};

void test_extension_interfaces()
{
    sylar::netservice::HttpService service;
    std::string order;

    sylar::netservice::HttpService::MiddlewareSpec disabled;
    disabled.name = "disabled";
    disabled.order = 1;
    disabled.enabled = false;
    disabled.middleware = [&](sylar::netservice::Context::ptr,
                              sylar::netservice::HttpService::Next next) {
        order += "X";
        return next();
    };
    assert(service.addMiddleware(disabled));
    assert(!service.addMiddleware(disabled));

    sylar::netservice::HttpService::MiddlewareSpec first;
    first.name = "first";
    first.order = 10;
    first.middleware = [&](sylar::netservice::Context::ptr ctx,
                           sylar::netservice::HttpService::Next next) {
        order += "A";
        ctx->setAttribute("mw.first", "1");
        return next();
    };
    assert(service.addMiddleware(first));

    sylar::netservice::HttpService::MiddlewareSpec second;
    second.name = "second";
    second.order = 20;
    second.middleware = [&](sylar::netservice::Context::ptr ctx,
                            sylar::netservice::HttpService::Next next) {
        order += "B";
        ctx->setAttribute("mw.second", "1");
        return next();
    };
    assert(service.addMiddleware(second));

    int after_count = 0;
    service.addFilter(
        [](sylar::netservice::Context::ptr ctx) {
            ctx->setAttributeEx<int>("typed.id", 42);
            return true;
        },
        [&](sylar::netservice::Context::ptr ctx, int32_t result) {
            (void)result;
            int value = 0;
            assert(ctx->getAttributeEx<int>("typed.id", value));
            assert(value == 42);
            std::string wrong;
            assert(!ctx->getAttributeEx<std::string>("typed.id", wrong));
            ++after_count;
        });

    auto api = service.group("/api/v1");
    assert(api.addGet("/items/{id}", [](sylar::netservice::Context::ptr ctx) {
        assert(ctx->getAttribute("mw.first") == "1");
        int value = 0;
        assert(ctx->getAttributeEx<int>("typed.id", value));
        ctx->json(sylar::http::HttpStatus::OK,
                  "{\"id\":\"" +
                      sylar::netservice::JsonEscape(ctx->getRouteParam("id")) +
                      "\",\"typed\":" + std::to_string(value) + "}");
        return 0;
    }));
    assert(!api.addGet("/items/{id}", [](sylar::netservice::Context::ptr) {
        return 0;
    }));

    auto ctx = make_ctx("/api/v1/items/9", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::OK);
    assert(ctx->getResponse()->getBody().find("\"id\":\"9\"") != std::string::npos);
    assert(order == "AB");
    assert(after_count == 1);

    assert(service.setMiddlewareEnabled("second", false));
    assert(!service.setMiddlewareEnabled("missing", false));
    order.clear();
    ctx = make_ctx("/api/v1/items/10", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(order == "A");

    service.setErrorHandler(UnitErrorHandler::ptr(new UnitErrorHandler));
    assert(api.addGet("/boom", [](sylar::netservice::Context::ptr) {
        throw std::runtime_error("boom");
        return 0;
    }));
    ctx = make_ctx("/api/v1/boom", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() ==
           sylar::http::HttpStatus::INTERNAL_SERVER_ERROR);
    assert(ctx->getResponse()->getBody().find("\"custom\":true") !=
           std::string::npos);
    assert(after_count == 3);
}

void test_filter_interrupt()
{
    sylar::netservice::HttpService service;
    int after_count = 0;
    service.addFilter(
        [](sylar::netservice::Context::ptr ctx) {
            ctx->json(sylar::http::HttpStatus::FORBIDDEN,
                      "{\"error\":\"blocked\"}");
            return false;
        },
        [&](sylar::netservice::Context::ptr ctx, int32_t) {
            assert(ctx->getResponse()->getStatus() ==
                   sylar::http::HttpStatus::FORBIDDEN);
            ++after_count;
        });
    service.getRouter()->addGet("/blocked",
                                [](sylar::netservice::Context::ptr) {
                                    assert(false);
                                    return 0;
                                });
    auto ctx = make_ctx("/blocked", sylar::http::HttpMethod::GET);
    assert(service.handle(ctx) == 0);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::FORBIDDEN);
    assert(after_count == 1);
}

int main()
{
    test_router();
    test_service_middleware_and_config();
    test_service_concurrent_user_extension();
    test_error_helpers();
    test_extension_interfaces();
    test_filter_interrupt();
    return 0;
}
