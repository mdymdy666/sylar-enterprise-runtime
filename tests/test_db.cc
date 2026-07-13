#include "../sylar/db/sqlite.h"
/*
 * 学习说明：test_db 验证 SQLite 基础能力，包括动态加载、连接、执行 SQL、查询、预编译绑定和错误路径。
 * 读完 sylar/db/db.h、sqlite.h、sqlite.cc 后，应回到本文件看每个接口如何被真实调用。
 */
#include "../sylar/config.h"

#include <assert.h>
#include <cstdio>
#include <yaml-cpp/yaml.h>

void test_sqlite_connection()
{
    const char *path = "/tmp/sylar_test_db.sqlite";
    std::remove(path);

    auto conn = sylar::db::SQLiteConnection::Create(path);
    assert(conn);
    assert(conn->execute("CREATE TABLE users(id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, score INTEGER)") == 0);

    auto stmt = conn->prepare("INSERT INTO users(name, score) VALUES(?, ?)");
    assert(stmt);
    assert(stmt->bindString(1, "alice") == 0);
    assert(stmt->bindInt64(2, 42) == 0);
    assert(stmt->execute() == 0);
    assert(conn->getLastInsertId() == 1);

    auto rs = conn->query("SELECT id, name, score FROM users");
    assert(rs);
    assert(rs->next());
    assert(rs->getInt64("id") == 1);
    assert(rs->getString("name") == "alice");
    assert(rs->getInt64("score") == 42);
    assert(!rs->next());

    assert(conn->execute("INSERT INTO not_exists VALUES(1)") != 0);
    assert(conn->getErrno() != 0);
}

void test_transaction()
{
    auto conn = sylar::db::SQLiteConnection::Create(":memory:");
    assert(conn);
    assert(conn->execute("CREATE TABLE kv(k TEXT PRIMARY KEY, v TEXT)") == 0);

    auto trans = conn->openTransaction(false);
    assert(trans);
    assert(trans->execute("INSERT INTO kv(k, v) VALUES('a', 'rollback')") == 0);
    assert(trans->rollback());
    auto rs = conn->query("SELECT count(*) AS c FROM kv");
    assert(rs && rs->next());
    assert(rs->getInt64("c") == 0);

    trans = conn->openTransaction(false);
    assert(trans);
    assert(trans->execute("INSERT INTO kv(k, v) VALUES('a', 'commit')") == 0);
    assert(trans->commit());
    rs = conn->query("SELECT v FROM kv WHERE k='a'");
    assert(rs && rs->next());
    assert(rs->getString("v") == "commit");
}

void test_manager_config()
{
    YAML::Node node = YAML::Load(
        "db:\n"
        "  sqlite:\n"
        "    paths:\n"
        "      unit: /tmp/sylar_manager_db.sqlite\n");
    sylar::Config::LoadFromYaml(node);
    auto conn = sylar::db::SQLiteMgr::GetInstance()->get("unit");
    assert(conn);
    assert(conn->execute("CREATE TABLE IF NOT EXISTS t(id INTEGER)") == 0);
}

int main()
{
    test_sqlite_connection();
    test_transaction();
    test_manager_config();
    return 0;
}
