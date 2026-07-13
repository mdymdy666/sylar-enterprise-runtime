#include "enterprise_repository.h"
#include "../dto/json_utils.h"
#include "orm/orm.h"
#include "security/security.h"
#include "util.h"

#include <algorithm>
#include <sstream>

namespace enterprise_ops
{
namespace repositories
{

namespace
{

static int64_t NowMs()
{
    return (int64_t)sylar::GetCurrentMS();
}

static std::string Q(const std::string &value)
{
    return "'" + sylar::db::SqlEscape(value) + "'";
}

static std::string Like(const std::string &value)
{
    return "'%" + sylar::db::SqlEscape(value) + "%'";
}

static void BindAudit(sylar::db::Statement::ptr stmt,
                      const models::AuditEventRecord &event)
{
    stmt->bindInt64(1, event.tenant_id);
    stmt->bindInt64(2, event.user_id);
    stmt->bindString(3, event.trace_id);
    stmt->bindString(4, event.actor);
    stmt->bindString(5, event.action);
    stmt->bindString(6, event.target_type);
    stmt->bindString(7, event.target_id);
    stmt->bindString(8, event.result);
    stmt->bindInt64(9, event.duration_ms);
    stmt->bindString(10, event.detail);
    stmt->bindInt64(11, event.created_at ? event.created_at : NowMs());
    stmt->bindInt64(12, NowMs());
}

} // namespace

EnterpriseRepository::EnterpriseRepository(const std::string &db_path)
    : m_dbPath(db_path)
{
}

bool EnterpriseRepository::initialize(std::string *error)
{
    sylar::db::ConnectionPoolOptions options;
    options.path = m_dbPath;
    options.min_size = 1;
    options.max_size = 8;
    m_pool.reset(new sylar::db::SQLiteConnectionPool(options));
    if (!m_pool->init())
    {
        if (error)
        {
            *error = "initialize SQLite connection pool failed";
        }
        return false;
    }
    auto pooled = acquire();
    if (!pooled)
    {
        if (error)
        {
            *error = "acquire migration connection failed";
        }
        return false;
    }
    sylar::db::MigrationRunner runner = buildMigrations();
    if (!runner.run(pooled.get(), error))
    {
        return false;
    }
    return seed(error);
}

std::vector<models::Tenant> EnterpriseRepository::listTenants()
{
    std::vector<models::Tenant> out;
    auto pooled = acquire();
    auto rs = pooled->query("SELECT id, code, name, status FROM tenants ORDER BY id ASC");
    while (rs && rs->next())
    {
        models::Tenant t;
        t.id = rs->getInt64("id");
        t.code = rs->getString("code");
        t.name = rs->getString("name");
        t.status = rs->getString("status");
        out.push_back(t);
    }
    return out;
}

std::vector<models::Permission> EnterpriseRepository::listPermissions(int64_t tenant_id)
{
    std::vector<models::Permission> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT id, tenant_id, code, name, resource, action FROM permissions "
        "WHERE tenant_id=? ORDER BY resource ASC, action ASC");
    stmt->bindInt64(1, tenant_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        models::Permission p;
        p.id = rs->getInt64("id");
        p.tenant_id = rs->getInt64("tenant_id");
        p.code = rs->getString("code");
        p.name = rs->getString("name");
        p.resource = rs->getString("resource");
        p.action = rs->getString("action");
        out.push_back(p);
    }
    return out;
}

std::vector<models::User> EnterpriseRepository::listUsers(int64_t tenant_id,
                                                          const ListOptions &options)
{
    std::vector<models::User> out;
    auto pooled = acquire();
    std::stringstream sql;
    sql << "SELECT id, tenant_id, username, display_name, email, status, version, "
           "password_salt, password_hash FROM users WHERE tenant_id="
        << tenant_id;
    if (!options.q.empty())
    {
        sql << " AND (username LIKE " << Like(options.q)
            << " OR display_name LIKE " << Like(options.q) << ")";
    }
    if (!options.status.empty())
    {
        sql << " AND status=" << Q(options.status);
    }
    sql << sylar::db::BuildOrderBy(options.page, {"id", "username", "status"})
        << sylar::db::BuildLimitOffset(options.page);
    auto rs = pooled->query(sql.str());
    while (rs && rs->next())
    {
        models::User u;
        u.id = rs->getInt64("id");
        u.tenant_id = rs->getInt64("tenant_id");
        u.username = rs->getString("username");
        u.display_name = rs->getString("display_name");
        u.email = rs->getString("email");
        u.status = rs->getString("status");
        u.version = (int)rs->getInt64("version");
        u.password_salt = rs->getString("password_salt");
        u.password_hash = rs->getString("password_hash");
        u.roles = userRoles(pooled.get(), u.id);
        u.permissions = userPermissions(pooled.get(), u.id);
        out.push_back(u);
    }
    return out;
}

models::User EnterpriseRepository::getUser(int64_t user_id)
{
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT id, tenant_id, username, display_name, email, status, version, "
        "password_salt, password_hash FROM users WHERE id=?");
    stmt->bindInt64(1, user_id);
    auto rs = stmt->query();
    if (!rs || !rs->next())
    {
        return models::User();
    }
    models::User u;
    u.id = rs->getInt64("id");
    u.tenant_id = rs->getInt64("tenant_id");
    u.username = rs->getString("username");
    u.display_name = rs->getString("display_name");
    u.email = rs->getString("email");
    u.status = rs->getString("status");
    u.version = (int)rs->getInt64("version");
    u.password_salt = rs->getString("password_salt");
    u.password_hash = rs->getString("password_hash");
    u.roles = userRoles(pooled.get(), u.id);
    u.permissions = userPermissions(pooled.get(), u.id);
    return u;
}

models::User EnterpriseRepository::findUserByUsername(const std::string &username)
{
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT id FROM users WHERE username=? AND status='ACTIVE'");
    stmt->bindString(1, username);
    auto rs = stmt->query();
    if (!rs || !rs->next())
    {
        return models::User();
    }
    return getUser(rs->getInt64("id"));
}

models::User EnterpriseRepository::createUser(const models::User &user,
                                              const std::vector<std::string> &roles)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        return models::User();
    }
    auto stmt = pooled->prepare(
        "INSERT INTO users(tenant_id, username, display_name, email, password_salt, "
        "password_hash, status, version, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, 'ACTIVE', 1, ?, ?)");
    stmt->bindInt64(1, user.tenant_id);
    stmt->bindString(2, user.username);
    stmt->bindString(3, user.display_name);
    stmt->bindString(4, user.email);
    stmt->bindString(5, user.password_salt);
    stmt->bindString(6, user.password_hash);
    stmt->bindInt64(7, NowMs());
    stmt->bindInt64(8, NowMs());
    if (stmt->execute() != 0)
    {
        tx.rollback();
        return models::User();
    }
    int64_t user_id = pooled->getLastInsertId();
    for (auto &role : roles)
    {
        auto role_stmt = pooled->prepare(
            "INSERT INTO user_roles(tenant_id, user_id, role_id, created_at, updated_at) "
            "SELECT ?, ?, id, ?, ? FROM roles WHERE tenant_id=? AND code=?");
        role_stmt->bindInt64(1, user.tenant_id);
        role_stmt->bindInt64(2, user_id);
        role_stmt->bindInt64(3, NowMs());
        role_stmt->bindInt64(4, NowMs());
        role_stmt->bindInt64(5, user.tenant_id);
        role_stmt->bindString(6, role);
        if (role_stmt->execute() != 0)
        {
            tx.rollback();
            return models::User();
        }
    }
    tx.commit();
    return getUser(user_id);
}

std::vector<models::Role> EnterpriseRepository::listRoles(int64_t tenant_id)
{
    std::vector<models::Role> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT id, tenant_id, code, name, description FROM roles "
        "WHERE tenant_id=? ORDER BY id ASC");
    stmt->bindInt64(1, tenant_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        models::Role r;
        r.id = rs->getInt64("id");
        r.tenant_id = rs->getInt64("tenant_id");
        r.code = rs->getString("code");
        r.name = rs->getString("name");
        r.description = rs->getString("description");
        r.permissions = rolePermissions(pooled.get(), r.id);
        out.push_back(r);
    }
    return out;
}

models::Role EnterpriseRepository::createRole(const models::Role &role,
                                              const std::vector<std::string> &permissions)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        return models::Role();
    }
    auto stmt = pooled->prepare(
        "INSERT INTO roles(tenant_id, code, name, description, status, version, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, 'ACTIVE', 1, ?, ?)");
    stmt->bindInt64(1, role.tenant_id);
    stmt->bindString(2, role.code);
    stmt->bindString(3, role.name);
    stmt->bindString(4, role.description);
    stmt->bindInt64(5, NowMs());
    stmt->bindInt64(6, NowMs());
    if (stmt->execute() != 0)
    {
        tx.rollback();
        return models::Role();
    }
    int64_t role_id = pooled->getLastInsertId();
    for (auto &permission : permissions)
    {
        auto ps = pooled->prepare(
            "INSERT INTO role_permissions(tenant_id, role_id, permission_id, created_at, updated_at) "
            "SELECT ?, ?, id, ?, ? FROM permissions WHERE tenant_id=? AND code=?");
        ps->bindInt64(1, role.tenant_id);
        ps->bindInt64(2, role_id);
        ps->bindInt64(3, NowMs());
        ps->bindInt64(4, NowMs());
        ps->bindInt64(5, role.tenant_id);
        ps->bindString(6, permission);
        if (ps->execute() != 0)
        {
            tx.rollback();
            return models::Role();
        }
    }
    tx.commit();
    auto roles = listRoles(role.tenant_id);
    for (auto &i : roles)
    {
        if (i.id == role_id)
        {
            return i;
        }
    }
    return models::Role();
}

std::vector<UserRoleAssignment> EnterpriseRepository::listUserRoles(int64_t tenant_id,
                                                                    int64_t user_id)
{
    std::vector<UserRoleAssignment> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT u.id AS user_id, u.username, r.id AS role_id, r.code AS role_code, "
        "r.name AS role_name, ur.status "
        "FROM user_roles ur JOIN users u ON ur.user_id=u.id "
        "JOIN roles r ON ur.role_id=r.id "
        "WHERE ur.tenant_id=? AND ur.user_id=? ORDER BY r.code ASC");
    stmt->bindInt64(1, tenant_id);
    stmt->bindInt64(2, user_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        UserRoleAssignment row;
        row.user_id = rs->getInt64("user_id");
        row.username = rs->getString("username");
        row.role_id = rs->getInt64("role_id");
        row.role_code = rs->getString("role_code");
        row.role_name = rs->getString("role_name");
        row.status = rs->getString("status");
        out.push_back(row);
    }
    return out;
}

std::vector<RolePermissionAssignment> EnterpriseRepository::listRolePermissions(int64_t tenant_id,
                                                                                int64_t role_id)
{
    std::vector<RolePermissionAssignment> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT r.id AS role_id, r.code AS role_code, p.id AS permission_id, "
        "p.code AS permission_code, p.resource, p.action, rp.status "
        "FROM role_permissions rp JOIN roles r ON rp.role_id=r.id "
        "JOIN permissions p ON rp.permission_id=p.id "
        "WHERE rp.tenant_id=? AND rp.role_id=? ORDER BY p.resource ASC, p.action ASC");
    stmt->bindInt64(1, tenant_id);
    stmt->bindInt64(2, role_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        RolePermissionAssignment row;
        row.role_id = rs->getInt64("role_id");
        row.role_code = rs->getString("role_code");
        row.permission_id = rs->getInt64("permission_id");
        row.permission_code = rs->getString("permission_code");
        row.resource = rs->getString("resource");
        row.action = rs->getString("action");
        row.status = rs->getString("status");
        out.push_back(row);
    }
    return out;
}

std::vector<PermissionMatrixRow> EnterpriseRepository::permissionMatrix(int64_t tenant_id)
{
    std::vector<PermissionMatrixRow> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT r.code AS role_code, r.name AS role_name, p.code AS permission_code, "
        "p.resource, p.action, "
        "CASE WHEN rp.id IS NOT NULL AND rp.status='ACTIVE' THEN 1 ELSE 0 END AS granted "
        "FROM roles r CROSS JOIN permissions p "
        "LEFT JOIN role_permissions rp ON rp.role_id=r.id AND rp.permission_id=p.id "
        "WHERE r.tenant_id=? AND p.tenant_id=? AND r.status='ACTIVE' AND p.status='ACTIVE' "
        "ORDER BY r.code ASC, p.resource ASC, p.action ASC");
    stmt->bindInt64(1, tenant_id);
    stmt->bindInt64(2, tenant_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        PermissionMatrixRow row;
        row.role_code = rs->getString("role_code");
        row.role_name = rs->getString("role_name");
        row.permission_code = rs->getString("permission_code");
        row.resource = rs->getString("resource");
        row.action = rs->getString("action");
        row.granted = rs->getInt64("granted") != 0;
        out.push_back(row);
    }
    return out;
}

bool EnterpriseRepository::assignRoleToUser(int64_t tenant_id, int64_t user_id,
                                            const std::string &role_code,
                                            std::string *error)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        if (error)
        {
            *error = "begin role assignment transaction failed";
        }
        return false;
    }
    int64_t user_count = scalarInt(pooled.get(),
                                   "SELECT count(*) FROM users WHERE tenant_id=" + std::to_string(tenant_id) +
                                       " AND id=" + std::to_string(user_id) + " AND status='ACTIVE'");
    int64_t role_count = scalarInt(pooled.get(),
                                   "SELECT count(*) FROM roles WHERE tenant_id=" + std::to_string(tenant_id) +
                                       " AND code=" + Q(role_code) + " AND status='ACTIVE'");
    if (!user_count || !role_count)
    {
        tx.rollback();
        if (error)
        {
            *error = !user_count ? "user not found" : "role not found";
        }
        return false;
    }
    auto stmt = pooled->prepare(
        "INSERT OR IGNORE INTO user_roles(tenant_id, user_id, role_id, status, version, created_at, updated_at) "
        "SELECT ?, ?, id, 'ACTIVE', 1, ?, ? FROM roles WHERE tenant_id=? AND code=?");
    stmt->bindInt64(1, tenant_id);
    stmt->bindInt64(2, user_id);
    stmt->bindInt64(3, NowMs());
    stmt->bindInt64(4, NowMs());
    stmt->bindInt64(5, tenant_id);
    stmt->bindString(6, role_code);
    if (stmt->execute() != 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "insert user role failed";
        }
        return false;
    }
    auto activate = pooled->prepare(
        "UPDATE user_roles SET status='ACTIVE', version=version+1, updated_at=? "
        "WHERE tenant_id=? AND user_id=? AND role_id=(SELECT id FROM roles WHERE tenant_id=? AND code=?)");
    activate->bindInt64(1, NowMs());
    activate->bindInt64(2, tenant_id);
    activate->bindInt64(3, user_id);
    activate->bindInt64(4, tenant_id);
    activate->bindString(5, role_code);
    if (activate->execute() != 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "activate user role failed";
        }
        return false;
    }
    return tx.commit();
}

bool EnterpriseRepository::revokeRoleFromUser(int64_t tenant_id, int64_t user_id,
                                              const std::string &role_code,
                                              std::string *error)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        if (error)
        {
            *error = "begin revoke transaction failed";
        }
        return false;
    }
    auto stmt = pooled->prepare(
        "UPDATE user_roles SET status='REVOKED', version=version+1, updated_at=? "
        "WHERE tenant_id=? AND user_id=? AND role_id=(SELECT id FROM roles WHERE tenant_id=? AND code=?)");
    stmt->bindInt64(1, NowMs());
    stmt->bindInt64(2, tenant_id);
    stmt->bindInt64(3, user_id);
    stmt->bindInt64(4, tenant_id);
    stmt->bindString(5, role_code);
    if (stmt->execute() != 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "revoke user role failed";
        }
        return false;
    }
    return tx.commit();
}

bool EnterpriseRepository::grantPermissionToRole(int64_t tenant_id,
                                                 const std::string &role_code,
                                                 const std::string &permission_code,
                                                 std::string *error)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        if (error)
        {
            *error = "begin permission grant transaction failed";
        }
        return false;
    }
    int64_t role_count = scalarInt(pooled.get(),
                                   "SELECT count(*) FROM roles WHERE tenant_id=" + std::to_string(tenant_id) +
                                       " AND code=" + Q(role_code) + " AND status='ACTIVE'");
    int64_t permission_count = scalarInt(pooled.get(),
                                         "SELECT count(*) FROM permissions WHERE tenant_id=" + std::to_string(tenant_id) +
                                             " AND code=" + Q(permission_code) + " AND status='ACTIVE'");
    if (!role_count || !permission_count)
    {
        tx.rollback();
        if (error)
        {
            *error = !role_count ? "role not found" : "permission not found";
        }
        return false;
    }
    auto stmt = pooled->prepare(
        "INSERT OR IGNORE INTO role_permissions(tenant_id, role_id, permission_id, status, version, created_at, updated_at) "
        "SELECT ?, r.id, p.id, 'ACTIVE', 1, ?, ? FROM roles r, permissions p "
        "WHERE r.tenant_id=? AND p.tenant_id=? AND r.code=? AND p.code=?");
    stmt->bindInt64(1, tenant_id);
    stmt->bindInt64(2, NowMs());
    stmt->bindInt64(3, NowMs());
    stmt->bindInt64(4, tenant_id);
    stmt->bindInt64(5, tenant_id);
    stmt->bindString(6, role_code);
    stmt->bindString(7, permission_code);
    if (stmt->execute() != 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "insert role permission failed";
        }
        return false;
    }
    auto activate = pooled->prepare(
        "UPDATE role_permissions SET status='ACTIVE', version=version+1, updated_at=? "
        "WHERE tenant_id=? "
        "AND role_id=(SELECT id FROM roles WHERE tenant_id=? AND code=?) "
        "AND permission_id=(SELECT id FROM permissions WHERE tenant_id=? AND code=?)");
    activate->bindInt64(1, NowMs());
    activate->bindInt64(2, tenant_id);
    activate->bindInt64(3, tenant_id);
    activate->bindString(4, role_code);
    activate->bindInt64(5, tenant_id);
    activate->bindString(6, permission_code);
    if (activate->execute() != 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "activate role permission failed";
        }
        return false;
    }
    return tx.commit();
}

bool EnterpriseRepository::revokePermissionFromRole(int64_t tenant_id,
                                                    const std::string &role_code,
                                                    const std::string &permission_code,
                                                    std::string *error)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        if (error)
        {
            *error = "begin permission revoke transaction failed";
        }
        return false;
    }
    auto stmt = pooled->prepare(
        "UPDATE role_permissions SET status='REVOKED', version=version+1, updated_at=? "
        "WHERE tenant_id=? "
        "AND role_id=(SELECT id FROM roles WHERE tenant_id=? AND code=?) "
        "AND permission_id=(SELECT id FROM permissions WHERE tenant_id=? AND code=?)");
    stmt->bindInt64(1, NowMs());
    stmt->bindInt64(2, tenant_id);
    stmt->bindInt64(3, tenant_id);
    stmt->bindString(4, role_code);
    stmt->bindInt64(5, tenant_id);
    stmt->bindString(6, permission_code);
    if (stmt->execute() != 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "revoke role permission failed";
        }
        return false;
    }
    return tx.commit();
}

std::vector<models::Product> EnterpriseRepository::listProducts(int64_t tenant_id,
                                                                const ListOptions &options)
{
    std::vector<models::Product> out;
    auto pooled = acquire();
    std::stringstream sql;
    sql << "SELECT id, tenant_id, sku, name, category, unit_price, status, version "
           "FROM products WHERE tenant_id="
        << tenant_id;
    if (!options.q.empty())
    {
        sql << " AND (sku LIKE " << Like(options.q)
            << " OR name LIKE " << Like(options.q) << ")";
    }
    if (!options.status.empty())
    {
        sql << " AND status=" << Q(options.status);
    }
    sql << sylar::db::BuildOrderBy(options.page, {"id", "sku", "name", "unit_price"})
        << sylar::db::BuildLimitOffset(options.page);
    auto rs = pooled->query(sql.str());
    while (rs && rs->next())
    {
        models::Product p;
        p.id = rs->getInt64("id");
        p.tenant_id = rs->getInt64("tenant_id");
        p.sku = rs->getString("sku");
        p.name = rs->getString("name");
        p.category = rs->getString("category");
        p.unit_price = rs->getDouble("unit_price");
        p.status = rs->getString("status");
        p.version = (int)rs->getInt64("version");
        out.push_back(p);
    }
    return out;
}

models::Product EnterpriseRepository::getProductBySku(int64_t tenant_id,
                                                      const std::string &sku)
{
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT id, tenant_id, sku, name, category, unit_price, status, version "
        "FROM products WHERE tenant_id=? AND sku=?");
    stmt->bindInt64(1, tenant_id);
    stmt->bindString(2, sku);
    auto rs = stmt->query();
    if (!rs || !rs->next())
    {
        return models::Product();
    }
    models::Product p;
    p.id = rs->getInt64("id");
    p.tenant_id = rs->getInt64("tenant_id");
    p.sku = rs->getString("sku");
    p.name = rs->getString("name");
    p.category = rs->getString("category");
    p.unit_price = rs->getDouble("unit_price");
    p.status = rs->getString("status");
    p.version = (int)rs->getInt64("version");
    return p;
}

models::Product EnterpriseRepository::createProduct(const models::Product &product)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        return models::Product();
    }
    sylar::orm::Table::ptr table = models::ProductOrmTable();
    sylar::orm::Mapper mapper(table);
    sylar::orm::Entity entity(table);
    entity.setInt64("tenant_id", product.tenant_id);
    entity.setString("sku", product.sku);
    entity.setString("name", product.name);
    entity.setString("category", product.category);
    entity.setDouble("unit_price", product.unit_price);
    entity.setString("status", product.status.empty() ? "ACTIVE" : product.status);
    entity.setInt64("version", 1);
    entity.setInt64("created_at", NowMs());
    entity.setInt64("updated_at", NowMs());
    if (mapper.insert(pooled.get(), entity) != 0)
    {
        tx.rollback();
        return models::Product();
    }
    tx.commit();
    return getProductBySku(product.tenant_id, product.sku);
}

std::vector<models::Warehouse> EnterpriseRepository::listWarehouses(int64_t tenant_id)
{
    std::vector<models::Warehouse> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT id, tenant_id, code, name, region, status FROM warehouses "
        "WHERE tenant_id=? ORDER BY code ASC");
    stmt->bindInt64(1, tenant_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        models::Warehouse w;
        w.id = rs->getInt64("id");
        w.tenant_id = rs->getInt64("tenant_id");
        w.code = rs->getString("code");
        w.name = rs->getString("name");
        w.region = rs->getString("region");
        w.status = rs->getString("status");
        out.push_back(w);
    }
    return out;
}

std::vector<models::Inventory> EnterpriseRepository::listInventory(int64_t tenant_id,
                                                                   const ListOptions &options)
{
    std::vector<models::Inventory> out;
    auto pooled = acquire();
    std::stringstream sql;
    sql << "SELECT i.id AS inventory_id, i.tenant_id, i.product_id, i.warehouse_id, p.sku, p.name AS product_name, "
           "w.code AS warehouse_code, i.available_qty, i.reserved_qty, i.safety_stock, i.status, i.version "
           "FROM inventory i JOIN products p ON i.product_id=p.id "
           "JOIN warehouses w ON i.warehouse_id=w.id WHERE i.tenant_id="
        << tenant_id;
    if (!options.q.empty())
    {
        sql << " AND (p.sku LIKE " << Like(options.q)
            << " OR p.name LIKE " << Like(options.q)
            << " OR w.code LIKE " << Like(options.q) << ")";
    }
    if (!options.status.empty())
    {
        if (options.status == "LOW")
        {
            sql << " AND i.available_qty <= i.safety_stock";
        }
        else
        {
            sql << " AND i.status=" << Q(options.status);
        }
    }
    sql << sylar::db::BuildOrderBy(options.page, {"inventory_id", "available_qty", "reserved_qty"})
        << sylar::db::BuildLimitOffset(options.page);
    auto rs = pooled->query(sql.str());
    while (rs && rs->next())
    {
        models::Inventory i;
        i.id = rs->getInt64("inventory_id");
        i.tenant_id = rs->getInt64("tenant_id");
        i.product_id = rs->getInt64("product_id");
        i.warehouse_id = rs->getInt64("warehouse_id");
        i.sku = rs->getString("sku");
        i.product_name = rs->getString("product_name");
        i.warehouse_code = rs->getString("warehouse_code");
        i.available_qty = rs->getInt64("available_qty");
        i.reserved_qty = rs->getInt64("reserved_qty");
        i.safety_stock = rs->getInt64("safety_stock");
        i.status = rs->getString("status");
        i.version = (int)rs->getInt64("version");
        out.push_back(i);
    }
    return out;
}

models::Inventory EnterpriseRepository::getInventoryBySku(int64_t tenant_id,
                                                          const std::string &sku,
                                                          const std::string &warehouse_code)
{
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT i.id, i.tenant_id, i.product_id, i.warehouse_id, p.sku, p.name AS product_name, "
        "w.code AS warehouse_code, i.available_qty, i.reserved_qty, i.safety_stock, i.status, i.version "
        "FROM inventory i JOIN products p ON i.product_id=p.id "
        "JOIN warehouses w ON i.warehouse_id=w.id "
        "WHERE i.tenant_id=? AND p.sku=? AND w.code=?");
    stmt->bindInt64(1, tenant_id);
    stmt->bindString(2, sku);
    stmt->bindString(3, warehouse_code);
    auto rs = stmt->query();
    if (!rs || !rs->next())
    {
        return models::Inventory();
    }
    models::Inventory i;
    i.id = rs->getInt64("id");
    i.tenant_id = rs->getInt64("tenant_id");
    i.product_id = rs->getInt64("product_id");
    i.warehouse_id = rs->getInt64("warehouse_id");
    i.sku = rs->getString("sku");
    i.product_name = rs->getString("product_name");
    i.warehouse_code = rs->getString("warehouse_code");
    i.available_qty = rs->getInt64("available_qty");
    i.reserved_qty = rs->getInt64("reserved_qty");
    i.safety_stock = rs->getInt64("safety_stock");
    i.status = rs->getString("status");
    i.version = (int)rs->getInt64("version");
    return i;
}

bool EnterpriseRepository::adjustInventory(int64_t tenant_id,
                                           const std::string &sku,
                                           const std::string &warehouse_code,
                                           int64_t delta_available,
                                           const std::string &reason,
                                           std::string *error)
{
    (void)reason;
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        if (error)
        {
            *error = "begin inventory transaction failed";
        }
        return false;
    }
    auto stmt = pooled->prepare(
        "UPDATE inventory SET available_qty=available_qty+?, version=version+1, updated_at=? "
        "WHERE tenant_id=? AND product_id=(SELECT id FROM products WHERE tenant_id=? AND sku=?) "
        "AND warehouse_id=(SELECT id FROM warehouses WHERE tenant_id=? AND code=?) "
        "AND available_qty + ? >= 0");
    stmt->bindInt64(1, delta_available);
    stmt->bindInt64(2, NowMs());
    stmt->bindInt64(3, tenant_id);
    stmt->bindInt64(4, tenant_id);
    stmt->bindString(5, sku);
    stmt->bindInt64(6, tenant_id);
    stmt->bindString(7, warehouse_code);
    stmt->bindInt64(8, delta_available);
    if (stmt->execute() != 0 || pooled->getChanges() == 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "inventory not found or negative stock";
        }
        return false;
    }
    return tx.commit();
}

bool EnterpriseRepository::reserveInventory(sylar::db::Connection::ptr conn,
                                            int64_t tenant_id,
                                            const std::vector<OrderLineInput> &items,
                                            std::string *error)
{
    for (auto &item : items)
    {
        auto stmt = conn->prepare(
            "UPDATE inventory SET available_qty=available_qty-?, reserved_qty=reserved_qty+?, "
            "version=version+1, updated_at=? "
            "WHERE tenant_id=? AND product_id=(SELECT id FROM products WHERE tenant_id=? AND sku=?) "
            "AND warehouse_id=(SELECT id FROM warehouses WHERE tenant_id=? AND code=?) "
            "AND available_qty>=?");
        stmt->bindInt64(1, item.quantity);
        stmt->bindInt64(2, item.quantity);
        stmt->bindInt64(3, NowMs());
        stmt->bindInt64(4, tenant_id);
        stmt->bindInt64(5, tenant_id);
        stmt->bindString(6, item.sku);
        stmt->bindInt64(7, tenant_id);
        stmt->bindString(8, item.warehouse_code);
        stmt->bindInt64(9, item.quantity);
        if (stmt->execute() != 0 || conn->getChanges() == 0)
        {
            if (error)
            {
                *error = "insufficient inventory for " + item.sku;
            }
            return false;
        }
    }
    return true;
}

bool EnterpriseRepository::releaseInventory(sylar::db::Connection::ptr conn,
                                            int64_t tenant_id,
                                            const std::vector<models::OrderItem> &items,
                                            std::string *error)
{
    for (auto &item : items)
    {
        auto stmt = conn->prepare(
            "UPDATE inventory SET available_qty=available_qty+?, reserved_qty=reserved_qty-?, "
            "version=version+1, updated_at=? WHERE tenant_id=? AND product_id=? "
            "AND warehouse_id=? AND reserved_qty>=?");
        stmt->bindInt64(1, item.quantity);
        stmt->bindInt64(2, item.quantity);
        stmt->bindInt64(3, NowMs());
        stmt->bindInt64(4, tenant_id);
        stmt->bindInt64(5, item.product_id);
        stmt->bindInt64(6, item.warehouse_id);
        stmt->bindInt64(7, item.quantity);
        if (stmt->execute() != 0 || conn->getChanges() == 0)
        {
            if (error)
            {
                *error = "reserved inventory missing for " + item.sku;
            }
            return false;
        }
    }
    return true;
}

bool EnterpriseRepository::shipInventory(sylar::db::Connection::ptr conn,
                                         int64_t tenant_id,
                                         const std::vector<models::OrderItem> &items,
                                         std::string *error)
{
    for (auto &item : items)
    {
        auto stmt = conn->prepare(
            "UPDATE inventory SET reserved_qty=reserved_qty-?, version=version+1, updated_at=? "
            "WHERE tenant_id=? AND product_id=? AND warehouse_id=? AND reserved_qty>=?");
        stmt->bindInt64(1, item.quantity);
        stmt->bindInt64(2, NowMs());
        stmt->bindInt64(3, tenant_id);
        stmt->bindInt64(4, item.product_id);
        stmt->bindInt64(5, item.warehouse_id);
        stmt->bindInt64(6, item.quantity);
        if (stmt->execute() != 0 || conn->getChanges() == 0)
        {
            if (error)
            {
                *error = "reserved stock not enough to ship " + item.sku;
            }
            return false;
        }
    }
    return true;
}

std::vector<models::RiskRule> EnterpriseRepository::listRiskRules(int64_t tenant_id)
{
    std::vector<models::RiskRule> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT id, tenant_id, code, name, field, op, threshold, score, status, version "
        "FROM risk_rules WHERE tenant_id=? ORDER BY id ASC");
    stmt->bindInt64(1, tenant_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        models::RiskRule r;
        r.id = rs->getInt64("id");
        r.tenant_id = rs->getInt64("tenant_id");
        r.code = rs->getString("code");
        r.name = rs->getString("name");
        r.field = rs->getString("field");
        r.op = rs->getString("op");
        r.threshold = rs->getDouble("threshold");
        r.score = (int)rs->getInt64("score");
        r.status = rs->getString("status");
        r.version = (int)rs->getInt64("version");
        out.push_back(r);
    }
    return out;
}

models::RiskRule EnterpriseRepository::createRiskRule(const models::RiskRule &rule)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        return models::RiskRule();
    }
    auto stmt = pooled->prepare(
        "INSERT INTO risk_rules(tenant_id, code, name, field, op, threshold, score, status, version, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, 'ACTIVE', 1, ?, ?)");
    stmt->bindInt64(1, rule.tenant_id);
    stmt->bindString(2, rule.code);
    stmt->bindString(3, rule.name);
    stmt->bindString(4, rule.field);
    stmt->bindString(5, rule.op);
    stmt->bindDouble(6, rule.threshold);
    stmt->bindInt64(7, rule.score);
    stmt->bindInt64(8, NowMs());
    stmt->bindInt64(9, NowMs());
    if (stmt->execute() != 0)
    {
        tx.rollback();
        return models::RiskRule();
    }
    tx.commit();
    auto rules = listRiskRules(rule.tenant_id);
    return rules.empty() ? models::RiskRule() : rules.back();
}

models::Order EnterpriseRepository::createOrder(const CreateOrderInput &input,
                                                const std::string &initial_status,
                                                int risk_score,
                                                const std::string &risk_reason,
                                                bool reserve,
                                                std::string *error)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        if (error)
        {
            *error = "begin order transaction failed";
        }
        return models::Order();
    }
    double total = 0;
    std::vector<models::Product> products;
    std::vector<models::Warehouse> warehouses = listWarehouses(input.tenant_id);
    std::map<std::string, models::Warehouse> wh_by_code;
    for (auto &w : warehouses)
    {
        wh_by_code[w.code] = w;
    }
    for (auto &line : input.items)
    {
        models::Product p = getProductBySku(input.tenant_id, line.sku);
        if (!p.id || line.quantity <= 0)
        {
            tx.rollback();
            if (error)
            {
                *error = "invalid order line " + line.sku;
            }
            return models::Order();
        }
        if (wh_by_code.find(line.warehouse_code) == wh_by_code.end())
        {
            tx.rollback();
            if (error)
            {
                *error = "unknown warehouse " + line.warehouse_code;
            }
            return models::Order();
        }
        products.push_back(p);
        total += p.unit_price * line.quantity;
    }
    if (reserve && !reserveInventory(pooled.get(), input.tenant_id, input.items, error))
    {
        tx.rollback();
        return models::Order();
    }
    int64_t sequence = scalarInt(pooled.get(), "SELECT IFNULL(MAX(id),0)+1 FROM orders");
    std::string order_no = models::NextOrderNo(input.tenant_id, sequence);
    auto stmt = pooled->prepare(
        "INSERT INTO orders(tenant_id, order_no, customer_user_id, customer_name, status, "
        "payment_status, total_amount, risk_score, risk_reason, version, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, 'UNPAID', ?, ?, ?, 1, ?, ?)");
    stmt->bindInt64(1, input.tenant_id);
    stmt->bindString(2, order_no);
    stmt->bindInt64(3, input.customer_user_id);
    stmt->bindString(4, input.customer_name);
    stmt->bindString(5, initial_status);
    stmt->bindDouble(6, total);
    stmt->bindInt64(7, risk_score);
    stmt->bindString(8, risk_reason);
    stmt->bindInt64(9, NowMs());
    stmt->bindInt64(10, NowMs());
    if (stmt->execute() != 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "insert order failed";
        }
        return models::Order();
    }
    int64_t order_id = pooled->getLastInsertId();
    for (size_t idx = 0; idx < input.items.size(); ++idx)
    {
        const OrderLineInput &line = input.items[idx];
        const models::Product &p = products[idx];
        models::Warehouse w = wh_by_code[line.warehouse_code];
        auto item_stmt = pooled->prepare(
            "INSERT INTO order_items(tenant_id, order_id, product_id, warehouse_id, sku, product_name, "
            "quantity, unit_price, line_amount, status, created_at, updated_at) "
            "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, 'ACTIVE', ?, ?)");
        item_stmt->bindInt64(1, input.tenant_id);
        item_stmt->bindInt64(2, order_id);
        item_stmt->bindInt64(3, p.id);
        item_stmt->bindInt64(4, w.id);
        item_stmt->bindString(5, p.sku);
        item_stmt->bindString(6, p.name);
        item_stmt->bindInt64(7, line.quantity);
        item_stmt->bindDouble(8, p.unit_price);
        item_stmt->bindDouble(9, p.unit_price * line.quantity);
        item_stmt->bindInt64(10, NowMs());
        item_stmt->bindInt64(11, NowMs());
        if (item_stmt->execute() != 0)
        {
            tx.rollback();
            if (error)
            {
                *error = "insert order item failed";
            }
            return models::Order();
        }
    }
    if (!tx.commit())
    {
        if (error)
        {
            *error = "commit order failed";
        }
        return models::Order();
    }
    return getOrder(input.tenant_id, order_id);
}

std::vector<models::Order> EnterpriseRepository::listOrders(int64_t tenant_id,
                                                            const ListOptions &options)
{
    std::vector<models::Order> out;
    auto pooled = acquire();
    std::stringstream sql;
    sql << "SELECT id, tenant_id, order_no, customer_user_id, customer_name, status, "
           "payment_status, total_amount, risk_score, risk_reason, version "
           "FROM orders WHERE tenant_id="
        << tenant_id;
    if (!options.q.empty())
    {
        sql << " AND (order_no LIKE " << Like(options.q)
            << " OR customer_name LIKE " << Like(options.q) << ")";
    }
    if (!options.status.empty())
    {
        sql << " AND status=" << Q(options.status);
    }
    sql << sylar::db::BuildOrderBy(options.page, {"id", "order_no", "status", "total_amount"})
        << sylar::db::BuildLimitOffset(options.page);
    auto rs = pooled->query(sql.str());
    while (rs && rs->next())
    {
        out.push_back(mapOrder(pooled.get(), rs, false));
    }
    return out;
}

models::Order EnterpriseRepository::getOrder(int64_t tenant_id, int64_t order_id)
{
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT id, tenant_id, order_no, customer_user_id, customer_name, status, "
        "payment_status, total_amount, risk_score, risk_reason, version "
        "FROM orders WHERE tenant_id=? AND id=?");
    stmt->bindInt64(1, tenant_id);
    stmt->bindInt64(2, order_id);
    auto rs = stmt->query();
    if (!rs || !rs->next())
    {
        return models::Order();
    }
    return mapOrder(pooled.get(), rs, true);
}

bool EnterpriseRepository::transitionOrder(int64_t tenant_id, int64_t order_id,
                                           const std::string &to_status,
                                           const std::string &payment_status,
                                           bool reserve_on_approve,
                                           bool ship_on_transition,
                                           std::string *error)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        if (error)
        {
            *error = "begin transition transaction failed";
        }
        return false;
    }
    models::Order order = getOrder(tenant_id, order_id);
    if (!order.id)
    {
        tx.rollback();
        if (error)
        {
            *error = "order not found";
        }
        return false;
    }
    if (!models::IsValidOrderTransition(order.status, to_status))
    {
        tx.rollback();
        if (error)
        {
            *error = "illegal order state transition " + order.status + " -> " + to_status;
        }
        return false;
    }
    if (reserve_on_approve)
    {
        auto lines = orderLineInputs(order.items);
        if (!reserveInventory(pooled.get(), tenant_id, lines, error))
        {
            tx.rollback();
            return false;
        }
    }
    if (ship_on_transition)
    {
        if (!shipInventory(pooled.get(), tenant_id, order.items, error))
        {
            tx.rollback();
            return false;
        }
    }
    auto stmt = pooled->prepare(
        "UPDATE orders SET status=?, payment_status=CASE WHEN ?='' THEN payment_status ELSE ? END, "
        "version=version+1, updated_at=? WHERE tenant_id=? AND id=?");
    stmt->bindString(1, to_status);
    stmt->bindString(2, payment_status);
    stmt->bindString(3, payment_status);
    stmt->bindInt64(4, NowMs());
    stmt->bindInt64(5, tenant_id);
    stmt->bindInt64(6, order_id);
    if (stmt->execute() != 0 || pooled->getChanges() == 0)
    {
        tx.rollback();
        if (error)
        {
            *error = "update order failed";
        }
        return false;
    }
    return tx.commit();
}

bool EnterpriseRepository::appendAudit(const models::AuditEventRecord &event)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        return false;
    }
    auto stmt = pooled->prepare(
        "INSERT INTO audit_events(tenant_id, user_id, trace_id, actor, action, target_type, target_id, "
        "result, duration_ms, detail, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    BindAudit(stmt, event);
    if (stmt->execute() != 0)
    {
        tx.rollback();
        return false;
    }
    return tx.commit();
}

bool EnterpriseRepository::appendAudit(const sylar::audit::AuditEvent &event)
{
    models::AuditEventRecord record;
    record.tenant_id = event.tenant_id;
    record.user_id = event.user_id;
    record.trace_id = event.trace_id;
    record.actor = event.actor;
    record.action = event.action;
    record.target_type = event.target_type;
    record.target_id = event.target_id;
    record.result = event.result;
    record.duration_ms = (int64_t)event.duration_ms;
    record.detail = event.detail;
    record.created_at = (int64_t)event.timestamp_ms;
    return appendAudit(record);
}

std::vector<models::AuditEventRecord> EnterpriseRepository::listAudit(int64_t tenant_id,
                                                                      const ListOptions &options)
{
    std::vector<models::AuditEventRecord> out;
    auto pooled = acquire();
    std::stringstream sql;
    sql << "SELECT id, tenant_id, user_id, trace_id, actor, action, target_type, target_id, "
           "result, duration_ms, detail, created_at FROM audit_events WHERE tenant_id="
        << tenant_id;
    if (options.user_id > 0)
    {
        sql << " AND user_id=" << options.user_id;
    }
    if (!options.action.empty())
    {
        sql << " AND action LIKE " << Like(options.action);
    }
    if (!options.result.empty())
    {
        sql << " AND result=" << Q(options.result);
    }
    sql << sylar::db::BuildOrderBy(options.page, {"id", "created_at", "action", "result"})
        << sylar::db::BuildLimitOffset(options.page);
    auto rs = pooled->query(sql.str());
    while (rs && rs->next())
    {
        models::AuditEventRecord e;
        e.id = rs->getInt64("id");
        e.tenant_id = rs->getInt64("tenant_id");
        e.user_id = rs->getInt64("user_id");
        e.trace_id = rs->getString("trace_id");
        e.actor = rs->getString("actor");
        e.action = rs->getString("action");
        e.target_type = rs->getString("target_type");
        e.target_id = rs->getString("target_id");
        e.result = rs->getString("result");
        e.duration_ms = rs->getInt64("duration_ms");
        e.detail = rs->getString("detail");
        e.created_at = rs->getInt64("created_at");
        out.push_back(e);
    }
    return out;
}

RepositoryStats EnterpriseRepository::stats(int64_t tenant_id)
{
    RepositoryStats s;
    auto pooled = acquire();
    s.orders_total = scalarInt(pooled.get(), "SELECT count(*) FROM orders WHERE tenant_id=" + std::to_string(tenant_id));
    s.risk_orders = scalarInt(pooled.get(), "SELECT count(*) FROM orders WHERE tenant_id=" + std::to_string(tenant_id) + " AND status='PENDING_REVIEW'");
    s.low_stock = scalarInt(pooled.get(), "SELECT count(*) FROM inventory WHERE tenant_id=" + std::to_string(tenant_id) + " AND available_qty<=safety_stock");
    auto rs = pooled->query("SELECT AVG(duration_ms) AS avg_ms FROM audit_events WHERE tenant_id=" + std::to_string(tenant_id));
    if (rs && rs->next())
    {
        s.avg_latency_ms = rs->getDouble("avg_ms");
    }
    return s;
}

std::vector<OrderStatusMetric> EnterpriseRepository::orderStatusMetrics(int64_t tenant_id)
{
    std::vector<OrderStatusMetric> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT status, payment_status, count(*) AS order_count, "
        "IFNULL(sum(total_amount),0) AS amount "
        "FROM orders WHERE tenant_id=? GROUP BY status, payment_status "
        "ORDER BY status ASC, payment_status ASC");
    stmt->bindInt64(1, tenant_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        OrderStatusMetric row;
        row.status = rs->getString("status");
        row.payment_status = rs->getString("payment_status");
        row.count = rs->getInt64("order_count");
        row.amount = rs->getDouble("amount");
        out.push_back(row);
    }
    return out;
}

std::vector<RiskProductMetric> EnterpriseRepository::topRiskProducts(int64_t tenant_id,
                                                                     int limit)
{
    std::vector<RiskProductMetric> out;
    if (limit <= 0)
    {
        limit = 10;
    }
    if (limit > 50)
    {
        limit = 50;
    }
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT oi.sku, oi.product_name, count(DISTINCT o.id) AS order_count, "
        "sum(oi.quantity) AS quantity, sum(oi.line_amount) AS amount, "
        "max(o.risk_score) AS max_risk_score "
        "FROM order_items oi JOIN orders o ON oi.order_id=o.id "
        "WHERE o.tenant_id=? AND (o.risk_score>0 OR o.status IN ('PENDING_REVIEW','REJECTED')) "
        "GROUP BY oi.sku, oi.product_name ORDER BY max_risk_score DESC, amount DESC LIMIT ?");
    stmt->bindInt64(1, tenant_id);
    stmt->bindInt64(2, limit);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        RiskProductMetric row;
        row.sku = rs->getString("sku");
        row.product_name = rs->getString("product_name");
        row.order_count = rs->getInt64("order_count");
        row.quantity = rs->getInt64("quantity");
        row.amount = rs->getDouble("amount");
        row.max_risk_score = rs->getInt64("max_risk_score");
        out.push_back(row);
    }
    return out;
}

std::vector<InventoryCoverageMetric> EnterpriseRepository::inventoryCoverage(int64_t tenant_id)
{
    std::vector<InventoryCoverageMetric> out;
    auto pooled = acquire();
    auto stmt = pooled->prepare(
        "SELECT IFNULL(p.category,'uncategorized') AS category, "
        "count(DISTINCT p.id) AS sku_count, "
        "sum(i.available_qty) AS available_qty, "
        "sum(i.reserved_qty) AS reserved_qty, "
        "sum(i.safety_stock) AS safety_stock, "
        "sum(CASE WHEN i.available_qty<=i.safety_stock THEN 1 ELSE 0 END) AS low_stock_count "
        "FROM inventory i JOIN products p ON i.product_id=p.id "
        "WHERE i.tenant_id=? GROUP BY IFNULL(p.category,'uncategorized') "
        "ORDER BY low_stock_count DESC, category ASC");
    stmt->bindInt64(1, tenant_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        InventoryCoverageMetric row;
        row.category = rs->getString("category");
        row.sku_count = rs->getInt64("sku_count");
        row.available_qty = rs->getInt64("available_qty");
        row.reserved_qty = rs->getInt64("reserved_qty");
        row.safety_stock = rs->getInt64("safety_stock");
        row.low_stock_count = rs->getInt64("low_stock_count");
        out.push_back(row);
    }
    return out;
}

sylar::db::PooledConnection EnterpriseRepository::acquire()
{
    return m_pool ? m_pool->acquire() : sylar::db::PooledConnection();
}

sylar::db::MigrationRunner EnterpriseRepository::buildMigrations()
{
    sylar::db::MigrationRunner runner;
    sylar::db::Migration m;
    m.version = 1;
    m.name = "enterprise_ops_initial_schema";
    m.statements = {
        "CREATE TABLE IF NOT EXISTS tenants(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL DEFAULT 0, code TEXT NOT NULL UNIQUE, name TEXT NOT NULL, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS users(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, username TEXT NOT NULL UNIQUE, display_name TEXT NOT NULL, email TEXT, password_salt TEXT NOT NULL, password_hash TEXT NOT NULL, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS roles(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, code TEXT NOT NULL, name TEXT NOT NULL, description TEXT, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(tenant_id, code))",
        "CREATE TABLE IF NOT EXISTS permissions(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, code TEXT NOT NULL, name TEXT NOT NULL, resource TEXT NOT NULL, action TEXT NOT NULL, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(tenant_id, code))",
        "CREATE TABLE IF NOT EXISTS user_roles(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, user_id INTEGER NOT NULL, role_id INTEGER NOT NULL, status TEXT NOT NULL DEFAULT 'ACTIVE', version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(user_id, role_id))",
        "CREATE TABLE IF NOT EXISTS role_permissions(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, role_id INTEGER NOT NULL, permission_id INTEGER NOT NULL, status TEXT NOT NULL DEFAULT 'ACTIVE', version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(role_id, permission_id))",
        "CREATE TABLE IF NOT EXISTS api_keys(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, user_id INTEGER NOT NULL, key_id TEXT NOT NULL UNIQUE, secret_hash TEXT NOT NULL, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS products(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, sku TEXT NOT NULL, name TEXT NOT NULL, category TEXT, unit_price REAL NOT NULL, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(tenant_id, sku))",
        "CREATE TABLE IF NOT EXISTS warehouses(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, code TEXT NOT NULL, name TEXT NOT NULL, region TEXT, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(tenant_id, code))",
        "CREATE TABLE IF NOT EXISTS inventory(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, product_id INTEGER NOT NULL, warehouse_id INTEGER NOT NULL, available_qty INTEGER NOT NULL, reserved_qty INTEGER NOT NULL DEFAULT 0, safety_stock INTEGER NOT NULL DEFAULT 0, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(product_id, warehouse_id))",
        "CREATE TABLE IF NOT EXISTS orders(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, order_no TEXT NOT NULL UNIQUE, customer_user_id INTEGER NOT NULL, customer_name TEXT NOT NULL, status TEXT NOT NULL, payment_status TEXT NOT NULL, total_amount REAL NOT NULL, risk_score INTEGER NOT NULL DEFAULT 0, risk_reason TEXT, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS order_items(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, order_id INTEGER NOT NULL, product_id INTEGER NOT NULL, warehouse_id INTEGER NOT NULL, sku TEXT NOT NULL, product_name TEXT NOT NULL, quantity INTEGER NOT NULL, unit_price REAL NOT NULL, line_amount REAL NOT NULL, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS risk_rules(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, code TEXT NOT NULL, name TEXT NOT NULL, field TEXT NOT NULL, op TEXT NOT NULL, threshold REAL NOT NULL, score INTEGER NOT NULL, status TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(tenant_id, code))",
        "CREATE TABLE IF NOT EXISTS audit_events(id INTEGER PRIMARY KEY AUTOINCREMENT, tenant_id INTEGER NOT NULL, user_id INTEGER NOT NULL, trace_id TEXT NOT NULL, actor TEXT, action TEXT NOT NULL, target_type TEXT NOT NULL, target_id TEXT, result TEXT NOT NULL, duration_ms INTEGER NOT NULL DEFAULT 0, detail TEXT, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL)",
        "CREATE INDEX IF NOT EXISTS idx_orders_tenant_status ON orders(tenant_id, status)",
        "CREATE INDEX IF NOT EXISTS idx_audit_tenant_created ON audit_events(tenant_id, created_at)",
        "CREATE INDEX IF NOT EXISTS idx_inventory_tenant_product ON inventory(tenant_id, product_id)"};
    runner.add(m);
    return runner;
}

bool EnterpriseRepository::seed(std::string *error)
{
    auto pooled = acquire();
    sylar::db::TransactionGuard tx(pooled.get());
    if (!tx.begin())
    {
        if (error)
        {
            *error = "begin seed transaction failed";
        }
        return false;
    }
    int64_t now = NowMs();
    auto tenant = pooled->prepare(
        "INSERT OR IGNORE INTO tenants(id, tenant_id, code, name, status, version, created_at, updated_at) "
        "VALUES(1, 1, 'acme', 'Acme Supply Chain', 'ACTIVE', 1, ?, ?)");
    tenant->bindInt64(1, now);
    tenant->bindInt64(2, now);
    if (tenant->execute() != 0 || !seedPermissions(pooled.get()) ||
        !seedUsersAndRoles(pooled.get()) || !seedCatalog(pooled.get()))
    {
        tx.rollback();
        if (error && error->empty())
        {
            *error = "seed data failed";
        }
        return false;
    }
    return tx.commit();
}

bool EnterpriseRepository::seedPermissions(sylar::db::Connection::ptr conn)
{
    struct P
    {
        const char *code;
        const char *name;
        const char *resource;
        const char *action;
    };
    std::vector<P> permissions = {
        {"tenant:read", "View tenants", "tenant", "read"},
        {"user:read", "View users", "user", "read"},
        {"user:write", "Write users", "user", "write"},
        {"role:read", "View roles", "role", "read"},
        {"role:write", "Write roles", "role", "write"},
        {"product:read", "View products", "product", "read"},
        {"product:write", "Write products", "product", "write"},
        {"inventory:read", "View inventory", "inventory", "read"},
        {"inventory:write", "Adjust inventory", "inventory", "write"},
        {"order:read", "View orders", "order", "read"},
        {"order:write", "Create orders", "order", "write"},
        {"order:review", "Review risk orders", "order", "review"},
        {"order:pay", "Mark payment", "order", "pay"},
        {"order:ship", "Ship orders", "order", "ship"},
        {"risk:read", "View risk rules", "risk", "read"},
        {"risk:write", "Write risk rules", "risk", "write"},
        {"audit:read", "View audit events", "audit", "read"},
        {"admin:read", "View admin health", "admin", "read"}};
    for (auto &p : permissions)
    {
        auto stmt = conn->prepare(
            "INSERT OR IGNORE INTO permissions(tenant_id, code, name, resource, action, status, version, created_at, updated_at) "
            "VALUES(1, ?, ?, ?, ?, 'ACTIVE', 1, ?, ?)");
        stmt->bindString(1, p.code);
        stmt->bindString(2, p.name);
        stmt->bindString(3, p.resource);
        stmt->bindString(4, p.action);
        stmt->bindInt64(5, NowMs());
        stmt->bindInt64(6, NowMs());
        if (stmt->execute() != 0)
        {
            return false;
        }
    }
    return true;
}

bool EnterpriseRepository::seedUsersAndRoles(sylar::db::Connection::ptr conn)
{
    struct R
    {
        const char *code;
        const char *name;
        std::vector<std::string> permissions;
    };
    std::vector<std::string> all = {
        "tenant:read", "user:read", "user:write", "role:read", "role:write",
        "product:read", "product:write", "inventory:read", "inventory:write",
        "order:read", "order:write", "order:review", "order:pay", "order:ship",
        "risk:read", "risk:write", "audit:read", "admin:read"};
    std::vector<R> roles = {
        {"admin", "Administrator", all},
        {"operator", "Operations", {"product:read", "inventory:read", "order:read", "order:write", "audit:read"}},
        {"reviewer", "Risk Reviewer", {"order:read", "order:review", "risk:read", "audit:read"}},
        {"warehouse", "Warehouse", {"inventory:read", "inventory:write", "order:read", "order:ship"}},
        {"finance", "Finance", {"order:read", "order:pay", "audit:read"}}};
    for (auto &r : roles)
    {
        auto role = conn->prepare(
            "INSERT OR IGNORE INTO roles(tenant_id, code, name, description, status, version, created_at, updated_at) "
            "VALUES(1, ?, ?, ?, 'ACTIVE', 1, ?, ?)");
        role->bindString(1, r.code);
        role->bindString(2, r.name);
        role->bindString(3, std::string(r.name) + " role");
        role->bindInt64(4, NowMs());
        role->bindInt64(5, NowMs());
        if (role->execute() != 0)
        {
            return false;
        }
        for (auto &permission : r.permissions)
        {
            auto rp = conn->prepare(
                "INSERT OR IGNORE INTO role_permissions(tenant_id, role_id, permission_id, created_at, updated_at) "
                "SELECT 1, r.id, p.id, ?, ? FROM roles r, permissions p "
                "WHERE r.tenant_id=1 AND p.tenant_id=1 AND r.code=? AND p.code=?");
            rp->bindInt64(1, NowMs());
            rp->bindInt64(2, NowMs());
            rp->bindString(3, r.code);
            rp->bindString(4, permission);
            if (rp->execute() != 0)
            {
                return false;
            }
        }
    }
    struct U
    {
        const char *username;
        const char *name;
        const char *role;
    };
    std::vector<U> users = {
        {"admin", "System Admin", "admin"},
        {"ops", "Order Operator", "operator"},
        {"reviewer", "Risk Reviewer", "reviewer"},
        {"warehouse", "Warehouse Clerk", "warehouse"},
        {"finance", "Finance Clerk", "finance"}};
    for (auto &u : users)
    {
        std::string salt = std::string(u.username) + "_salt";
        std::string hash = sylar::security::HashPassword("password", salt);
        auto user = conn->prepare(
            "INSERT OR IGNORE INTO users(tenant_id, username, display_name, email, password_salt, password_hash, status, version, created_at, updated_at) "
            "VALUES(1, ?, ?, ?, ?, ?, 'ACTIVE', 1, ?, ?)");
        user->bindString(1, u.username);
        user->bindString(2, u.name);
        user->bindString(3, std::string(u.username) + "@example.com");
        user->bindString(4, salt);
        user->bindString(5, hash);
        user->bindInt64(6, NowMs());
        user->bindInt64(7, NowMs());
        if (user->execute() != 0)
        {
            return false;
        }
        auto ur = conn->prepare(
            "INSERT OR IGNORE INTO user_roles(tenant_id, user_id, role_id, created_at, updated_at) "
            "SELECT 1, u.id, r.id, ?, ? FROM users u, roles r WHERE u.username=? AND r.code=?");
        ur->bindInt64(1, NowMs());
        ur->bindInt64(2, NowMs());
        ur->bindString(3, u.username);
        ur->bindString(4, u.role);
        if (ur->execute() != 0)
        {
            return false;
        }
    }
    return true;
}

bool EnterpriseRepository::seedCatalog(sylar::db::Connection::ptr conn)
{
    auto wh = conn->prepare(
        "INSERT OR IGNORE INTO warehouses(tenant_id, code, name, region, status, version, created_at, updated_at) "
        "VALUES(1, 'SHA-01', 'Shanghai Central Warehouse', 'CN-EAST', 'ACTIVE', 1, ?, ?)");
    wh->bindInt64(1, NowMs());
    wh->bindInt64(2, NowMs());
    if (wh->execute() != 0)
    {
        return false;
    }
    std::vector<models::Product> products = {
        {0, 1, "SKU-LAPTOP", "Enterprise Laptop", "hardware", 899.0, "ACTIVE", 1},
        {0, 1, "SKU-ROUTER", "Edge Router", "network", 299.0, "ACTIVE", 1},
        {0, 1, "SKU-SENSOR", "Cold Chain Sensor", "iot", 49.0, "ACTIVE", 1}};
    sylar::orm::Table::ptr product_table = models::ProductOrmTable();
    sylar::orm::Mapper mapper(product_table);
    for (auto &p : products)
    {
        if (scalarInt(conn, "SELECT count(*) FROM products WHERE tenant_id=1 AND sku=" + Q(p.sku)) == 0)
        {
            sylar::orm::Entity e(product_table);
            e.setInt64("tenant_id", p.tenant_id);
            e.setString("sku", p.sku);
            e.setString("name", p.name);
            e.setString("category", p.category);
            e.setDouble("unit_price", p.unit_price);
            e.setString("status", p.status);
            e.setInt64("version", 1);
            e.setInt64("created_at", NowMs());
            e.setInt64("updated_at", NowMs());
            if (mapper.insert(conn, e) != 0)
            {
                return false;
            }
        }
        auto inv = conn->prepare(
            "INSERT OR IGNORE INTO inventory(tenant_id, product_id, warehouse_id, available_qty, reserved_qty, safety_stock, status, version, created_at, updated_at) "
            "SELECT 1, p.id, w.id, ?, 0, ?, 'ACTIVE', 1, ?, ? FROM products p, warehouses w "
            "WHERE p.tenant_id=1 AND w.tenant_id=1 AND p.sku=? AND w.code='SHA-01'");
        inv->bindInt64(1, p.sku == "SKU-SENSOR" ? 30 : 100);
        inv->bindInt64(2, p.sku == "SKU-SENSOR" ? 20 : 10);
        inv->bindInt64(3, NowMs());
        inv->bindInt64(4, NowMs());
        inv->bindString(5, p.sku);
        if (inv->execute() != 0)
        {
            return false;
        }
    }
    auto risk = conn->prepare(
        "INSERT OR IGNORE INTO risk_rules(tenant_id, code, name, field, op, threshold, score, status, version, created_at, updated_at) "
        "VALUES(1, 'HIGH_AMOUNT', 'High amount manual review', 'total_amount', '>=', 1200, 90, 'ACTIVE', 1, ?, ?)");
    risk->bindInt64(1, NowMs());
    risk->bindInt64(2, NowMs());
    return risk->execute() == 0;
}

int64_t EnterpriseRepository::scalarInt(sylar::db::Connection::ptr conn,
                                        const std::string &sql)
{
    auto rs = conn->query(sql);
    if (rs && rs->next())
    {
        return rs->getInt64(0);
    }
    return 0;
}

std::vector<std::string> EnterpriseRepository::userRoles(sylar::db::Connection::ptr conn,
                                                         int64_t user_id)
{
    std::vector<std::string> out;
    auto stmt = conn->prepare(
        "SELECT r.code FROM roles r JOIN user_roles ur ON ur.role_id=r.id "
        "WHERE ur.user_id=? AND ur.status='ACTIVE' ORDER BY r.code");
    stmt->bindInt64(1, user_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        out.push_back(rs->getString("code"));
    }
    return out;
}

std::vector<std::string> EnterpriseRepository::rolePermissions(sylar::db::Connection::ptr conn,
                                                               int64_t role_id)
{
    std::vector<std::string> out;
    auto stmt = conn->prepare(
        "SELECT p.code FROM permissions p JOIN role_permissions rp ON rp.permission_id=p.id "
        "WHERE rp.role_id=? AND rp.status='ACTIVE' ORDER BY p.code");
    stmt->bindInt64(1, role_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        out.push_back(rs->getString("code"));
    }
    return out;
}

std::vector<std::string> EnterpriseRepository::userPermissions(sylar::db::Connection::ptr conn,
                                                               int64_t user_id)
{
    std::vector<std::string> out;
    auto stmt = conn->prepare(
        "SELECT DISTINCT p.code FROM permissions p "
        "JOIN role_permissions rp ON rp.permission_id=p.id "
        "JOIN user_roles ur ON ur.role_id=rp.role_id "
        "WHERE ur.user_id=? AND ur.status='ACTIVE' AND rp.status='ACTIVE' ORDER BY p.code");
    stmt->bindInt64(1, user_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        out.push_back(rs->getString("code"));
    }
    return out;
}

models::Order EnterpriseRepository::mapOrder(sylar::db::Connection::ptr conn,
                                             sylar::db::ResultSet::ptr rs,
                                             bool with_items)
{
    models::Order o;
    o.id = rs->getInt64("id");
    o.tenant_id = rs->getInt64("tenant_id");
    o.order_no = rs->getString("order_no");
    o.customer_user_id = rs->getInt64("customer_user_id");
    o.customer_name = rs->getString("customer_name");
    o.status = rs->getString("status");
    o.payment_status = rs->getString("payment_status");
    o.total_amount = rs->getDouble("total_amount");
    o.risk_score = (int)rs->getInt64("risk_score");
    o.risk_reason = rs->getString("risk_reason");
    o.version = (int)rs->getInt64("version");
    if (with_items)
    {
        o.items = orderItems(conn, o.id);
    }
    return o;
}

std::vector<models::OrderItem> EnterpriseRepository::orderItems(sylar::db::Connection::ptr conn,
                                                                int64_t order_id)
{
    std::vector<models::OrderItem> out;
    auto stmt = conn->prepare(
        "SELECT id, tenant_id, order_id, product_id, warehouse_id, sku, product_name, "
        "quantity, unit_price, line_amount, status FROM order_items WHERE order_id=? ORDER BY id ASC");
    stmt->bindInt64(1, order_id);
    auto rs = stmt->query();
    while (rs && rs->next())
    {
        models::OrderItem i;
        i.id = rs->getInt64("id");
        i.tenant_id = rs->getInt64("tenant_id");
        i.order_id = rs->getInt64("order_id");
        i.product_id = rs->getInt64("product_id");
        i.warehouse_id = rs->getInt64("warehouse_id");
        i.sku = rs->getString("sku");
        i.product_name = rs->getString("product_name");
        i.quantity = rs->getInt64("quantity");
        i.unit_price = rs->getDouble("unit_price");
        i.line_amount = rs->getDouble("line_amount");
        i.status = rs->getString("status");
        out.push_back(i);
    }
    return out;
}

std::vector<OrderLineInput> EnterpriseRepository::orderLineInputs(const std::vector<models::OrderItem> &items)
{
    std::vector<OrderLineInput> out;
    for (auto &i : items)
    {
        OrderLineInput line;
        line.sku = i.sku;
        auto pooled = acquire();
        auto rs = pooled->query("SELECT code FROM warehouses WHERE id=" + std::to_string(i.warehouse_id));
        line.warehouse_code = rs && rs->next() ? rs->getString("code") : "";
        line.quantity = i.quantity;
        out.push_back(line);
    }
    return out;
}

} // namespace repositories
} // namespace enterprise_ops
