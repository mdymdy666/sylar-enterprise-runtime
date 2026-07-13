#ifndef SYLAR_METRICS_METRICS_H
#define SYLAR_METRICS_METRICS_H

#include "../singleton.h"
#include "../thread.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/metrics 是轻量指标采集和文本导出层。
 *
 * 解决的问题：
 * - 应用需要请求量、耗时、健康等观测数据，但本项目不引入完整 Prometheus 客户端。
 * - Counter/Gauge/Summary 覆盖最小可用指标模型，AdminRouteInstaller 负责导出。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 Mutex、util 时间函数。
 * - 上层由 netservice middleware、enterprise app dashboard/admin metrics 和 tests 使用。
 *
 * 已知边界：
 * - exportText 是 sylar text metrics format v1，不承诺完整 Prometheus 兼容。
 */
namespace sylar
{
namespace metrics
{

// Counter 表示只增不减的累计值，例如 HTTP 请求总数。
class Counter
{
public:
    typedef std::shared_ptr<Counter> ptr;

    Counter(const std::string &name = "", const std::string &help = "");
    void inc(double value = 1.0);
    double value() const;
    const std::string &name() const { return m_name; }
    const std::string &help() const { return m_help; }

private:
    mutable Mutex m_mutex;
    std::string m_name;
    std::string m_help;
    double m_value = 0;
};

// Gauge 表示可增可减的瞬时值，例如当前并发数。
class Gauge
{
public:
    typedef std::shared_ptr<Gauge> ptr;

    Gauge(const std::string &name = "", const std::string &help = "");
    void set(double value);
    void inc(double value = 1.0);
    void dec(double value = 1.0);
    double value() const;
    const std::string &name() const { return m_name; }
    const std::string &help() const { return m_help; }

private:
    mutable Mutex m_mutex;
    std::string m_name;
    std::string m_help;
    double m_value = 0;
};

// Summary 记录 count/sum/min/max/avg，适合请求耗时和业务处理耗时。
class Summary
{
public:
    typedef std::shared_ptr<Summary> ptr;

    Summary(const std::string &name = "", const std::string &help = "");
    void observe(double value);
    uint64_t count() const;
    double sum() const;
    double min() const;
    double max() const;
    double avg() const;
    const std::string &name() const { return m_name; }
    const std::string &help() const { return m_help; }

private:
    mutable Mutex m_mutex;
    std::string m_name;
    std::string m_help;
    uint64_t m_count = 0;
    double m_sum = 0;
    double m_min = 0;
    double m_max = 0;
};

// Timer 是 Summary 的 RAII 计时器，析构时自动 observe，适合异常路径也统计耗时。
class Timer
{
public:
    explicit Timer(Summary::ptr summary);
    ~Timer();
    void stop();

private:
    Summary::ptr m_summary;
    uint64_t m_begin_us = 0;
    bool m_stopped = false;
};

// MetricsRegistry 是进程内指标注册表，按名称复用指标对象，导出时复制快照避免长时间持锁。
class MetricsRegistry
{
public:
    typedef std::shared_ptr<MetricsRegistry> ptr;

    Counter::ptr counter(const std::string &name,
                         const std::string &help = "");
    Gauge::ptr gauge(const std::string &name,
                     const std::string &help = "");
    Summary::ptr summary(const std::string &name,
                         const std::string &help = "");
    std::string exportText() const;
    void clear();

private:
    mutable Mutex m_mutex;
    std::map<std::string, Counter::ptr> m_counters;
    std::map<std::string, Gauge::ptr> m_gauges;
    std::map<std::string, Summary::ptr> m_summaries;
};

typedef sylar::Singleton<MetricsRegistry> MetricsMgr;

std::string SanitizeMetricName(const std::string &name);

} // namespace metrics
} // namespace sylar

#endif
