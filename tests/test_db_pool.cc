#include "../sylar/db/pool.h"
/*
 * 学习说明：test_db_pool 覆盖连接池、RAII 归还、事务提交/回滚、migration 幂等和慢查询审计。
 * 它证明企业应用 repository 依赖的 DB 治理能力不是空壳。
 */

#include <assert.h>
#include <cstdio>

void test_pool_and_transaction()
{
    const char *path = "/tmp/sylar_db_pool.sqlite";
    std::remove(path);
    sylar::db::ConnectionPoolOptions options;
    options.path = path;
    options.min_size = 1;
    options.max_size = 2;
    sylar::db::SQLiteConnectionPool pool(options);
    assert(pool.init());
    assert(pool.total() == 1);

    auto pooled = pool.acquire();
    assert(pooled);
    auto conn = pooled.get();
    assert(conn->execute("CREATE TABLE kv(k TEXT PRIMARY KEY, v TEXT)") == 0);

    sylar::db::TransactionGuard tx(conn);
    assert(tx.begin());
    assert(tx.transaction()->execute("INSERT INTO kv(k, v) VALUES('a', '1')") == 0);
    assert(tx.commit());

    auto rs = conn->query("SELECT v FROM kv WHERE k='a'");
    assert(rs && rs->next());
    assert(rs->getString("v") == "1");

    sylar::db::TransactionGuard rollback(conn);
    assert(rollback.begin());
    assert(rollback.transaction()->execute("INSERT INTO kv(k, v) VALUES('b', '2')") == 0);
    assert(rollback.rollback());
    rs = conn->query("SELECT count(*) AS c FROM kv WHERE k='b'");
    assert(rs && rs->next());
    assert(rs->getInt64("c") == 0);
}

void test_migration_idempotent()
{
    auto conn = sylar::db::SQLiteConnection::Create(":memory:");
    assert(conn);
    sylar::db::MigrationRunner runner;
    sylar::db::Migration migration;
    migration.version = 1;
    migration.name = "create_items";
    migration.statements.push_back(
        "CREATE TABLE items(id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT)");
    runner.add(migration);
    std::string error;
    assert(runner.run(conn, &error));
    assert(runner.run(conn, &error));
    auto versions = runner.appliedVersions(conn);
    assert(versions.size() == 1);
    assert(versions[0] == 1);
}

void test_query_helpers_and_slow_audit()
{
    sylar::db::PageRequest page;
    page.page = 2;
    page.page_size = 10;
    page.sort_by = "created_at";
    page.sort_dir = "DESC";
    std::string order = sylar::db::BuildOrderBy(page, {"id", "created_at"});
    assert(order.find("created_at DESC") != std::string::npos);
    assert(sylar::db::BuildLimitOffset(page).find("OFFSET 10") != std::string::npos);
    assert(sylar::db::SqlEscape("a'b") == "a''b");
    assert(!sylar::db::IsSafeSqlIdentifier("bad;drop"));

    sylar::audit::AuditService::ptr audit(new sylar::audit::AuditService);
    sylar::audit::MemoryAuditSink::ptr sink(new sylar::audit::MemoryAuditSink);
    audit->addSink(sink);
    sylar::db::SlowQueryAuditor auditor(0, audit);
    auto conn = sylar::db::SQLiteConnection::Create(":memory:");
    assert(conn);
    assert(auditor.execute(conn, "CREATE TABLE t(id INTEGER)", "trace") == 0);
    assert(!audit->recent().empty());
}

int main()
{
    test_pool_and_transaction();
    test_migration_idempotent();
    test_query_helpers_and_slow_audit();
    return 0;
}
