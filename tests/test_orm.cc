#include "../sylar/db/sqlite.h"
#include "../sylar/orm/orm.h"
/*
 * 学习说明：test_orm 用最小表模型验证 Column/Table/Entity/Mapper 的 CRUD 流程。
 * 它是理解轻量 ORM 的最佳入口：先看测试期望，再回看 orm.cc 的 SQL 生成和 bind 逻辑。
 */

#include <assert.h>

sylar::orm::Table::ptr make_order_table()
{
    sylar::orm::Table::ptr table(new sylar::orm::Table("orders"));
    table->addColumn(sylar::orm::Column("id", "INTEGER", true, true, false))
         .addColumn(sylar::orm::Column("user_name", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("sku", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("amount", "INTEGER", false, false, false, "0"))
         .addColumn(sylar::orm::Column("status", "TEXT", false, false, false, "'created'"));
    return table;
}

void test_orm_crud()
{
    auto conn = sylar::db::SQLiteConnection::Create(":memory:");
    assert(conn);

    auto table = make_order_table();
    sylar::orm::Mapper mapper(table);
    assert(mapper.createTable(conn) == 0);

    sylar::orm::Entity order(table);
    order.setString("user_name", "alice");
    order.setString("sku", "book-1");
    order.setInt64("amount", 3);
    order.setString("status", "created");
    assert(mapper.insert(conn, order) == 0);
    assert(order.getInt64("id") == 1);

    auto loaded = mapper.queryByPrimaryKey(conn, sylar::orm::Value((int64_t)1));
    assert(loaded);
    assert(loaded->getString("user_name") == "alice");
    assert(loaded->getInt64("amount") == 3);

    loaded->setString("status", "paid");
    assert(mapper.update(conn, *loaded) == 0);
    loaded = mapper.queryByPrimaryKey(conn, sylar::orm::Value((int64_t)1));
    assert(loaded->getString("status") == "paid");

    auto all = mapper.queryAll(conn, "id ASC");
    assert(all.size() == 1);
    assert(mapper.remove(conn, *loaded) == 0);
    all = mapper.queryAll(conn);
    assert(all.empty());
}

int main()
{
    test_orm_crud();
    return 0;
}
