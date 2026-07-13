#include "orm.h"

#include <cctype>
#include <sstream>

namespace sylar
{
namespace orm
{

namespace
{

static std::string JoinColumns(const std::vector<Column> &columns,
                               bool include_auto_increment)
{
    std::stringstream ss;
    bool first = true;
    for (auto &i : columns)
    {
        if (i.isAutoIncrement() && !include_auto_increment)
        {
            continue;
        }
        if (!first)
        {
            ss << ", ";
        }
        ss << i.getName();
        first = false;
    }
    return ss.str();
}

static std::string Placeholders(size_t count)
{
    std::stringstream ss;
    for (size_t i = 0; i < count; ++i)
    {
        if (i)
        {
            ss << ", ";
        }
        ss << "?";
    }
    return ss.str();
}

} // namespace

int64_t Value::asInt64(int64_t def) const
{
    if (m_type == INT64)
    {
        return m_int;
    }
    if (m_type == DOUBLE)
    {
        return (int64_t)m_double;
    }
    if (m_type == STRING)
    {
        try
        {
            return std::stoll(m_string);
        }
        catch (...)
        {
        }
    }
    return def;
}

double Value::asDouble(double def) const
{
    if (m_type == DOUBLE)
    {
        return m_double;
    }
    if (m_type == INT64)
    {
        return (double)m_int;
    }
    if (m_type == STRING)
    {
        try
        {
            return std::stod(m_string);
        }
        catch (...)
        {
        }
    }
    return def;
}

std::string Value::toString() const
{
    std::stringstream ss;
    switch (m_type)
    {
    case INT64:
        ss << m_int;
        return ss.str();
    case DOUBLE:
        ss << m_double;
        return ss.str();
    case STRING:
        return m_string;
    case NIL:
    default:
        return "";
    }
}

Column::Column(const std::string &name, const std::string &sql_type,
               bool primary_key, bool auto_increment,
               bool nullable, const std::string &default_value)
    : m_name(name),
      m_sqlType(sql_type),
      m_primaryKey(primary_key),
      m_autoIncrement(auto_increment),
      m_nullable(nullable),
      m_defaultValue(default_value)
{
}

std::string Column::toSql() const
{
    std::stringstream ss;
    ss << m_name << " " << m_sqlType;
    if (m_primaryKey)
    {
        ss << " PRIMARY KEY";
    }
    if (m_autoIncrement)
    {
        ss << " AUTOINCREMENT";
    }
    if (!m_nullable)
    {
        ss << " NOT NULL";
    }
    if (!m_defaultValue.empty())
    {
        ss << " DEFAULT " << m_defaultValue;
    }
    return ss.str();
}

Table::Table(const std::string &name)
    : m_name(name)
{
}

Table &Table::addColumn(const Column &column)
{
    m_columns.push_back(column);
    return *this;
}

const Column *Table::getPrimaryKey() const
{
    for (auto &i : m_columns)
    {
        if (i.isPrimaryKey())
        {
            return &i;
        }
    }
    return nullptr;
}

const Column *Table::getColumn(const std::string &name) const
{
    for (auto &i : m_columns)
    {
        if (i.getName() == name)
        {
            return &i;
        }
    }
    return nullptr;
}

std::string Table::createTableSql(bool if_not_exists) const
{
    std::stringstream ss;
    ss << "CREATE TABLE ";
    if (if_not_exists)
    {
        ss << "IF NOT EXISTS ";
    }
    ss << m_name << " (";
    for (size_t i = 0; i < m_columns.size(); ++i)
    {
        if (i)
        {
            ss << ", ";
        }
        ss << m_columns[i].toSql();
    }
    ss << ")";
    return ss.str();
}

std::string Table::insertSql() const
{
    std::vector<Column> columns;
    for (auto &i : m_columns)
    {
        if (!i.isAutoIncrement())
        {
            columns.push_back(i);
        }
    }
    std::stringstream ss;
    ss << "INSERT INTO " << m_name << " ("
       << JoinColumns(columns, true) << ") VALUES ("
       << Placeholders(columns.size()) << ")";
    return ss.str();
}

std::string Table::updateSql() const
{
    const Column *pk = getPrimaryKey();
    if (!pk)
    {
        return "";
    }
    std::stringstream ss;
    ss << "UPDATE " << m_name << " SET ";
    bool first = true;
    for (auto &i : m_columns)
    {
        if (i.isPrimaryKey() || i.isAutoIncrement())
        {
            continue;
        }
        if (!first)
        {
            ss << ", ";
        }
        ss << i.getName() << "=?";
        first = false;
    }
    ss << " WHERE " << pk->getName() << "=?";
    return ss.str();
}

std::string Table::deleteSql() const
{
    const Column *pk = getPrimaryKey();
    if (!pk)
    {
        return "";
    }
    return "DELETE FROM " + m_name + " WHERE " + pk->getName() + "=?";
}

std::string Table::queryAllSql(const std::string &order_by) const
{
    std::string sql = "SELECT " + JoinColumns(m_columns, true) + " FROM " + m_name;
    if (!order_by.empty())
    {
        sql += " ORDER BY " + order_by;
    }
    return sql;
}

std::string Table::queryByPrimaryKeySql() const
{
    const Column *pk = getPrimaryKey();
    if (!pk)
    {
        return "";
    }
    return queryAllSql() + " WHERE " + pk->getName() + "=?";
}

Entity::Entity(Table::ptr table)
    : m_table(table)
{
}

void Entity::set(const std::string &name, const Value &value)
{
    m_values[name] = value;
}

void Entity::setInt64(const std::string &name, int64_t value)
{
    set(name, Value(value));
}

void Entity::setDouble(const std::string &name, double value)
{
    set(name, Value(value));
}

void Entity::setString(const std::string &name, const std::string &value)
{
    set(name, Value(value));
}

bool Entity::has(const std::string &name) const
{
    return m_values.find(name) != m_values.end();
}

Value Entity::get(const std::string &name, const Value &def) const
{
    auto it = m_values.find(name);
    return it == m_values.end() ? def : it->second;
}

int64_t Entity::getInt64(const std::string &name, int64_t def) const
{
    return get(name).asInt64(def);
}

double Entity::getDouble(const std::string &name, double def) const
{
    return get(name).asDouble(def);
}

std::string Entity::getString(const std::string &name,
                              const std::string &def) const
{
    auto it = m_values.find(name);
    return it == m_values.end() ? def : it->second.toString();
}

Mapper::Mapper(Table::ptr table)
    : m_table(table)
{
}

int Mapper::createTable(db::Connection::ptr conn) const
{
    return conn->execute(m_table->createTableSql());
}

int Mapper::insert(db::Connection::ptr conn, Entity &entity) const
{
    db::Statement::ptr stmt = conn->prepare(m_table->insertSql());
    if (!stmt)
    {
        return -1;
    }
    int idx = 1;
    for (auto &i : m_table->getColumns())
    {
        if (i.isAutoIncrement())
        {
            continue;
        }
        bindValue(stmt, idx++, entity.get(i.getName()));
    }
    int rt = stmt->execute();
    const Column *pk = m_table->getPrimaryKey();
    if (rt == 0 && pk && pk->isAutoIncrement())
    {
        entity.setInt64(pk->getName(), conn->getLastInsertId());
    }
    return rt;
}

int Mapper::update(db::Connection::ptr conn, const Entity &entity) const
{
    std::string sql = m_table->updateSql();
    if (sql.empty())
    {
        return -1;
    }
    db::Statement::ptr stmt = conn->prepare(sql);
    if (!stmt)
    {
        return -1;
    }
    int idx = 1;
    const Column *pk = m_table->getPrimaryKey();
    for (auto &i : m_table->getColumns())
    {
        if (i.isPrimaryKey() || i.isAutoIncrement())
        {
            continue;
        }
        bindValue(stmt, idx++, entity.get(i.getName()));
    }
    bindValue(stmt, idx++, entity.get(pk->getName()));
    return stmt->execute();
}

int Mapper::remove(db::Connection::ptr conn, const Entity &entity) const
{
    std::string sql = m_table->deleteSql();
    if (sql.empty())
    {
        return -1;
    }
    const Column *pk = m_table->getPrimaryKey();
    db::Statement::ptr stmt = conn->prepare(sql);
    if (!stmt)
    {
        return -1;
    }
    bindValue(stmt, 1, entity.get(pk->getName()));
    return stmt->execute();
}

Entity::ptr Mapper::queryByPrimaryKey(db::Connection::ptr conn,
                                      const Value &primary_key) const
{
    std::string sql = m_table->queryByPrimaryKeySql();
    if (sql.empty())
    {
        return nullptr;
    }
    db::Statement::ptr stmt = conn->prepare(sql);
    if (!stmt)
    {
        return nullptr;
    }
    bindValue(stmt, 1, primary_key);
    db::ResultSet::ptr rs = stmt->query();
    if (rs && rs->next())
    {
        return mapRow(rs);
    }
    return nullptr;
}

std::vector<Entity::ptr> Mapper::queryAll(db::Connection::ptr conn,
                                          const std::string &order_by) const
{
    std::vector<Entity::ptr> out;
    db::ResultSet::ptr rs = conn->query(m_table->queryAllSql(order_by));
    if (!rs)
    {
        return out;
    }
    while (rs->next())
    {
        out.push_back(mapRow(rs));
    }
    return out;
}

Entity::ptr Mapper::mapRow(db::ResultSet::ptr rs) const
{
    Entity::ptr entity(new Entity(m_table));
    for (auto &i : m_table->getColumns())
    {
        int idx = rs->getColumnIndex(i.getName());
        if (idx < 0 || rs->isNull(idx))
        {
            entity->set(i.getName(), Value());
            continue;
        }
        std::string type = i.getSqlType();
        for (auto &c : type)
        {
            c = (char)::toupper(c);
        }
        if (type.find("INT") != std::string::npos)
        {
            entity->setInt64(i.getName(), rs->getInt64(idx));
        }
        else if (type.find("REAL") != std::string::npos ||
                 type.find("DOUBLE") != std::string::npos ||
                 type.find("FLOAT") != std::string::npos)
        {
            entity->setDouble(i.getName(), rs->getDouble(idx));
        }
        else
        {
            entity->setString(i.getName(), rs->getString(idx));
        }
    }
    return entity;
}

int Mapper::bindValue(db::Statement::ptr stmt, int idx, const Value &value) const
{
    switch (value.getType())
    {
    case Value::INT64:
        return stmt->bindInt64(idx, value.asInt64());
    case Value::DOUBLE:
        return stmt->bindDouble(idx, value.asDouble());
    case Value::STRING:
        return stmt->bindString(idx, value.asString());
    case Value::NIL:
    default:
        return stmt->bindNull(idx);
    }
}

} // namespace orm
} // namespace sylar
