#ifndef SYLAR_DB_POOL_H
#define SYLAR_DB_POOL_H

#include "sqlite.h"
#include "../audit/audit.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/db/pool.h 提供应用级数据库治理能力。
 *
 * 解决的问题：
 * - 真实业务不能每次请求都打开数据库，也不能让写操作脱离事务。
 * - migration 必须幂等，慢查询需要审计，分页排序需要基础安全约束。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 SQLiteConnection、audit、std::mutex/condition_variable。
 * - 上层由 EnterpriseRepository、应用初始化 migration、DB pool 测试使用。
 *
 * 主要调用链：
 * - Application::initialize -> MigrationRunner::run -> schema/seed 初始化。
 * - Repository 写操作 -> pool.acquire -> TransactionGuard -> SQL -> commit/rollback。
 * - 查询接口 -> PageRequest + BuildOrderBy/BuildLimitOffset -> 安全分页。
 *
 * 实现难点和边界：
 * - 连接池只管理 SQLite 连接，不是通用数据库连接池。
 * - BuildOrderBy 采用允许列表，不能把用户输入直接拼到 SQL。
 * - MigrationRunner 通过版本表记录已执行版本，重复启动应安全跳过。
 */
namespace sylar
{
namespace db
{

// PageRequest 是分页/排序输入模型；sort_by 必须经过允许列表验证后才能拼接到 SQL。
struct PageRequest
{
    int page = 1;
    int page_size = 20;
    std::string sort_by = "id";
    std::string sort_dir = "ASC";
};

// Migration 表示一个幂等数据库版本，statements 会放在事务中按顺序执行。
struct Migration
{
    int version = 0;
    std::string name;
    std::vector<std::string> statements;
};

struct ConnectionPoolOptions
{
    std::string path = ":memory:";
    size_t min_size = 1;
    size_t max_size = 4;
    uint64_t acquire_timeout_ms = 3000;
};

class SQLiteConnectionPool;

/*
 * PooledConnection 是连接池借出连接的 RAII 句柄。
 * 它不可复制、可移动；析构时自动归还连接，避免异常路径泄漏池容量。
 */
class PooledConnection
{
public:
    PooledConnection();
    PooledConnection(SQLiteConnectionPool *pool, SQLiteConnection::ptr conn);
    PooledConnection(PooledConnection &&other) noexcept;
    PooledConnection &operator=(PooledConnection &&other) noexcept;
    ~PooledConnection();

    PooledConnection(const PooledConnection &) = delete;
    PooledConnection &operator=(const PooledConnection &) = delete;

    SQLiteConnection::ptr get() const { return m_conn; }
    SQLiteConnection *operator->() const { return m_conn.get(); }
    explicit operator bool() const { return (bool)m_conn; }
    void release();

private:
    SQLiteConnectionPool *m_pool = nullptr;
    SQLiteConnection::ptr m_conn;
};

/*
 * SQLiteConnectionPool 管理一组 SQLiteConnection。
 * acquire 可能等待空闲连接或创建新连接；release 唤醒等待者。
 * 内部状态由 std::mutex 保护，调用用户 SQL 前不会持有池锁。
 */
class SQLiteConnectionPool
{
public:
    typedef std::shared_ptr<SQLiteConnectionPool> ptr;

    explicit SQLiteConnectionPool(const ConnectionPoolOptions &options);
    ~SQLiteConnectionPool();

    bool init();
    PooledConnection acquire(uint64_t timeout_ms = (uint64_t)-1);
    void release(SQLiteConnection::ptr conn);
    size_t idle() const;
    size_t total() const;
    const ConnectionPoolOptions &options() const { return m_options; }
    void close();

private:
    SQLiteConnection::ptr create();

private:
    mutable std::mutex m_mutex;
    std::condition_variable m_cond;
    ConnectionPoolOptions m_options;
    std::deque<SQLiteConnection::ptr> m_idle;
    size_t m_total = 0;
    bool m_closed = false;
};

/*
 * TransactionGuard 是事务 RAII 边界。
 * 写操作应 begin 后执行业务 SQL，成功 commit；析构时若未完成会 rollback。
 * 这样设计是为了让异常、提前返回、校验失败都不会留下半写入状态。
 */
class TransactionGuard
{
public:
    explicit TransactionGuard(Connection::ptr conn);
    ~TransactionGuard();
    bool begin();
    bool commit();
    bool rollback();
    Transaction::ptr transaction() const { return m_transaction; }
    bool committed() const { return m_committed; }

private:
    Connection::ptr m_conn;
    Transaction::ptr m_transaction;
    bool m_committed = false;
    bool m_done = false;
};

/*
 * MigrationRunner 负责按版本执行 schema 变更。
 * run 会先确保迁移记录表存在，再跳过已执行版本，因此可在应用每次启动时调用。
 */
class MigrationRunner
{
public:
    typedef std::shared_ptr<MigrationRunner> ptr;

    void add(const Migration &migration);
    bool run(Connection::ptr conn, std::string *error = nullptr);
    std::vector<int> appliedVersions(Connection::ptr conn);

private:
    bool ensureTable(Connection::ptr conn, std::string *error);
    bool isApplied(Connection::ptr conn, int version);
    bool recordApplied(Connection::ptr conn, const Migration &migration);

private:
    std::vector<Migration> m_migrations;
};

/*
 * SlowQueryAuditor 包装 query/execute 并在超过阈值时写审计。
 * 它不改变 SQL 结果，只给 DB/security/admin 排障提供 trace_id 和耗时线索。
 */
class SlowQueryAuditor
{
public:
    explicit SlowQueryAuditor(uint64_t threshold_ms = 100,
                              audit::AuditService::ptr audit = nullptr);

    int execute(Connection::ptr conn, const std::string &sql,
                const std::string &trace_id = "");
    ResultSet::ptr query(Connection::ptr conn, const std::string &sql,
                         const std::string &trace_id = "");

private:
    void auditIfSlow(const std::string &trace_id, const std::string &sql,
                     const std::string &result, uint64_t duration_ms);

private:
    uint64_t m_thresholdMs;
    audit::AuditService::ptr m_audit;
};

std::string SqlEscape(const std::string &value);
bool IsSafeSqlIdentifier(const std::string &value);
std::string BuildOrderBy(const PageRequest &page,
                         const std::vector<std::string> &allowed_columns);
std::string BuildLimitOffset(const PageRequest &page);

} // namespace db
} // namespace sylar

#endif
