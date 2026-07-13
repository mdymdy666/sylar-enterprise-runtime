#ifndef SYLAR_GOVERNANCE_GOVERNANCE_H
#define SYLAR_GOVERNANCE_GOVERNANCE_H

#include "../netservice/netservice.h"
#include "../thread.h"
#include "../util.h"

#include <deque>
#include <map>
#include <memory>
#include <string>

/*
 * 模块架构说明：sylar/governance 是应用运行治理工具箱。
 *
 * 解决的问题：
 * - 真实 HTTP 服务需要限流、熔断、并发保护、请求体大小限制、TTL cache 和超时策略。
 * - 这些能力要能作为 netservice middleware 组合到企业应用中。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 netservice、Mutex、时间函数。
 * - 上层由 EnterpriseOpsApplication::installMiddleware 和 test_governance 使用。
 *
 * 实现边界：
 * - 当前是单进程本地治理，不是分布式限流或集群熔断。
 */
namespace sylar
{
namespace governance
{

// RateLimiter 是滑动窗口限流器，按 key 记录最近请求时间并定期修剪。
class RateLimiter
{
public:
    typedef std::shared_ptr<RateLimiter> ptr;

    RateLimiter(size_t max_requests = 100, uint64_t window_ms = 60000);
    bool allow(const std::string &key);
    size_t size(const std::string &key) const;
    void reset();

private:
    void prune(std::deque<uint64_t> &events, uint64_t now) const;

private:
    mutable Mutex m_mutex;
    size_t m_maxRequests;
    uint64_t m_windowMs;
    std::map<std::string, std::deque<uint64_t>> m_events;
};

// CircuitBreaker 是本地熔断器，失败过多进入 OPEN，超时后进入 HALF_OPEN 试探恢复。
class CircuitBreaker
{
public:
    typedef std::shared_ptr<CircuitBreaker> ptr;

    enum State
    {
        CLOSED = 0,
        OPEN,
        HALF_OPEN
    };

    CircuitBreaker(size_t failure_threshold = 5,
                   uint64_t open_timeout_ms = 30000);
    bool allow();
    void recordSuccess();
    void recordFailure();
    State state() const;
    std::string stateName() const;

private:
    mutable Mutex m_mutex;
    size_t m_failureThreshold;
    uint64_t m_openTimeoutMs;
    size_t m_failures = 0;
    uint64_t m_openedAtMs = 0;
    State m_state = CLOSED;
};

// ConcurrencyLimiter 保护当前进程内并发请求数，release 必须与 acquire 配对。
class ConcurrencyLimiter
{
public:
    typedef std::shared_ptr<ConcurrencyLimiter> ptr;

    explicit ConcurrencyLimiter(size_t max_concurrent = 100);
    bool acquire();
    void release();
    size_t current() const;
    size_t maxConcurrent() const { return m_maxConcurrent; }

private:
    mutable Mutex m_mutex;
    size_t m_maxConcurrent;
    size_t m_current = 0;
};

// BodySizeLimiter 根据 Content-Length 或 body 大小拒绝过大的 HTTP 请求。
class BodySizeLimiter
{
public:
    typedef std::shared_ptr<BodySizeLimiter> ptr;

    explicit BodySizeLimiter(size_t max_bytes = 1024 * 1024);
    bool check(netservice::Context::ptr ctx) const;
    netservice::HttpService::Middleware toMiddleware() const;

private:
    size_t m_maxBytes;
};

// TimeoutPolicy 提供简单 deadline 判断，供业务或治理代码统一超时语义。
class TimeoutPolicy
{
public:
    explicit TimeoutPolicy(uint64_t timeout_ms = 3000);
    uint64_t deadline() const;
    bool expired(uint64_t start_ms) const;
    uint64_t timeoutMs() const { return m_timeoutMs; }

private:
    uint64_t m_timeoutMs;
};

// TtlCache 是本地带过期时间的缓存；读取过期键时顺手删除，避免无界增长。
template <class K, class V>
class TtlCache
{
public:
    void put(const K &key, const V &value, uint64_t ttl_ms)
    {
        Mutex::Lock lock(m_mutex);
        Entry e;
        e.value = value;
        e.expires_at = sylar::GetCurrentMS() + ttl_ms;
        m_entries[key] = e;
    }

    bool get(const K &key, V &value)
    {
        Mutex::Lock lock(m_mutex);
        auto it = m_entries.find(key);
        if (it == m_entries.end())
        {
            return false;
        }
        if (it->second.expires_at < sylar::GetCurrentMS())
        {
            m_entries.erase(it);
            return false;
        }
        value = it->second.value;
        return true;
    }

    void erase(const K &key)
    {
        Mutex::Lock lock(m_mutex);
        m_entries.erase(key);
    }

    size_t size() const
    {
        Mutex::Lock lock(m_mutex);
        return m_entries.size();
    }

private:
    struct Entry
    {
        V value;
        uint64_t expires_at = 0;
    };

private:
    mutable Mutex m_mutex;
    std::map<K, Entry> m_entries;
};

netservice::HttpService::Middleware MakeRateLimitMiddleware(RateLimiter::ptr limiter,
                                                            const std::string &key_header = "X-Client-Id");
netservice::HttpService::Middleware MakeCircuitBreakerMiddleware(CircuitBreaker::ptr breaker);
netservice::HttpService::Middleware MakeConcurrencyMiddleware(ConcurrencyLimiter::ptr limiter);

} // namespace governance
} // namespace sylar

#endif
