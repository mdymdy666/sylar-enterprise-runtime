#ifndef SYLAR_DB_DB_H
#define SYLAR_DB_DB_H

#include <memory>
#include <stdexcept>
#include <stdint.h>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/db/db.h 是新增数据库抽象层的最底层接口。
 *
 * 解决的问题：
 * - 原 sylar 更偏网络、协程和 HTTP 基础能力，企业应用需要稳定的数据访问契约。
 * - 本文件用 Connection / Statement / ResultSet / Transaction 四组接口屏蔽具体数据库实现。
 *
 * 在 sylar 中的位置：
 * - 下层只依赖 C++ 标准库，不直接依赖 SQLite、HTTP 或协程。
 * - 上层由 sylar/db/sqlite、sylar/db/pool、sylar/orm 和企业应用 repository 使用。
 *
 * 主要调用链：
 * - repository/service -> Connection::prepare/query/execute -> 具体数据库实现。
 * - TransactionGuard -> Connection::openTransaction -> Transaction::commit/rollback。
 *
 * 实现边界：
 * - 这里只定义同步接口，不定义异步连接、分布式事务或多数据库 SQL 方言。
 * - 当前可运行实现是 SQLite；接口预留扩展，但不能据此声称 MySQL/Redis 已实现。
 */
namespace sylar
{
namespace db
{

/*
 * DBException 表示数据库层可携带错误码的异常。
 * 当前框架多数路径使用返回码和 getErrStr，异常主要给调用者在需要强制失败时使用。
 * 类本身不持有外部资源，线程安全性与普通异常对象一致。
 */
class DBException : public std::runtime_error
{
public:
    DBException(int code, const std::string &message);

    int getCode() const { return m_code; }

private:
    int m_code;
};

/*
 * ResultSet 是查询结果游标接口。
 * 生命周期由 shared_ptr 管理；具体实现通常持有底层 statement，因此必须在连接仍有效时读取。
 * 典型用法是 while (rs->next()) 逐行读取列值；列名重载会先查列索引。
 */
class ResultSet
{
public:
    typedef std::shared_ptr<ResultSet> ptr;
    virtual ~ResultSet() {}

    virtual int getErrno() const = 0;
    virtual std::string getErrStr() const = 0;
    virtual int getColumnCount() const = 0;
    virtual std::string getColumnName(int idx) const = 0;
    virtual int getColumnIndex(const std::string &name) const = 0;
    virtual bool next() = 0;
    virtual bool isNull(int idx) const = 0;
    virtual int64_t getInt64(int idx) const = 0;
    virtual double getDouble(int idx) const = 0;
    virtual std::string getString(int idx) const = 0;

    bool isNull(const std::string &name) const { return isNull(getColumnIndex(name)); }
    int64_t getInt64(const std::string &name) const { return getInt64(getColumnIndex(name)); }
    double getDouble(const std::string &name) const { return getDouble(getColumnIndex(name)); }
    std::string getString(const std::string &name) const { return getString(getColumnIndex(name)); }
};

/*
 * Statement 表示预编译 SQL。
 * 重要性在于：业务写入路径应优先使用 bind 方法而不是拼接字符串，减少注入风险。
 * Statement 不是跨线程共享对象；一次 bind/execute/query 后可 reset 后复用。
 */
class Statement
{
public:
    typedef std::shared_ptr<Statement> ptr;
    virtual ~Statement() {}

    virtual int bindInt64(int idx, int64_t value) = 0;
    virtual int bindDouble(int idx, double value) = 0;
    virtual int bindString(int idx, const std::string &value) = 0;
    virtual int bindBlob(int idx, const void *data, int size) = 0;
    virtual int bindNull(int idx) = 0;
    virtual int reset() = 0;
    virtual int execute() = 0;
    virtual ResultSet::ptr query() = 0;
    virtual int getErrno() const = 0;
    virtual std::string getErrStr() const = 0;
};

class Transaction;

/*
 * Connection 是数据库连接抽象。
 * 实现类负责打开/关闭真实连接，调用者通过 shared_ptr 持有所有权。
 * execute/query 适合简单 SQL；prepare 适合带参数的写入或复杂查询。
 * openTransaction 返回事务对象，写路径应在 service/repository 层显式提交或回滚。
 */
class Connection
{
public:
    typedef std::shared_ptr<Connection> ptr;
    virtual ~Connection() {}

    virtual bool connect() = 0;
    virtual void close() = 0;
    virtual bool isConnected() const = 0;
    virtual int execute(const std::string &sql) = 0;
    virtual ResultSet::ptr query(const std::string &sql) = 0;
    virtual Statement::ptr prepare(const std::string &sql) = 0;
    virtual int64_t getLastInsertId() const = 0;
    virtual int getChanges() const = 0;
    virtual int getErrno() const = 0;
    virtual std::string getErrStr() const = 0;
    virtual std::shared_ptr<Transaction> openTransaction(bool auto_commit = false) = 0;
};

/*
 * Transaction 是事务边界抽象。
 * begin/commit/rollback 返回 bool，调用者必须检查结果；析构不会自动保证回滚。
 * 企业应用实际使用 TransactionGuard 包一层 RAII，避免异常路径忘记 rollback。
 */
class Transaction
{
public:
    typedef std::shared_ptr<Transaction> ptr;
    virtual ~Transaction() {}

    virtual bool begin() = 0;
    virtual bool commit() = 0;
    virtual bool rollback() = 0;
    virtual int execute(const std::string &sql) = 0;
};

} // namespace db
} // namespace sylar

#endif
