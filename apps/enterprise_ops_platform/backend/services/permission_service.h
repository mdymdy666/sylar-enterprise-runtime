#ifndef ENTERPRISE_OPS_SERVICES_PERMISSION_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_PERMISSION_SERVICE_H

#include "audit_logger.h"

namespace enterprise_ops
{
namespace services
{

class PermissionService
{
public:
    typedef std::shared_ptr<PermissionService> ptr;

    PermissionService(repositories::EnterpriseRepository::ptr repo,
                      AuditLogger::ptr audit);

    std::vector<models::Permission> listPermissions(int64_t tenant_id);
    std::vector<repositories::UserRoleAssignment> listUserRoles(int64_t tenant_id,
                                                                int64_t user_id);
    std::vector<repositories::RolePermissionAssignment> listRolePermissions(int64_t tenant_id,
                                                                            int64_t role_id);
    std::vector<repositories::PermissionMatrixRow> matrix(int64_t tenant_id);
    bool assignRole(sylar::netservice::Context::ptr ctx,
                    int64_t tenant_id,
                    int64_t user_id,
                    const std::string &role_code,
                    std::string *error = nullptr);
    bool revokeRole(sylar::netservice::Context::ptr ctx,
                    int64_t tenant_id,
                    int64_t user_id,
                    const std::string &role_code,
                    std::string *error = nullptr);
    bool grantPermission(sylar::netservice::Context::ptr ctx,
                         int64_t tenant_id,
                         const std::string &role_code,
                         const std::string &permission_code,
                         std::string *error = nullptr);
    bool revokePermission(sylar::netservice::Context::ptr ctx,
                          int64_t tenant_id,
                          const std::string &role_code,
                          const std::string &permission_code,
                          std::string *error = nullptr);

private:
    void audit(sylar::netservice::Context::ptr ctx,
               const std::string &action,
               const std::string &target_type,
               const std::string &target_id,
               bool ok,
               const std::string &detail,
               uint64_t begin_ms);

private:
    repositories::EnterpriseRepository::ptr m_repo;
    AuditLogger::ptr m_audit;
};

} // namespace services
} // namespace enterprise_ops

#endif
