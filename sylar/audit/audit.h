#ifndef SYLAR_AUDIT_AUDIT_H
#define SYLAR_AUDIT_AUDIT_H

#include "../netservice/netservice.h"
#include "../singleton.h"
#include "../thread.h"

#include <deque>
#include <memory>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/audit 是审计事件采集和查询层。
 *
 * 解决的问题：
 * - 企业应用关键操作需要留下 trace_id、tenant、user、action、result、duration 等证据。
 * - admin/audit/recent、慢查询、安全事件和 HTTP 请求都需要统一格式。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 netservice、Mutex、文件系统。
 * - 上层由 audit middleware、DB slow query、security helper、Enterprise AuditLogger 使用。
 *
 * 主要调用链：
 * - middleware/controller/service -> AuditService::append -> MemoryAuditSink/FileAuditSink。
 * - admin route -> AuditService::recent -> RecentEventsJson。
 *
 * 实现难点：
 * - MemoryAuditSink 必须有上限，避免长时间运行后内存无限增长。
 * - AuditService 查询 recent 时应避免长时间持有服务锁，防止阻塞写入路径。
 */
namespace sylar
{
namespace audit
{

// AuditEvent 是一条审计事实，字段刻意偏通用，方便 HTTP、DB、安全和业务事件共用。
struct AuditEvent
{
    int64_t id = 0;
    uint64_t timestamp_ms = 0;
    std::string trace_id;
    int64_t tenant_id = 0;
    int64_t user_id = 0;
    std::string actor;
    std::string channel;
    std::string action;
    std::string target_type;
    std::string target_id;
    std::string result;
    uint64_t duration_ms = 0;
    std::string detail;

    std::string toJson() const;
    std::string toLine() const;
};

struct AuditQuery
{
    int64_t tenant_id = -1;
    int64_t user_id = -1;
    std::string action;
    std::string result;
    size_t limit = 50;
};

// AuditSink 是审计输出端接口，可写内存、文件，未来也可接消息队列或数据库。
class AuditSink
{
public:
    typedef std::shared_ptr<AuditSink> ptr;
    virtual ~AuditSink() {}

    virtual bool append(const AuditEvent &event) = 0;
    virtual std::vector<AuditEvent> recent(const AuditQuery &query) = 0;
};

// MemoryAuditSink 保存最近 N 条事件，适合 admin 最近审计和测试断言。
class MemoryAuditSink : public AuditSink
{
public:
    typedef std::shared_ptr<MemoryAuditSink> ptr;

    explicit MemoryAuditSink(size_t limit = 1000);

    bool append(const AuditEvent &event) override;
    std::vector<AuditEvent> recent(const AuditQuery &query) override;
    void clear();
    size_t size() const;

private:
    bool match(const AuditEvent &event, const AuditQuery &query) const;

private:
    mutable Mutex m_mutex;
    size_t m_limit;
    std::deque<AuditEvent> m_events;
};

// FileAuditSink 追加写文本日志，并可组合 MemoryAuditSink 缓存最近事件。
class FileAuditSink : public AuditSink
{
public:
    typedef std::shared_ptr<FileAuditSink> ptr;

    explicit FileAuditSink(const std::string &path,
                           MemoryAuditSink::ptr cache = nullptr);

    bool append(const AuditEvent &event) override;
    std::vector<AuditEvent> recent(const AuditQuery &query) override;
    const std::string &getPath() const { return m_path; }

private:
    mutable Mutex m_mutex;
    std::string m_path;
    MemoryAuditSink::ptr m_cache;
};

/*
 * AuditService 是审计门面。
 * 它管理多个 sink，append 会复制事件编号后广播给 sink；recent 聚合最近事件供 admin 查询。
 */
class AuditService
{
public:
    typedef std::shared_ptr<AuditService> ptr;

    void addSink(AuditSink::ptr sink);
    void clearSinks();
    bool append(AuditEvent event);
    std::vector<AuditEvent> recent(const AuditQuery &query = AuditQuery());

    AuditEvent makeHttpEvent(netservice::Context::ptr ctx,
                             const std::string &action,
                             const std::string &result,
                             uint64_t duration_ms,
                             const std::string &detail = "");
    AuditEvent makeDbEvent(const std::string &trace_id,
                           const std::string &sql,
                           const std::string &result,
                           uint64_t duration_ms);
    AuditEvent makeSecurityEvent(netservice::Context::ptr ctx,
                                 const std::string &action,
                                 const std::string &result,
                                 const std::string &detail = "");

private:
    mutable Mutex m_mutex;
    std::vector<AuditSink::ptr> m_sinks;
    int64_t m_sequence = 0;
};

typedef sylar::Singleton<AuditService> AuditMgr;

std::string RecentEventsJson(const std::vector<AuditEvent> &events);
netservice::HttpService::Middleware MakeHttpAuditMiddleware(AuditService::ptr svc);

} // namespace audit
} // namespace sylar

#endif
