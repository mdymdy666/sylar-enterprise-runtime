#include "../sylar/metrics/metrics.h"
/*
 * 学习说明：test_metrics 验证 Counter/Gauge/Summary/Timer 和文本导出格式。
 * 注意这里验证的是 sylar 自有 text metrics format v1，不是完整 Prometheus 协议。
 */

#include <assert.h>

void test_metrics_registry()
{
    sylar::metrics::MetricsRegistry registry;
    auto c = registry.counter("http.requests", "request count");
    c->inc();
    c->inc(2);
    assert(c->value() == 3);

    auto g = registry.gauge("db.connections");
    g->set(5);
    g->dec(2);
    assert(g->value() == 3);

    auto s = registry.summary("request.latency");
    s->observe(10);
    s->observe(30);
    assert(s->count() == 2);
    assert(s->avg() == 20);
    {
        sylar::metrics::Timer timer(s);
    }
    assert(s->count() == 3);

    std::string text = registry.exportText();
    assert(text.find("counter http_requests 3.000") != std::string::npos);
    assert(text.find("summary request_latency") != std::string::npos);
}

int main()
{
    test_metrics_registry();
    return 0;
}
