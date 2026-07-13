#include "sqlite.h"
#include "../config.h"
#include "../log.h"

#include <dlfcn.h>
#include <string.h>

#include <algorithm>
#include <sstream>
#include <vector>

namespace sylar
{
namespace db
{

namespace
{

static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("db");

static const int SQLITE_OK_CODE = 0;
static const int SQLITE_ROW_CODE = 100;
static const int SQLITE_DONE_CODE = 101;
static const int SQLITE_NULL_CODE = 5;

typedef void (*sqlite3_destructor_type)(void *);
static sqlite3_destructor_type SQLITE_TRANSIENT_VALUE =
    (sqlite3_destructor_type)-1;

struct SQLiteApi
{
    void *handle = nullptr;

    int (*open_v2)(const char *, sqlite3 **, int, const char *) = nullptr;
    int (*close)(sqlite3 *) = nullptr;
    int (*exec)(sqlite3 *, const char *, int (*)(void *, int, char **, char **),
                void *, char **) = nullptr;
    void (*free)(void *) = nullptr;
    int (*prepare_v2)(sqlite3 *, const char *, int, sqlite3_stmt **,
                      const char **) = nullptr;
    int (*step)(sqlite3_stmt *) = nullptr;
    int (*finalize)(sqlite3_stmt *) = nullptr;
    int (*reset)(sqlite3_stmt *) = nullptr;
    int (*clear_bindings)(sqlite3_stmt *) = nullptr;
    int (*bind_int64)(sqlite3_stmt *, int, int64_t) = nullptr;
    int (*bind_double)(sqlite3_stmt *, int, double) = nullptr;
    int (*bind_text)(sqlite3_stmt *, int, const char *, int,
                     sqlite3_destructor_type) = nullptr;
    int (*bind_blob)(sqlite3_stmt *, int, const void *, int,
                     sqlite3_destructor_type) = nullptr;
    int (*bind_null)(sqlite3_stmt *, int) = nullptr;
    int (*column_count)(sqlite3_stmt *) = nullptr;
    const char *(*column_name)(sqlite3_stmt *, int) = nullptr;
    int (*column_type)(sqlite3_stmt *, int) = nullptr;
    int64_t (*column_int64)(sqlite3_stmt *, int) = nullptr;
    double (*column_double)(sqlite3_stmt *, int) = nullptr;
    const unsigned char *(*column_text)(sqlite3_stmt *, int) = nullptr;
    const void *(*column_blob)(sqlite3_stmt *, int) = nullptr;
    int (*column_bytes)(sqlite3_stmt *, int) = nullptr;
    int (*errcode)(sqlite3 *) = nullptr;
    const char *(*errmsg)(sqlite3 *) = nullptr;
    int64_t (*last_insert_rowid)(sqlite3 *) = nullptr;
    int (*changes)(sqlite3 *) = nullptr;

    bool load()
    {
        if (handle)
        {
            return true;
        }
        // 动态加载 SQLite，而不是在构建期强链接 libsqlite3：
        // 1. 让 sylar 在缺少 sqlite3 开发包的环境中仍能编译核心库；
        // 2. 运行时只要系统或本地依赖目录能提供 libsqlite3.so* 即可工作；
        // 3. 失败会转化为清晰日志和返回码，便于区分环境问题和 ORM 代码问题。
        handle = dlopen("libsqlite3.so.0", RTLD_LAZY | RTLD_LOCAL);
        if (!handle)
        {
            handle = dlopen("libsqlite3.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (!handle)
        {
            SYLAR_LOG_ERROR(g_logger) << "dlopen sqlite3 fail: " << dlerror();
            return false;
        }

#define XX(name)                                                       \
    name = (decltype(name))dlsym(handle, "sqlite3_" #name);           \
    if (!name)                                                        \
    {                                                                 \
        SYLAR_LOG_ERROR(g_logger) << "dlsym sqlite3_" #name " fail"; \
        return false;                                                 \
    }
        XX(open_v2);           // 按路径和 flags 打开或创建 sqlite3 连接句柄。
        XX(close);             // 关闭 sqlite3 连接句柄，释放连接级资源。
        XX(exec);              // 直接执行 SQL 字符串，用于 DDL、简单语句和事务控制语句。
        XX(free);              // 释放 sqlite3_exec 返回的错误信息内存。
        XX(prepare_v2);        // 把 SQL 编译为 sqlite3_stmt 预编译语句。
        XX(step);              // 推进预编译语句执行，返回 ROW、DONE 或错误码。
        XX(finalize);          // 销毁 sqlite3_stmt，释放预编译语句资源。
        XX(reset);             // 重置 sqlite3_stmt 的执行状态，便于复用同一条 SQL。
        XX(clear_bindings);    // 清空 sqlite3_stmt 上一次绑定的参数值。
        XX(bind_int64);        // 绑定 64 位整数参数到预编译语句占位符。
        XX(bind_double);       // 绑定 double 参数到预编译语句占位符。
        XX(bind_text);         // 绑定文本参数；当前封装使用 SQLITE_TRANSIENT 复制内容。
        XX(bind_blob);         // 绑定二进制参数；当前封装使用 SQLITE_TRANSIENT 复制内容。
        XX(bind_null);         // 绑定 NULL 参数到预编译语句占位符。
        XX(column_count);      // 获取查询结果列数，用于构造 ResultSet 列元信息。
        XX(column_name);       // 获取指定列名，用于支持按列名读取结果。
        XX(column_type);       // 获取当前行指定列类型，用于判断 NULL 等类型信息。
        XX(column_int64);      // 以 64 位整数形式读取当前行指定列。
        XX(column_double);     // 以 double 形式读取当前行指定列。
        XX(column_text);       // 以文本指针形式读取当前行指定列。
        XX(column_blob);       // 以二进制指针形式读取当前行指定列；当前封装预留加载。
        XX(column_bytes);      // 获取 text/blob 列的字节数，避免按 C 字符串截断。
        XX(errcode);           // 获取连接最近一次 SQLite 错误码。
        XX(errmsg);            // 获取连接最近一次 SQLite 错误描述。
        XX(last_insert_rowid); // 获取连接最近一次自增插入生成的 rowid。
        XX(changes);           // 获取连接最近一次写操作影响的行数。
#undef XX
        return true;
    }
};

SQLiteApi &GetApi()
{
    static SQLiteApi s_api;
    static sylar::Mutex s_mutex;
    sylar::Mutex::Lock lock(s_mutex);
    // SQLite API 函数表是进程级单例。这里加锁是为了避免多个线程首次访问时重复 dlopen/dlsym。
    s_api.load();
    return s_api;
}

bool EnsureApi()
{
    return GetApi().handle != nullptr;
}

static sylar::ConfigVar<std::map<std::string, std::string>>::ptr g_sqlite_paths =
    sylar::Config::Lookup("db.sqlite.paths",
                          std::map<std::string, std::string>(),
                          "sqlite connection name to file path");

class SQLiteStatementImpl : public Statement,
                            public std::enable_shared_from_this<SQLiteStatementImpl>
{
public:
    typedef std::shared_ptr<SQLiteStatementImpl> ptr;

    SQLiteStatementImpl(SQLiteConnection::ptr conn, sqlite3_stmt *stmt,
                        const std::string &sql)
        : m_conn(conn),
          m_stmt(stmt),
          m_sql(sql)
    {
    }

    ~SQLiteStatementImpl() override
    {
        if (m_stmt)
        {
            GetApi().finalize(m_stmt);
            m_stmt = nullptr;
        }
    }

    int bindInt64(int idx, int64_t value) override
    {
        return GetApi().bind_int64(m_stmt, idx, value);
    }

    int bindDouble(int idx, double value) override
    {
        return GetApi().bind_double(m_stmt, idx, value);
    }

    int bindString(int idx, const std::string &value) override
    {
        return GetApi().bind_text(m_stmt, idx, value.c_str(),
                                  (int)value.size(), SQLITE_TRANSIENT_VALUE);
    }

    int bindBlob(int idx, const void *data, int size) override
    {
        return GetApi().bind_blob(m_stmt, idx, data, size,
                                  SQLITE_TRANSIENT_VALUE);
    }

    int bindNull(int idx) override
    {
        return GetApi().bind_null(m_stmt, idx);
    }

    int reset() override
    {
        int rt = GetApi().reset(m_stmt);
        int rt2 = GetApi().clear_bindings(m_stmt);
        return rt == SQLITE_OK_CODE ? rt2 : rt;
    }

    int execute() override
    {
        int rt = GetApi().step(m_stmt);
        if (rt == SQLITE_DONE_CODE || rt == SQLITE_ROW_CODE)
        {
            return SQLITE_OK_CODE;
        }
        return rt;
    }

    ResultSet::ptr query() override;

    int getErrno() const override
    {
        return m_conn ? m_conn->getErrno() : -1;
    }

    std::string getErrStr() const override
    {
        return m_conn ? m_conn->getErrStr() : "sqlite statement has no connection";
    }

    sqlite3_stmt *getRaw() const { return m_stmt; }
    SQLiteConnection::ptr getConnection() const { return m_conn; }

private:
    SQLiteConnection::ptr m_conn;
    sqlite3_stmt *m_stmt = nullptr;
    std::string m_sql;
};

class SQLiteResultSet : public ResultSet
{
public:
    SQLiteResultSet(SQLiteStatementImpl::ptr stmt)
        : m_stmt(stmt)
    {
        int cols = getColumnCount();
        for (int i = 0; i < cols; ++i)
        {
            m_columns.push_back(getColumnName(i));
        }
    }

    int getErrno() const override
    {
        return m_stmt ? m_stmt->getErrno() : -1;
    }

    std::string getErrStr() const override
    {
        return m_stmt ? m_stmt->getErrStr() : "sqlite result has no statement";
    }

    int getColumnCount() const override
    {
        if (!m_stmt || !m_stmt->getRaw())
        {
            return 0;
        }
        return GetApi().column_count(m_stmt->getRaw());
    }

    std::string getColumnName(int idx) const override
    {
        if (!m_stmt || !m_stmt->getRaw() || idx < 0 || idx >= getColumnCount())
        {
            return "";
        }
        const char *name = GetApi().column_name(m_stmt->getRaw(), idx);
        return name ? name : "";
    }

    int getColumnIndex(const std::string &name) const override
    {
        for (size_t i = 0; i < m_columns.size(); ++i)
        {
            if (strcasecmp(m_columns[i].c_str(), name.c_str()) == 0)
            {
                return (int)i;
            }
        }
        return -1;
    }

    bool next() override
    {
        if (!m_stmt || !m_stmt->getRaw())
        {
            return false;
        }
        int rt = GetApi().step(m_stmt->getRaw());
        if (rt == SQLITE_ROW_CODE)
        {
            m_hasRow = true;
            ++m_rowCount;
            return true;
        }
        m_hasRow = false;
        return false;
    }

    bool isNull(int idx) const override
    {
        if (!validIndex(idx))
        {
            return true;
        }
        return GetApi().column_type(m_stmt->getRaw(), idx) == SQLITE_NULL_CODE;
    }

    int64_t getInt64(int idx) const override
    {
        if (!validIndex(idx))
        {
            return 0;
        }
        return GetApi().column_int64(m_stmt->getRaw(), idx);
    }

    double getDouble(int idx) const override
    {
        if (!validIndex(idx))
        {
            return 0;
        }
        return GetApi().column_double(m_stmt->getRaw(), idx);
    }

    std::string getString(int idx) const override
    {
        if (!validIndex(idx) || isNull(idx))
        {
            return "";
        }
        const unsigned char *text = GetApi().column_text(m_stmt->getRaw(), idx);
        int bytes = GetApi().column_bytes(m_stmt->getRaw(), idx);
        if (!text || bytes <= 0)
        {
            return "";
        }
        return std::string((const char *)text, bytes);
    }

private:
    bool validIndex(int idx) const
    {
        return m_hasRow && m_stmt && m_stmt->getRaw() &&
               idx >= 0 && idx < getColumnCount();
    }

private:
    SQLiteStatementImpl::ptr m_stmt;
    std::vector<std::string> m_columns;
    // TODO: 将 m_hasRow 升级为显式游标状态，区分未调用 next、当前行、遍历结束和 step 错误。
    bool m_hasRow = false;
    int64_t m_rowCount = 0;
};

ResultSet::ptr SQLiteStatementImpl::query()
{
    return std::make_shared<SQLiteResultSet>(shared_from_this());
}

class SQLiteTransaction : public Transaction
{
public:
    SQLiteTransaction(SQLiteConnection::ptr conn, bool auto_commit)
        : m_conn(conn),
          m_autoCommit(auto_commit)
    {
    }

    ~SQLiteTransaction() override
    {
        if (m_begun && !m_finished)
        {
            if (m_autoCommit)
            {
                commit();
            }
            else
            {
                rollback();
            }
        }
    }

    bool begin() override
    {
        if (m_begun)
        {
            return true;
        }
        int rt = m_conn->execute("BEGIN");
        m_begun = rt == SQLITE_OK_CODE;
        return m_begun;
    }

    bool commit() override
    {
        if (!m_begun || m_finished)
        {
            return false;
        }
        int rt = m_conn->execute("COMMIT");
        m_finished = rt == SQLITE_OK_CODE;
        return m_finished;
    }

    bool rollback() override
    {
        if (!m_begun || m_finished)
        {
            return false;
        }
        int rt = m_conn->execute("ROLLBACK");
        m_finished = true;
        return rt == SQLITE_OK_CODE;
    }

    int execute(const std::string &sql) override
    {
        return m_conn->execute(sql);
    }

private:
    SQLiteConnection::ptr m_conn;
    bool m_autoCommit = false;
    bool m_begun = false;
    bool m_finished = false;
};

} // namespace

SQLiteConnection::SQLiteConnection(const std::string &path, int flags)
    : m_path(path),
      m_flags(flags)
{
}

SQLiteConnection::~SQLiteConnection()
{
    close();
}

SQLiteConnection::ptr SQLiteConnection::Create(const std::string &path, int flags)
{
    SQLiteConnection::ptr conn(new SQLiteConnection(path, flags));
    if (!conn->connect())
    {
        return nullptr;
    }
    return conn;
}

bool SQLiteConnection::connect()
{
    if (m_db)
    {
        return true;
    }
    if (!EnsureApi())
    {
        return false;
    }
    sqlite3 *db = nullptr;
    int rt = GetApi().open_v2(m_path.c_str(), &db, m_flags, nullptr);
    if (rt != SQLITE_OK_CODE)
    {
        if (db)
        {
            const char *err = GetApi().errmsg(db);
            SYLAR_LOG_ERROR(g_logger) << "sqlite open " << m_path
                                      << " fail errno=" << rt
                                      << " errstr=" << (err ? err : "");
            GetApi().close(db);
        }
        return false;
    }
    m_db = db;
    return true;
}

void SQLiteConnection::close()
{
    if (m_db)
    {
        int rt = GetApi().close(m_db);
        if (rt == SQLITE_OK_CODE)
        {
            m_db = nullptr;
        }
    }
}

int SQLiteConnection::execute(const std::string &sql)
{
    if (!connect())
    {
        return -1;
    }
    char *err = nullptr;
    int rt = GetApi().exec(m_db, sql.c_str(), nullptr, nullptr, &err);
    if (rt != SQLITE_OK_CODE)
    {
        std::string errstr = err ? err : getErrStr();
        SYLAR_LOG_ERROR(g_logger) << "sqlite execute fail sql=" << sql
                                  << " errno=" << rt
                                  << " errstr=" << errstr;
    }
    if (err)
    {
        GetApi().free(err);
    }
    return rt;
}

ResultSet::ptr SQLiteConnection::query(const std::string &sql)
{
    Statement::ptr stmt = prepare(sql);
    if (!stmt)
    {
        return nullptr;
    }
    return stmt->query();
}

Statement::ptr SQLiteConnection::prepare(const std::string &sql)
{
    if (!connect())
    {
        return nullptr;
    }
    sqlite3_stmt *stmt = nullptr;
    int rt = GetApi().prepare_v2(m_db, sql.c_str(), (int)sql.size(),
                                 &stmt, nullptr);
    if (rt != SQLITE_OK_CODE)
    {
        SYLAR_LOG_ERROR(g_logger) << "sqlite prepare fail sql=" << sql
                                  << " errno=" << rt
                                  << " errstr=" << getErrStr();
        return nullptr;
    }
    return std::make_shared<SQLiteStatementImpl>(shared_from_this(), stmt, sql);
}

int64_t SQLiteConnection::getLastInsertId() const
{
    return m_db ? GetApi().last_insert_rowid(m_db) : 0;
}

int SQLiteConnection::getChanges() const
{
    return m_db ? GetApi().changes(m_db) : 0;
}

int SQLiteConnection::getErrno() const
{
    return m_db ? GetApi().errcode(m_db) : -1;
}

std::string SQLiteConnection::getErrStr() const
{
    if (!m_db)
    {
        return "sqlite connection is not open";
    }
    const char *err = GetApi().errmsg(m_db);
    return err ? err : "";
}

Transaction::ptr SQLiteConnection::openTransaction(bool auto_commit)
{
    SQLiteConnection::ptr self = shared_from_this();
    Transaction::ptr trans(new SQLiteTransaction(self, auto_commit));
    if (!trans->begin())
    {
        return nullptr;
    }
    return trans;
}

SQLiteManager::SQLiteManager()
{
    onConfigUpdate(g_sqlite_paths->getValue());
    g_sqlite_paths->addListener(
        [this](const std::map<std::string, std::string> &old_value,
               const std::map<std::string, std::string> &new_value)
        {
            (void)old_value;
            onConfigUpdate(new_value);
        });
}

void SQLiteManager::registerConnection(const std::string &name,
                                       const std::string &path)
{
    MutexType::Lock lock(m_mutex);
    m_paths[name] = path;
    auto it = m_conns.find(name);
    if (it != m_conns.end() && it->second->getPath() != path)
    {
        it->second->close();
        m_conns.erase(it);
    }
}

SQLiteConnection::ptr SQLiteManager::get(const std::string &name)
{
    MutexType::Lock lock(m_mutex);
    auto it = m_conns.find(name);
    if (it != m_conns.end() && it->second && it->second->isConnected())
    {
        return it->second;
    }
    auto pit = m_paths.find(name);
    if (pit == m_paths.end())
    {
        return nullptr;
    }
    SQLiteConnection::ptr conn = SQLiteConnection::Create(pit->second);
    if (conn)
    {
        m_conns[name] = conn;
    }
    return conn;
}

SQLiteConnection::ptr SQLiteManager::open(const std::string &path, int flags)
{
    return SQLiteConnection::Create(path, flags);
}

void SQLiteManager::close(const std::string &name)
{
    MutexType::Lock lock(m_mutex);
    auto it = m_conns.find(name);
    if (it != m_conns.end())
    {
        it->second->close();
        m_conns.erase(it);
    }
}

void SQLiteManager::onConfigUpdate(const std::map<std::string, std::string> &paths)
{
    MutexType::Lock lock(m_mutex);
    for (auto &i : paths)
    {
        auto old = m_paths.find(i.first);
        if (old != m_paths.end() && old->second != i.second)
        {
            auto conn = m_conns.find(i.first);
            if (conn != m_conns.end())
            {
                conn->second->close();
                m_conns.erase(conn);
            }
        }
        m_paths[i.first] = i.second;
    }
    for (auto it = m_paths.begin(); it != m_paths.end();)
    {
        if (paths.find(it->first) == paths.end())
        {
            auto conn = m_conns.find(it->first);
            if (conn != m_conns.end())
            {
                conn->second->close();
                m_conns.erase(conn);
            }
            it = m_paths.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

} // namespace db
} // namespace sylar
