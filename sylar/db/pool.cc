#include "pool.h"
#include "../util.h"

#include <algorithm>
#include <chrono>
#include <sstream>

namespace sylar
{
namespace db
{

PooledConnection::PooledConnection()
{
}

PooledConnection::PooledConnection(SQLiteConnectionPool *pool,
                                   SQLiteConnection::ptr conn)
    : m_pool(pool),
      m_conn(conn)
{
}

PooledConnection::PooledConnection(PooledConnection &&other) noexcept
    : m_pool(other.m_pool),
      m_conn(other.m_conn)
{
    other.m_pool = nullptr;
    other.m_conn.reset();
}

PooledConnection &PooledConnection::operator=(PooledConnection &&other) noexcept
{
    if (this != &other)
    {
        release();
        m_pool = other.m_pool;
        m_conn = other.m_conn;
        other.m_pool = nullptr;
        other.m_conn.reset();
    }
    return *this;
}

PooledConnection::~PooledConnection()
{
    release();
}

void PooledConnection::release()
{
    if (m_pool && m_conn)
    {
        m_pool->release(m_conn);
    }
    m_pool = nullptr;
    m_conn.reset();
}

SQLiteConnectionPool::SQLiteConnectionPool(const ConnectionPoolOptions &options)
    : m_options(options)
{
    if (m_options.min_size > m_options.max_size)
    {
        m_options.max_size = m_options.min_size;
    }
    if (m_options.max_size == 0)
    {
        m_options.max_size = 1;
    }
}

SQLiteConnectionPool::~SQLiteConnectionPool()
{
    close();
}

bool SQLiteConnectionPool::init()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    while (m_total < m_options.min_size)
    {
        SQLiteConnection::ptr conn = create();
        if (!conn)
        {
            return false;
        }
        m_idle.push_back(conn);
        ++m_total;
    }
    return true;
}

PooledConnection SQLiteConnectionPool::acquire(uint64_t timeout_ms)
{
    std::unique_lock<std::mutex> lock(m_mutex);
    if (timeout_ms == (uint64_t)-1)
    {
        timeout_ms = m_options.acquire_timeout_ms;
    }
    uint64_t start = sylar::GetCurrentMS();
    while (!m_closed)
    {
        if (!m_idle.empty())
        {
            SQLiteConnection::ptr conn = m_idle.front();
            m_idle.pop_front();
            return PooledConnection(this, conn);
        }
        if (m_total < m_options.max_size)
        {
            SQLiteConnection::ptr conn = create();
            if (!conn)
            {
                return PooledConnection();
            }
            ++m_total;
            return PooledConnection(this, conn);
        }
        uint64_t now = sylar::GetCurrentMS();
        if (timeout_ms != 0 && now - start >= timeout_ms)
        {
            return PooledConnection();
        }
        uint64_t wait_ms = timeout_ms == 0 ? 50 : std::min<uint64_t>(50, timeout_ms - (now - start));
        m_cond.wait_for(lock, std::chrono::milliseconds(wait_ms));
    }
    return PooledConnection();
}

void SQLiteConnectionPool::release(SQLiteConnection::ptr conn)
{
    if (!conn)
    {
        return;
    }
    std::unique_lock<std::mutex> lock(m_mutex);
    if (m_closed)
    {
        conn->close();
        if (m_total)
        {
            --m_total;
        }
    }
    else
    {
        m_idle.push_back(conn);
    }
    m_cond.notify_one();
}

size_t SQLiteConnectionPool::idle() const
{
    std::unique_lock<std::mutex> lock(m_mutex);
    return m_idle.size();
}

size_t SQLiteConnectionPool::total() const
{
    std::unique_lock<std::mutex> lock(m_mutex);
    return m_total;
}

void SQLiteConnectionPool::close()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    m_closed = true;
    for (auto &i : m_idle)
    {
        i->close();
    }
    m_idle.clear();
    m_total = 0;
    m_cond.notify_all();
}

SQLiteConnection::ptr SQLiteConnectionPool::create()
{
    return SQLiteConnection::Create(m_options.path);
}

TransactionGuard::TransactionGuard(Connection::ptr conn)
    : m_conn(conn)
{
}

TransactionGuard::~TransactionGuard()
{
    if (!m_done && m_transaction)
    {
        m_transaction->rollback();
    }
}

bool TransactionGuard::begin()
{
    if (!m_conn)
    {
        return false;
    }
    m_transaction = m_conn->openTransaction(false);
    return (bool)m_transaction;
}

bool TransactionGuard::commit()
{
    if (!m_transaction || m_done)
    {
        return false;
    }
    m_committed = m_transaction->commit();
    m_done = true;
    return m_committed;
}

bool TransactionGuard::rollback()
{
    if (!m_transaction || m_done)
    {
        return false;
    }
    bool ok = m_transaction->rollback();
    m_done = true;
    return ok;
}

void MigrationRunner::add(const Migration &migration)
{
    m_migrations.push_back(migration);
    std::sort(m_migrations.begin(), m_migrations.end(),
              [](const Migration &a, const Migration &b) {
                  return a.version < b.version;
              });
}

bool MigrationRunner::run(Connection::ptr conn, std::string *error)
{
    if (!ensureTable(conn, error))
    {
        return false;
    }
    for (auto &migration : m_migrations)
    {
        if (isApplied(conn, migration.version))
        {
            // migration 需要幂等：应用每次启动都会调用 run，已记录的版本必须安全跳过。
            continue;
        }
        TransactionGuard guard(conn);
        if (!guard.begin())
        {
            if (error)
            {
                *error = "begin migration transaction failed";
            }
            return false;
        }
        for (auto &sql : migration.statements)
        {
            if (guard.transaction()->execute(sql) != 0)
            {
                // 任意一条 DDL/DML 失败都回滚整个版本，避免 schema 处于半升级状态。
                guard.rollback();
                if (error)
                {
                    *error = "migration " + std::to_string(migration.version) +
                             " failed at SQL: " + sql;
                }
                return false;
            }
        }
        if (!recordApplied(conn, migration))
        {
            // 版本记录必须和 schema 变更在同一事务内提交，否则下次启动无法判断真实状态。
            guard.rollback();
            if (error)
            {
                *error = "record migration failed";
            }
            return false;
        }
        if (!guard.commit())
        {
            if (error)
            {
                *error = "commit migration failed";
            }
            return false;
        }
    }
    return true;
}

std::vector<int> MigrationRunner::appliedVersions(Connection::ptr conn)
{
    std::vector<int> out;
    if (!ensureTable(conn, nullptr))
    {
        return out;
    }
    auto rs = conn->query("SELECT version FROM schema_migrations ORDER BY version ASC");
    while (rs && rs->next())
    {
        out.push_back((int)rs->getInt64("version"));
    }
    return out;
}

bool MigrationRunner::ensureTable(Connection::ptr conn, std::string *error)
{
    if (!conn)
    {
        if (error)
        {
            *error = "connection is null";
        }
        return false;
    }
    int rt = conn->execute(
        "CREATE TABLE IF NOT EXISTS schema_migrations("
        "version INTEGER PRIMARY KEY,"
        "name TEXT NOT NULL,"
        "applied_at INTEGER NOT NULL)");
    if (rt != 0 && error)
    {
        *error = conn->getErrStr();
    }
    return rt == 0;
}

bool MigrationRunner::isApplied(Connection::ptr conn, int version)
{
    auto stmt = conn->prepare("SELECT count(*) AS c FROM schema_migrations WHERE version=?");
    if (!stmt)
    {
        return false;
    }
    stmt->bindInt64(1, version);
    auto rs = stmt->query();
    return rs && rs->next() && rs->getInt64("c") > 0;
}

bool MigrationRunner::recordApplied(Connection::ptr conn,
                                    const Migration &migration)
{
    auto stmt = conn->prepare(
        "INSERT INTO schema_migrations(version, name, applied_at) VALUES(?, ?, ?)");
    if (!stmt)
    {
        return false;
    }
    stmt->bindInt64(1, migration.version);
    stmt->bindString(2, migration.name);
    stmt->bindInt64(3, (int64_t)sylar::GetCurrentMS());
    return stmt->execute() == 0;
}

SlowQueryAuditor::SlowQueryAuditor(uint64_t threshold_ms,
                                   audit::AuditService::ptr audit)
    : m_thresholdMs(threshold_ms),
      m_audit(audit ? audit : audit::AuditService::ptr(audit::AuditMgr::GetInstance(), [](audit::AuditService *) {}))
{
}

int SlowQueryAuditor::execute(Connection::ptr conn, const std::string &sql,
                              const std::string &trace_id)
{
    uint64_t begin = sylar::GetCurrentMS();
    int rt = conn ? conn->execute(sql) : -1;
    auditIfSlow(trace_id, sql, rt == 0 ? "OK" : "ERROR",
                sylar::GetCurrentMS() - begin);
    return rt;
}

ResultSet::ptr SlowQueryAuditor::query(Connection::ptr conn,
                                       const std::string &sql,
                                       const std::string &trace_id)
{
    uint64_t begin = sylar::GetCurrentMS();
    ResultSet::ptr rs = conn ? conn->query(sql) : nullptr;
    auditIfSlow(trace_id, sql, rs ? "OK" : "ERROR",
                sylar::GetCurrentMS() - begin);
    return rs;
}

void SlowQueryAuditor::auditIfSlow(const std::string &trace_id,
                                   const std::string &sql,
                                   const std::string &result,
                                   uint64_t duration_ms)
{
    if (m_audit && duration_ms >= m_thresholdMs)
    {
        m_audit->append(m_audit->makeDbEvent(trace_id, sql, result,
                                             duration_ms));
    }
}

std::string SqlEscape(const std::string &value)
{
    std::string out;
    out.reserve(value.size() + 2);
    for (char c : value)
    {
        if (c == '\'')
        {
            out += "''";
        }
        else
        {
            out.push_back(c);
        }
    }
    return out;
}

bool IsSafeSqlIdentifier(const std::string &value)
{
    if (value.empty())
    {
        return false;
    }
    for (char c : value)
    {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_'))
        {
            return false;
        }
    }
    return !(value[0] >= '0' && value[0] <= '9');
}

std::string BuildOrderBy(const PageRequest &page,
                         const std::vector<std::string> &allowed_columns)
{
    std::string sort_by = page.sort_by.empty() ? "id" : page.sort_by;
    if (!IsSafeSqlIdentifier(sort_by))
    {
        sort_by = "id";
    }
    if (!allowed_columns.empty() &&
        std::find(allowed_columns.begin(), allowed_columns.end(), sort_by) ==
            allowed_columns.end())
    {
        sort_by = allowed_columns.front();
    }
    std::string dir = sylar::ToUpper(page.sort_dir);
    if (dir != "ASC" && dir != "DESC")
    {
        dir = "ASC";
    }
    return " ORDER BY " + sort_by + " " + dir + " ";
}

std::string BuildLimitOffset(const PageRequest &page)
{
    int page_no = page.page <= 0 ? 1 : page.page;
    int page_size = page.page_size <= 0 ? 20 : page.page_size;
    if (page_size > 200)
    {
        page_size = 200;
    }
    int offset = (page_no - 1) * page_size;
    std::stringstream ss;
    ss << " LIMIT " << page_size << " OFFSET " << offset << " ";
    return ss.str();
}

} // namespace db
} // namespace sylar
