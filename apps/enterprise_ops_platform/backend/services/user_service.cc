#include "user_service.h"
#include "security/security.h"

namespace enterprise_ops
{
namespace services
{

UserService::UserService(repositories::EnterpriseRepository::ptr repo,
                         AuditLogger::ptr audit)
    : m_repo(repo),
      m_audit(audit)
{
}

std::vector<models::User> UserService::listUsers(int64_t tenant_id,
                                                 const repositories::ListOptions &options)
{
    return m_repo->listUsers(tenant_id, options);
}

models::User UserService::createUser(sylar::netservice::Context::ptr ctx,
                                     const models::User &user,
                                     const std::vector<std::string> &roles)
{
    uint64_t begin = sylar::GetCurrentMS();
    models::User created = m_repo->createUser(user, roles);
    if (m_audit)
    {
        m_audit->record(ctx, "user.create", "user",
                        created.id ? std::to_string(created.id) : user.username,
                        created.id ? "OK" : "ERROR",
                        created.id ? "created" : "create user failed",
                        sylar::GetCurrentMS() - begin);
    }
    return created;
}

std::vector<models::Role> UserService::listRoles(int64_t tenant_id)
{
    return m_repo->listRoles(tenant_id);
}

models::Role UserService::createRole(sylar::netservice::Context::ptr ctx,
                                     const models::Role &role,
                                     const std::vector<std::string> &permissions)
{
    uint64_t begin = sylar::GetCurrentMS();
    models::Role created = m_repo->createRole(role, permissions);
    if (m_audit)
    {
        m_audit->record(ctx, "role.create", "role",
                        created.id ? std::to_string(created.id) : role.code,
                        created.id ? "OK" : "ERROR",
                        created.id ? "created" : "create role failed",
                        sylar::GetCurrentMS() - begin);
    }
    return created;
}

std::vector<models::Permission> UserService::listPermissions(int64_t tenant_id)
{
    return m_repo->listPermissions(tenant_id);
}

} // namespace services
} // namespace enterprise_ops
