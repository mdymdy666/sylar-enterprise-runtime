#include "function_log_appender.h"
#include "../sylar/sylar.h"

#include <assert.h>
#include <vector>

static void demo_log_appender()
{
    sylar::Logger::ptr logger(new sylar::Logger("user_demo"));
    logger->clearAppenders();

    std::vector<std::string> lines;
    sylar_user::FunctionLogAppender::ptr appender(
        new sylar_user::FunctionLogAppender(
            [&](const std::string &line, sylar::LogEvent::ptr event) {
                // User code can send the formatted line to metrics, a queue,
                // an alert system, or a test probe. Keep the callback fast.
                assert(event->getLogger()->getName() == "user_demo");
                lines.push_back(line);
            }));
    appender->setLevel(sylar::LogLevel::INFO);
    logger->addAppender(appender);

    SYLAR_LOG_DEBUG(logger) << "filtered";
    SYLAR_LOG_INFO(logger) << "callback appender works";
    assert(lines.size() == 1);
    assert(lines[0].find("callback appender works") != std::string::npos);
}

static sylar::netservice::Context::ptr make_context()
{
    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    req->setMethod(sylar::http::HttpMethod::GET);
    req->setPath("/user/plugin");
    return sylar::netservice::Context::ptr(
        new sylar::netservice::Context(req, rsp, nullptr));
}

static void demo_http_extension()
{
    sylar::netservice::HttpService service;

    service.addMiddleware([](sylar::netservice::Context::ptr ctx,
                             sylar::netservice::HttpService::Next next) {
        // Middleware is a user extension point. It can add auth, rate limit,
        // trace tags, or request-scoped attributes before the route handler.
        ctx->setAttribute("user.middleware", "visited");
        return next();
    });

    service.getRouter()->addGet("/user/{name}",
                                [](sylar::netservice::Context::ptr ctx) {
                                    assert(ctx->getAttribute("user.middleware") == "visited");
                                    ctx->json(sylar::http::HttpStatus::OK,
                                              "{\"hello\":\"" +
                                                  sylar::netservice::JsonEscape(
                                                      ctx->getRouteParam("name")) +
                                                  "\"}");
                                    return 0;
                                });

    auto ctx = make_context();
    service.handle(ctx);
    assert(ctx->getResponse()->getStatus() == sylar::http::HttpStatus::OK);
    assert(ctx->getResponse()->getBody().find("plugin") != std::string::npos);
}

int main()
{
    sylar::InitUtil();
    demo_log_appender();
    demo_http_extension();
    return 0;
}
