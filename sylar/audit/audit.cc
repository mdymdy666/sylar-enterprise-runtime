#include "audit.h"
#include "../util.h"

#include <fstream>
#include <sstream>

namespace sylar
{
namespace audit
{

namespace
{

static std::string Field(const std::string &name, const std::string &value)
{
    return "\"" + name + "\":\"" + netservice::JsonEscape(value) + "\"";
}

} // namespace

std::string AuditEvent::toJson() const
{
    std::stringstream ss;
    ss << "{"
       << "\"id\":" << id
       << ",\"timestamp_ms\":" << timestamp_ms
       << ",\"trace_id\":\"" << netservice::JsonEscape(trace_id) << "\""
       << ",\"tenant_id\":" << tenant_id
       << ",\"user_id\":" << user_id
       << ",\"actor\":\"" << netservice::JsonEscape(actor) << "\""
       << ",\"channel\":\"" << netservice::JsonEscape(channel) << "\""
       << ",\"action\":\"" << netservice::JsonEscape(action) << "\""
       << ",\"target_type\":\"" << netservice::JsonEscape(target_type) << "\""
       << ",\"target_id\":\"" << netservice::JsonEscape(target_id) << "\""
       << ",\"result\":\"" << netservice::JsonEscape(result) << "\""
       << ",\"duration_ms\":" << duration_ms
       << ",\"detail\":\"" << netservice::JsonEscape(detail) << "\""
       << "}";
    return ss.str();
}

std::string AuditEvent::toLine() const
{
    return toJson() + "\n";
}

MemoryAuditSink::MemoryAuditSink(size_t limit)
    : m_limit(limit ? limit : 1000)
{
}

bool MemoryAuditSink::append(const AuditEvent &event)
{
    Mutex::Lock lock(m_mutex);
    m_events.push_back(event);
    while (m_events.size() > m_limit)
    {
        // 审计最近事件用于 admin 快速查看，不是无限日志库；超出上限丢弃最旧事件防止内存增长。
        m_events.pop_front();
    }
    return true;
}

std::vector<AuditEvent> MemoryAuditSink::recent(const AuditQuery &query)
{
    Mutex::Lock lock(m_mutex);
    std::vector<AuditEvent> out;
    size_t limit = query.limit ? query.limit : 50;
    for (auto it = m_events.rbegin(); it != m_events.rend(); ++it)
    {
        if (!match(*it, query))
        {
            continue;
        }
        out.push_back(*it);
        if (out.size() >= limit)
        {
            break;
        }
    }
    return out;
}

void MemoryAuditSink::clear()
{
    Mutex::Lock lock(m_mutex);
    m_events.clear();
}

size_t MemoryAuditSink::size() const
{
    Mutex::Lock lock(m_mutex);
    return m_events.size();
}

bool MemoryAuditSink::match(const AuditEvent &event,
                            const AuditQuery &query) const
{
    if (query.tenant_id >= 0 && event.tenant_id != query.tenant_id)
    {
        return false;
    }
    if (query.user_id >= 0 && event.user_id != query.user_id)
    {
        return false;
    }
    if (!query.action.empty() && event.action != query.action)
    {
        return false;
    }
    if (!query.result.empty() && event.result != query.result)
    {
        return false;
    }
    return true;
}

FileAuditSink::FileAuditSink(const std::string &path,
                             MemoryAuditSink::ptr cache)
    : m_path(path),
      m_cache(cache ? cache : MemoryAuditSink::ptr(new MemoryAuditSink(1000)))
{
}

bool FileAuditSink::append(const AuditEvent &event)
{
    {
        Mutex::Lock lock(m_mutex);
        std::ofstream ofs(m_path.c_str(), std::ios::app);
        if (!ofs)
        {
            return false;
        }
        ofs << event.toLine();
    }
    return m_cache ? m_cache->append(event) : true;
}

std::vector<AuditEvent> FileAuditSink::recent(const AuditQuery &query)
{
    return m_cache ? m_cache->recent(query) : std::vector<AuditEvent>();
}

void AuditService::addSink(AuditSink::ptr sink)
{
    if (!sink)
    {
        return;
    }
    Mutex::Lock lock(m_mutex);
    m_sinks.push_back(sink);
}

void AuditService::clearSinks()
{
    Mutex::Lock lock(m_mutex);
    m_sinks.clear();
}

bool AuditService::append(AuditEvent event)
{
    std::vector<AuditSink::ptr> sinks;
    {
        Mutex::Lock lock(m_mutex);
        event.id = ++m_sequence;
        if (!event.timestamp_ms)
        {
            event.timestamp_ms = sylar::GetCurrentMS();
        }
        sinks = m_sinks;
    }
    bool ok = true;
    for (auto &sink : sinks)
    {
        // sink 写入可能触发文件 IO 或外部扩展，必须在服务锁外执行，避免阻塞其他审计写入。
        ok = sink->append(event) && ok;
    }
    return ok;
}

std::vector<AuditEvent> AuditService::recent(const AuditQuery &query)
{
    AuditSink::ptr sink;
    {
        Mutex::Lock lock(m_mutex);
        if (m_sinks.empty())
        {
            return std::vector<AuditEvent>();
        }
        sink = m_sinks.front();
    }
    // 只在锁内复制 sink 指针，真正查询在锁外完成，避免 admin/audit 读取拖慢业务写审计。
    return sink ? sink->recent(query) : std::vector<AuditEvent>();
}

AuditEvent AuditService::makeHttpEvent(netservice::Context::ptr ctx,
                                       const std::string &action,
                                       const std::string &result,
                                       uint64_t duration_ms,
                                       const std::string &detail)
{
    AuditEvent event;
    event.timestamp_ms = sylar::GetCurrentMS();
    event.trace_id = ctx ? ctx->getTraceId() : "";
    event.tenant_id = ctx ? std::stoll(ctx->getAttribute("security.tenant_id", "0")) : 0;
    event.user_id = ctx ? std::stoll(ctx->getAttribute("security.user_id", "0")) : 0;
    event.actor = ctx ? ctx->getAttribute("security.subject", "") : "";
    event.channel = "http";
    event.action = action;
    event.target_type = "http";
    event.target_id = ctx && ctx->getRequest() ? ctx->getRequest()->getPath() : "";
    event.result = result;
    event.duration_ms = duration_ms;
    event.detail = detail;
    return event;
}

AuditEvent AuditService::makeDbEvent(const std::string &trace_id,
                                     const std::string &sql,
                                     const std::string &result,
                                     uint64_t duration_ms)
{
    AuditEvent event;
    event.timestamp_ms = sylar::GetCurrentMS();
    event.trace_id = trace_id;
    event.channel = "db";
    event.action = "db.query";
    event.target_type = "sql";
    event.result = result;
    event.duration_ms = duration_ms;
    event.detail = sql;
    return event;
}

AuditEvent AuditService::makeSecurityEvent(netservice::Context::ptr ctx,
                                           const std::string &action,
                                           const std::string &result,
                                           const std::string &detail)
{
    AuditEvent event = makeHttpEvent(ctx, action, result, 0, detail);
    event.channel = "security";
    event.target_type = "principal";
    event.target_id = ctx ? ctx->getAttribute("security.subject", "") : "";
    return event;
}

std::string RecentEventsJson(const std::vector<AuditEvent> &events)
{
    std::stringstream ss;
    ss << "{\"events\":[";
    for (size_t i = 0; i < events.size(); ++i)
    {
        if (i)
        {
            ss << ",";
        }
        ss << events[i].toJson();
    }
    ss << "]}";
    return ss.str();
}

netservice::HttpService::Middleware MakeHttpAuditMiddleware(AuditService::ptr svc)
{
    return [svc](netservice::Context::ptr ctx,
                 netservice::HttpService::Next next) {
        uint64_t begin = sylar::GetCurrentMS();
        int32_t rt = next();
        if (svc)
        {
            std::string result = "OK";
            if (ctx && ctx->getResponse() &&
                (int)ctx->getResponse()->getStatus() >= 400)
            {
                result = "ERROR";
            }
            std::string method = ctx && ctx->getRequest()
                                     ? http::HttpMethodToString(ctx->getRequest()->getMethod())
                                     : "";
            svc->append(svc->makeHttpEvent(
                ctx, "http." + method,
                result, sylar::GetCurrentMS() - begin));
        }
        return rt;
    };
}

} // namespace audit
} // namespace sylar
