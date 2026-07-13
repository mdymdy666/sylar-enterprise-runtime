#include "governance.h"

namespace sylar
{
namespace governance
{

RateLimiter::RateLimiter(size_t max_requests, uint64_t window_ms)
    : m_maxRequests(max_requests ? max_requests : 1),
      m_windowMs(window_ms ? window_ms : 1000)
{
}

bool RateLimiter::allow(const std::string &key)
{
    Mutex::Lock lock(m_mutex);
    uint64_t now = sylar::GetCurrentMS();
    std::deque<uint64_t> &events = m_events[key];
    prune(events, now);
    if (events.size() >= m_maxRequests)
    {
        return false;
    }
    events.push_back(now);
    return true;
}

size_t RateLimiter::size(const std::string &key) const
{
    Mutex::Lock lock(m_mutex);
    auto it = m_events.find(key);
    return it == m_events.end() ? 0 : it->second.size();
}

void RateLimiter::reset()
{
    Mutex::Lock lock(m_mutex);
    m_events.clear();
}

void RateLimiter::prune(std::deque<uint64_t> &events, uint64_t now) const
{
    while (!events.empty() && events.front() + m_windowMs <= now)
    {
        events.pop_front();
    }
}

CircuitBreaker::CircuitBreaker(size_t failure_threshold,
                               uint64_t open_timeout_ms)
    : m_failureThreshold(failure_threshold ? failure_threshold : 1),
      m_openTimeoutMs(open_timeout_ms ? open_timeout_ms : 1000)
{
}

bool CircuitBreaker::allow()
{
    Mutex::Lock lock(m_mutex);
    if (m_state == CLOSED)
    {
        return true;
    }
    uint64_t now = sylar::GetCurrentMS();
    if (m_state == OPEN && m_openedAtMs + m_openTimeoutMs <= now)
    {
        m_state = HALF_OPEN;
        return true;
    }
    return m_state == HALF_OPEN;
}

void CircuitBreaker::recordSuccess()
{
    Mutex::Lock lock(m_mutex);
    m_failures = 0;
    m_state = CLOSED;
    m_openedAtMs = 0;
}

void CircuitBreaker::recordFailure()
{
    Mutex::Lock lock(m_mutex);
    ++m_failures;
    if (m_state == HALF_OPEN || m_failures >= m_failureThreshold)
    {
        m_state = OPEN;
        m_openedAtMs = sylar::GetCurrentMS();
    }
}

CircuitBreaker::State CircuitBreaker::state() const
{
    Mutex::Lock lock(m_mutex);
    return m_state;
}

std::string CircuitBreaker::stateName() const
{
    State s = state();
    if (s == CLOSED)
    {
        return "CLOSED";
    }
    if (s == OPEN)
    {
        return "OPEN";
    }
    return "HALF_OPEN";
}

ConcurrencyLimiter::ConcurrencyLimiter(size_t max_concurrent)
    : m_maxConcurrent(max_concurrent ? max_concurrent : 1)
{
}

bool ConcurrencyLimiter::acquire()
{
    Mutex::Lock lock(m_mutex);
    if (m_current >= m_maxConcurrent)
    {
        return false;
    }
    ++m_current;
    return true;
}

void ConcurrencyLimiter::release()
{
    Mutex::Lock lock(m_mutex);
    if (m_current)
    {
        --m_current;
    }
}

size_t ConcurrencyLimiter::current() const
{
    Mutex::Lock lock(m_mutex);
    return m_current;
}

BodySizeLimiter::BodySizeLimiter(size_t max_bytes)
    : m_maxBytes(max_bytes)
{
}

bool BodySizeLimiter::check(netservice::Context::ptr ctx) const
{
    return !ctx || !ctx->getRequest() ||
           ctx->getRequest()->getBody().size() <= m_maxBytes;
}

netservice::HttpService::Middleware BodySizeLimiter::toMiddleware() const
{
    size_t max = m_maxBytes;
    return [max](netservice::Context::ptr ctx,
                 netservice::HttpService::Next next) {
        if (ctx && ctx->getRequest() &&
            ctx->getRequest()->getBody().size() > max)
        {
            ctx->json(http::HttpStatus::PAYLOAD_TOO_LARGE,
                      netservice::MakeJsonError(413, "payload too large",
                                                ctx->getTraceId()));
            return 0;
        }
        return next();
    };
}

TimeoutPolicy::TimeoutPolicy(uint64_t timeout_ms)
    : m_timeoutMs(timeout_ms)
{
}

uint64_t TimeoutPolicy::deadline() const
{
    return sylar::GetCurrentMS() + m_timeoutMs;
}

bool TimeoutPolicy::expired(uint64_t start_ms) const
{
    return sylar::GetCurrentMS() > start_ms + m_timeoutMs;
}

netservice::HttpService::Middleware MakeRateLimitMiddleware(RateLimiter::ptr limiter,
                                                            const std::string &key_header)
{
    return [limiter, key_header](netservice::Context::ptr ctx,
                                 netservice::HttpService::Next next) {
        if (!limiter)
        {
            return next();
        }
        std::string key = ctx->getHeader(key_header, "");
        if (key.empty())
        {
            key = ctx->getRequest() ? ctx->getRequest()->getPath() : "default";
        }
        if (!limiter->allow(key))
        {
            ctx->json(http::HttpStatus::TOO_MANY_REQUESTS,
                      netservice::MakeJsonError(429, "too many requests",
                                                ctx->getTraceId()));
            return 0;
        }
        return next();
    };
}

netservice::HttpService::Middleware MakeCircuitBreakerMiddleware(CircuitBreaker::ptr breaker)
{
    return [breaker](netservice::Context::ptr ctx,
                     netservice::HttpService::Next next) {
        if (!breaker)
        {
            return next();
        }
        if (!breaker->allow())
        {
            ctx->json(http::HttpStatus::SERVICE_UNAVAILABLE,
                      netservice::MakeJsonError(503, "circuit open",
                                                ctx->getTraceId()));
            return 0;
        }
        int32_t rt = next();
        if (ctx && ctx->getResponse() &&
            (int)ctx->getResponse()->getStatus() >= 500)
        {
            breaker->recordFailure();
        }
        else
        {
            breaker->recordSuccess();
        }
        return rt;
    };
}

netservice::HttpService::Middleware MakeConcurrencyMiddleware(ConcurrencyLimiter::ptr limiter)
{
    return [limiter](netservice::Context::ptr ctx,
                     netservice::HttpService::Next next) {
        if (!limiter)
        {
            return next();
        }
        if (!limiter->acquire())
        {
            ctx->json(http::HttpStatus::TOO_MANY_REQUESTS,
                      netservice::MakeJsonError(429, "too many concurrent requests",
                                                ctx->getTraceId()));
            return 0;
        }
        int32_t rt = 0;
        try
        {
            rt = next();
            limiter->release();
        }
        catch (...)
        {
            limiter->release();
            throw;
        }
        return rt;
    };
}

} // namespace governance
} // namespace sylar
