#include "permission_service.h"

#include "util.h"

namespace enterprise_ops
{
namespace services
{

PermissionService::PermissionService(repositories::EnterpriseRepository::ptr repo,
                                     AuditLogger::ptr audit)
    : m_repo(repo),
      m_audit(audit)
{
}

std::vector<models::Permission> PermissionService::listPermissions(int64_t tenant_id)
{
    return m_repo->listPermissions(tenant_id);
}

std::vector<repositories::UserRoleAssignment> PermissionService::listUserRoles(int64_t tenant_id,
                                                                               int64_t user_id)
{
    return m_repo->listUserRoles(tenant_id, user_id);
}

std::vector<repositories::RolePermissionAssignment> PermissionService::listRolePermissions(int64_t tenant_id,
                                                                                           int64_t role_id)
{
    return m_repo->listRolePermissions(tenant_id, role_id);
}

std::vector<repositories::PermissionMatrixRow> PermissionService::matrix(int64_t tenant_id)
{
    return m_repo->permissionMatrix(tenant_id);
}

bool PermissionService::assignRole(sylar::netservice::Context::ptr ctx,
                                   int64_t tenant_id,
                                   int64_t user_id,
                                   const std::string &role_code,
                                   std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->assignRoleToUser(tenant_id, user_id, role_code, error);
    audit(ctx, "permission.assign_role", "user",
          std::to_string(user_id), ok,
          ok ? "assigned role " + role_code
             : "assign role failed: " + (error ? *error : ""),
          begin);
    return ok;
}

bool PermissionService::revokeRole(sylar::netservice::Context::ptr ctx,
                                   int64_t tenant_id,
                                   int64_t user_id,
                                   const std::string &role_code,
                                   std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->revokeRoleFromUser(tenant_id, user_id, role_code, error);
    audit(ctx, "permission.revoke_role", "user",
          std::to_string(user_id), ok,
          ok ? "revoked role " + role_code
             : "revoke role failed: " + (error ? *error : ""),
          begin);
    return ok;
}

bool PermissionService::grantPermission(sylar::netservice::Context::ptr ctx,
                                        int64_t tenant_id,
                                        const std::string &role_code,
                                        const std::string &permission_code,
                                        std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->grantPermissionToRole(tenant_id, role_code, permission_code, error);
    audit(ctx, "permission.grant", "role", role_code, ok,
          ok ? "granted " + permission_code
             : "grant permission failed: " + (error ? *error : ""),
          begin);
    return ok;
}

bool PermissionService::revokePermission(sylar::netservice::Context::ptr ctx,
                                         int64_t tenant_id,
                                         const std::string &role_code,
                                         const std::string &permission_code,
                                         std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->revokePermissionFromRole(tenant_id, role_code, permission_code, error);
    audit(ctx, "permission.revoke", "role", role_code, ok,
          ok ? "revoked " + permission_code
             : "revoke permission failed: " + (error ? *error : ""),
          begin);
    return ok;
}

void PermissionService::audit(sylar::netservice::Context::ptr ctx,
                              const std::string &action,
                              const std::string &target_type,
                              const std::string &target_id,
                              bool ok,
                              const std::string &detail,
                              uint64_t begin_ms)
{
    if (!m_audit)
    {
        return;
    }
    m_audit->record(ctx, action, target_type, target_id,
                    ok ? "OK" : "ERROR", detail,
                    sylar::GetCurrentMS() - begin_ms);
}

} // namespace services
} // namespace enterprise_ops
