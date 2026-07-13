#include "../sylar/governance/governance.h"
/*
 * 学习说明：test_governance 验证限流、熔断、并发保护、请求体大小限制、TTL cache 和超时策略。
 * 读者可用本文件理解治理模块是单进程本地策略，而不是分布式治理系统。
 */

#include <assert.h>
#include <unistd.h>

void test_rate_limit()
{
    sylar::governance::RateLimiter limiter(2, 1000);
    assert(limiter.allow("a"));
    assert(limiter.allow("a"));
    assert(!limiter.allow("a"));
    assert(limiter.allow("b"));
}

void test_circuit_breaker()
{
    sylar::governance::CircuitBreaker breaker(2, 1);
    assert(breaker.allow());
    breaker.recordFailure();
    assert(breaker.state() == sylar::governance::CircuitBreaker::CLOSED);
    breaker.recordFailure();
    assert(breaker.state() == sylar::governance::CircuitBreaker::OPEN);
    assert(!breaker.allow());
    usleep(2000);
    assert(breaker.allow());
    assert(breaker.state() == sylar::governance::CircuitBreaker::HALF_OPEN);
    breaker.recordSuccess();
    assert(breaker.state() == sylar::governance::CircuitBreaker::CLOSED);
}

void test_limiters_and_cache()
{
    sylar::governance::ConcurrencyLimiter limiter(1);
    assert(limiter.acquire());
    assert(!limiter.acquire());
    limiter.release();
    assert(limiter.current() == 0);

    sylar::governance::TtlCache<std::string, int> cache;
    cache.put("a", 7, 1000);
    int value = 0;
    assert(cache.get("a", value));
    assert(value == 7);
    cache.put("b", 8, 1);
    usleep(2000);
    assert(!cache.get("b", value));
}

void test_body_size_middleware()
{
    sylar::netservice::HttpService service;
    sylar::governance::BodySizeLimiter limiter(3);
    service.addMiddleware(limiter.toMiddleware());
    service.getRouter()->addPost("/body", [](sylar::netservice::Context::ptr ctx) {
        ctx->text(sylar::http::HttpStatus::OK, "ok");
        return 0;
    });
    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    req->setPath("/body");
    req->setMethod(sylar::http::HttpMethod::POST);
    req->setBody("toolong");
    sylar::netservice::Context::ptr ctx(
        new sylar::netservice::Context(req, rsp, nullptr));
    assert(service.handle(ctx) == 0);
    assert(rsp->getStatus() == sylar::http::HttpStatus::PAYLOAD_TOO_LARGE);
}

int main()
{
    test_rate_limit();
    test_circuit_breaker();
    test_limiters_and_cache();
    test_body_size_middleware();
    return 0;
}
