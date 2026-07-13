#ifndef SYLAR_ORM_ORM_H
#define SYLAR_ORM_ORM_H

#include "../db/db.h"

#include <map>
#include <memory>
#include <stdint.h>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/orm 是轻量 ORM/SQL 生成层。
 *
 * 解决的问题：
 * - 测试和企业应用需要把表、列、实体和 CRUD SQL 组织起来，避免重复手写基础 SQL。
 * - 这里不是完整 ORM 框架，而是对 sylar DB 接口的一层薄封装。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 sylar/db/db.h 的 Connection/Statement/ResultSet。
 * - 上层用于 test_orm 和企业应用模型/仓储设计参考。
 *
 * 主要调用链：
 * - Table/Column 描述 schema -> Mapper::createTable 生成建表 SQL。
 * - Entity 保存字段值 -> Mapper::insert/update/remove -> Statement bind。
 * - ResultSet -> Mapper::mapRow -> Entity。
 *
 * 已知边界：
 * - 不支持关联关系、懒加载、复杂条件构造器或数据库方言适配。
 * - 表名和列名来自代码定义，不应直接使用用户输入。
 */
namespace sylar
{
namespace orm
{

// Value 是 ORM 层的通用字段值容器，只覆盖当前测试和应用需要的基础类型。
class Value
{
public:
    enum Type
    {
        NIL = 0,
        INT64,
        DOUBLE,
        STRING
    };

    Value() {}
    explicit Value(int64_t v)
        : m_type(INT64),
          m_int(v)
    {
    }
    explicit Value(double v)
        : m_type(DOUBLE),
          m_double(v)
    {
    }
    explicit Value(const std::string &v)
        : m_type(STRING),
          m_string(v)
    {
    }
    explicit Value(const char *v)
        : m_type(STRING),
          m_string(v ? v : "")
    {
    }

    Type getType() const { return m_type; }
    int64_t asInt64(int64_t def = 0) const;
    double asDouble(double def = 0) const;
    const std::string &asString() const { return m_string; }
    std::string toString() const;

private:
    Type m_type = NIL;
    int64_t m_int = 0;
    double m_double = 0;
    std::string m_string;
};

// Column 描述数据库列，并负责生成列级 SQL 片段。
class Column
{
public:
    Column() {}
    Column(const std::string &name, const std::string &sql_type,
           bool primary_key = false, bool auto_increment = false,
           bool nullable = true, const std::string &default_value = "");

    const std::string &getName() const { return m_name; }
    const std::string &getSqlType() const { return m_sqlType; }
    bool isPrimaryKey() const { return m_primaryKey; }
    bool isAutoIncrement() const { return m_autoIncrement; }
    bool isNullable() const { return m_nullable; }
    const std::string &getDefaultValue() const { return m_defaultValue; }
    std::string toSql() const;

private:
    std::string m_name;
    std::string m_sqlType;
    bool m_primaryKey = false;
    bool m_autoIncrement = false;
    bool m_nullable = true;
    std::string m_defaultValue;
};

/*
 * Table 描述一张表及其列集合。
 * 它只保存元数据，不持有数据库连接；SQL 生成函数会根据主键和列属性组装 CRUD 语句。
 */
class Table
{
public:
    typedef std::shared_ptr<Table> ptr;

    explicit Table(const std::string &name = "");

    const std::string &getName() const { return m_name; }
    Table &addColumn(const Column &column);
    const std::vector<Column> &getColumns() const { return m_columns; }
    const Column *getPrimaryKey() const;
    const Column *getColumn(const std::string &name) const;

    std::string createTableSql(bool if_not_exists = true) const;
    std::string insertSql() const;
    std::string updateSql() const;
    std::string deleteSql() const;
    std::string queryAllSql(const std::string &order_by = "") const;
    std::string queryByPrimaryKeySql() const;

private:
    std::string m_name;
    std::vector<Column> m_columns;
};

/*
 * Entity 是一行业务数据的内存表达。
 * 它持有 Table 元数据和字段值 map；不是线程安全对象，通常在单次请求/测试中临时使用。
 */
class Entity
{
public:
    typedef std::shared_ptr<Entity> ptr;

    explicit Entity(Table::ptr table = nullptr);

    Table::ptr getTable() const { return m_table; }
    void setTable(Table::ptr table) { m_table = table; }

    void set(const std::string &name, const Value &value);
    void setInt64(const std::string &name, int64_t value);
    void setDouble(const std::string &name, double value);
    void setString(const std::string &name, const std::string &value);
    bool has(const std::string &name) const;
    Value get(const std::string &name, const Value &def = Value()) const;
    int64_t getInt64(const std::string &name, int64_t def = 0) const;
    double getDouble(const std::string &name, double def = 0) const;
    std::string getString(const std::string &name,
                          const std::string &def = "") const;
    const std::map<std::string, Value> &getValues() const { return m_values; }

private:
    Table::ptr m_table;
    std::map<std::string, Value> m_values;
};

/*
 * Mapper 把 Table/Entity 和 db::Connection 连接起来。
 * 它负责 bind 参数、执行 CRUD、把 ResultSet 映射回 Entity，是 ORM 层最核心的执行器。
 */
class Mapper
{
public:
    typedef std::shared_ptr<Mapper> ptr;

    explicit Mapper(Table::ptr table);

    Table::ptr getTable() const { return m_table; }
    int createTable(db::Connection::ptr conn) const;
    int insert(db::Connection::ptr conn, Entity &entity) const;
    int update(db::Connection::ptr conn, const Entity &entity) const;
    int remove(db::Connection::ptr conn, const Entity &entity) const;
    Entity::ptr queryByPrimaryKey(db::Connection::ptr conn,
                                  const Value &primary_key) const;
    std::vector<Entity::ptr> queryAll(db::Connection::ptr conn,
                                      const std::string &order_by = "") const;
    Entity::ptr mapRow(db::ResultSet::ptr rs) const;

private:
    int bindValue(db::Statement::ptr stmt, int idx, const Value &value) const;

private:
    Table::ptr m_table;
};

} // namespace orm
} // namespace sylar

#endif
