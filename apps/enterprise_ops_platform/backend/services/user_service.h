#ifndef ENTERPRISE_OPS_SERVICES_USER_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_USER_SERVICE_H

#include "audit_logger.h"

namespace enterprise_ops
{
namespace services
{

class UserService
{
public:
    typedef std::shared_ptr<UserService> ptr;

    UserService(repositories::EnterpriseRepository::ptr repo,
                AuditLogger::ptr audit);

    std::vector<models::User> listUsers(int64_t tenant_id,
                                        const repositories::ListOptions &options);
    models::User createUser(sylar::netservice::Context::ptr ctx,
                            const models::User &user,
                            const std::vector<std::string> &roles);
    std::vector<models::Role> listRoles(int64_t tenant_id);
    models::Role createRole(sylar::netservice::Context::ptr ctx,
                            const models::Role &role,
                            const std::vector<std::string> &permissions);
    std::vector<models::Permission> listPermissions(int64_t tenant_id);

private:
    repositories::EnterpriseRepository::ptr m_repo;
    AuditLogger::ptr m_audit;
};

} // namespace services
} // namespace enterprise_ops

#endif
