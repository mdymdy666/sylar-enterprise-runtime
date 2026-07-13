#include "metrics.h"
#include "../util.h"

#include <iomanip>
#include <sstream>

namespace sylar
{
namespace metrics
{

Counter::Counter(const std::string &name, const std::string &help)
    : m_name(SanitizeMetricName(name)),
      m_help(help)
{
}

void Counter::inc(double value)
{
    Mutex::Lock lock(m_mutex);
    if (value > 0)
    {
        m_value += value;
    }
}

double Counter::value() const
{
    Mutex::Lock lock(m_mutex);
    return m_value;
}

Gauge::Gauge(const std::string &name, const std::string &help)
    : m_name(SanitizeMetricName(name)),
      m_help(help)
{
}

void Gauge::set(double value)
{
    Mutex::Lock lock(m_mutex);
    m_value = value;
}

void Gauge::inc(double value)
{
    Mutex::Lock lock(m_mutex);
    m_value += value;
}

void Gauge::dec(double value)
{
    Mutex::Lock lock(m_mutex);
    m_value -= value;
}

double Gauge::value() const
{
    Mutex::Lock lock(m_mutex);
    return m_value;
}

Summary::Summary(const std::string &name, const std::string &help)
    : m_name(SanitizeMetricName(name)),
      m_help(help)
{
}

void Summary::observe(double value)
{
    Mutex::Lock lock(m_mutex);
    if (m_count == 0)
    {
        m_min = value;
        m_max = value;
    }
    else
    {
        if (value < m_min)
        {
            m_min = value;
        }
        if (value > m_max)
        {
            m_max = value;
        }
    }
    ++m_count;
    m_sum += value;
}

uint64_t Summary::count() const
{
    Mutex::Lock lock(m_mutex);
    return m_count;
}

double Summary::sum() const
{
    Mutex::Lock lock(m_mutex);
    return m_sum;
}

double Summary::min() const
{
    Mutex::Lock lock(m_mutex);
    return m_min;
}

double Summary::max() const
{
    Mutex::Lock lock(m_mutex);
    return m_max;
}

double Summary::avg() const
{
    Mutex::Lock lock(m_mutex);
    return m_count ? m_sum / m_count : 0;
}

Timer::Timer(Summary::ptr summary)
    : m_summary(summary),
      m_begin_us(sylar::GetCurrentUS())
{
}

Timer::~Timer()
{
    stop();
}

void Timer::stop()
{
    if (m_stopped)
    {
        return;
    }
    m_stopped = true;
    if (m_summary)
    {
        uint64_t elapsed = sylar::GetCurrentUS() - m_begin_us;
        m_summary->observe((double)elapsed / 1000.0);
    }
}

Counter::ptr MetricsRegistry::counter(const std::string &name,
                                      const std::string &help)
{
    std::string key = SanitizeMetricName(name);
    Mutex::Lock lock(m_mutex);
    auto it = m_counters.find(key);
    if (it != m_counters.end())
    {
        return it->second;
    }
    Counter::ptr metric(new Counter(key, help));
    m_counters[key] = metric;
    return metric;
}

Gauge::ptr MetricsRegistry::gauge(const std::string &name,
                                  const std::string &help)
{
    std::string key = SanitizeMetricName(name);
    Mutex::Lock lock(m_mutex);
    auto it = m_gauges.find(key);
    if (it != m_gauges.end())
    {
        return it->second;
    }
    Gauge::ptr metric(new Gauge(key, help));
    m_gauges[key] = metric;
    return metric;
}

Summary::ptr MetricsRegistry::summary(const std::string &name,
                                      const std::string &help)
{
    std::string key = SanitizeMetricName(name);
    Mutex::Lock lock(m_mutex);
    auto it = m_summaries.find(key);
    if (it != m_summaries.end())
    {
        return it->second;
    }
    Summary::ptr metric(new Summary(key, help));
    m_summaries[key] = metric;
    return metric;
}

std::string MetricsRegistry::exportText() const
{
    std::map<std::string, Counter::ptr> counters;
    std::map<std::string, Gauge::ptr> gauges;
    std::map<std::string, Summary::ptr> summaries;
    {
        Mutex::Lock lock(m_mutex);
        counters = m_counters;
        gauges = m_gauges;
        summaries = m_summaries;
    }
    std::stringstream ss;
    // 明确声明为 sylar 自有文本格式，避免使用者误认为完整兼容 Prometheus exposition format。
    ss << "# sylar text metrics format v1\n";
    ss << std::fixed << std::setprecision(3);
    for (auto &i : counters)
    {
        if (!i.second->help().empty())
        {
            ss << "# HELP " << i.first << " " << i.second->help() << "\n";
        }
        ss << "counter " << i.first << " " << i.second->value() << "\n";
    }
    for (auto &i : gauges)
    {
        if (!i.second->help().empty())
        {
            ss << "# HELP " << i.first << " " << i.second->help() << "\n";
        }
        ss << "gauge " << i.first << " " << i.second->value() << "\n";
    }
    for (auto &i : summaries)
    {
        Summary::ptr s = i.second;
        if (!s->help().empty())
        {
            ss << "# HELP " << i.first << " " << s->help() << "\n";
        }
        ss << "summary " << i.first
           << " count=" << s->count()
           << " sum=" << s->sum()
           << " min=" << s->min()
           << " max=" << s->max()
           << " avg=" << s->avg() << "\n";
    }
    return ss.str();
}

void MetricsRegistry::clear()
{
    Mutex::Lock lock(m_mutex);
    m_counters.clear();
    m_gauges.clear();
    m_summaries.clear();
}

std::string SanitizeMetricName(const std::string &name)
{
    std::string out;
    for (char c : name)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == ':')
        {
            out.push_back(c);
        }
        else
        {
            out.push_back('_');
        }
    }
    if (out.empty())
    {
        return "metric";
    }
    if (out[0] >= '0' && out[0] <= '9')
    {
        out.insert(out.begin(), '_');
    }
    return out;
}

} // namespace metrics
} // namespace sylar
