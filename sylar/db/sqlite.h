#ifndef SYLAR_DB_SQLITE_H
#define SYLAR_DB_SQLITE_H

#include "db.h"
#include "../singleton.h"
#include "../thread.h"

#include <map>
#include <memory>
#include <string>

/*
 * 模块架构说明：sylar/db/sqlite.h 是 DB 抽象层的 SQLite 实现入口。
 *
 * 解决的问题：
 * - 为测试和企业应用提供可直接运行的本地数据库实现。
 * - 通过 db.h 的接口暴露能力，让上层 repository/ORM 不直接依赖 sqlite3 C API。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 db.h、singleton、thread 和 SQLite 动态库。
 * - 上层被 db/pool、orm、EnterpriseRepository、test_db/test_orm/test_db_pool 使用。
 *
 * 主要调用链：
 * - SQLiteMgr::open/registerConnection -> SQLiteConnection::connect。
 * - repository -> SQLiteConnection::prepare -> SQLiteStatement bind/execute/query。
 *
 * 实现难点：
 * - SQLite C API 在实现文件中动态加载，避免编译环境必须安装开发头/链接库。
 * - FULLMUTEX 是默认选项，配合框架连接池降低多线程访问时的踩踏风险。
 *
 * 已知边界：
 * - 当前只实现 SQLite；没有实现 MySQL、PostgreSQL 或 Redis。
 */
struct sqlite3;
struct sqlite3_stmt;

namespace sylar
{
namespace db
{

class SQLiteConnection;
class SQLiteStatement;

/*
 * SQLiteConnection 是具体 SQLite 连接。
 * 它拥有 sqlite3* 原始句柄，析构时关闭；调用者通常通过 SQLiteManager 或连接池获取。
 * 单个连接不建议被多个业务线程同时长时间共享，连接池会把连接借出给一个调用路径使用。
 */
class SQLiteConnection : public Connection,
                         public std::enable_shared_from_this<SQLiteConnection>
{
public:
    typedef std::shared_ptr<SQLiteConnection> ptr;

    enum OpenFlag
    {
        READONLY = 0x00000001,
        READWRITE = 0x00000002,
        CREATE = 0x00000004,
        FULLMUTEX = 0x00010000
    };

    static SQLiteConnection::ptr Create(const std::string &path,
                                        int flags = READWRITE | CREATE | FULLMUTEX);

    SQLiteConnection(const std::string &path,
                     int flags = READWRITE | CREATE | FULLMUTEX);
    ~SQLiteConnection() override;

    bool connect() override;
    void close() override;
    bool isConnected() const override { return m_db != nullptr; }
    int execute(const std::string &sql) override;
    ResultSet::ptr query(const std::string &sql) override;
    Statement::ptr prepare(const std::string &sql) override;
    int64_t getLastInsertId() const override;
    int getChanges() const override;
    int getErrno() const override;
    std::string getErrStr() const override;
    Transaction::ptr openTransaction(bool auto_commit = false) override;

    const std::string &getPath() const { return m_path; }
    sqlite3 *getRaw() const { return m_db; }

private:
    std::string m_path;
    int m_flags;
    sqlite3 *m_db = nullptr;
};

/*
 * SQLiteManager 是进程内连接注册表。
 * 它适合测试和简单应用按名字获取连接；企业应用更常用 SQLiteConnectionPool。
 * 内部用 Mutex 保护路径表和连接表，但返回的连接对象后续由调用者自己管理使用边界。
 */
class SQLiteManager
{
public:
    typedef Mutex MutexType;

    SQLiteManager();

    void registerConnection(const std::string &name, const std::string &path);
    SQLiteConnection::ptr get(const std::string &name);
    SQLiteConnection::ptr open(const std::string &path,
                               int flags = SQLiteConnection::READWRITE |
                                           SQLiteConnection::CREATE |
                                           SQLiteConnection::FULLMUTEX);
    void close(const std::string &name);

private:
    void onConfigUpdate(const std::map<std::string, std::string> &paths);

private:
    MutexType m_mutex;
    std::map<std::string, std::string> m_paths;
    std::map<std::string, SQLiteConnection::ptr> m_conns;
};

typedef sylar::Singleton<SQLiteManager> SQLiteMgr;

} // namespace db
} // namespace sylar

#endif
