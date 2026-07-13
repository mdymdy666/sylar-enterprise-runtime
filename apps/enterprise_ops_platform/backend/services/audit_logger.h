#ifndef ENTERPRISE_OPS_SERVICES_AUDIT_LOGGER_H
#define ENTERPRISE_OPS_SERVICES_AUDIT_LOGGER_H

#include "../repositories/enterprise_repository.h"
#include "audit/audit.h"
#include "netservice/netservice.h"

namespace enterprise_ops
{
namespace services
{

class AuditLogger
{
public:
    typedef std::shared_ptr<AuditLogger> ptr;

    explicit AuditLogger(repositories::EnterpriseRepository::ptr repo);

    void record(sylar::netservice::Context::ptr ctx,
                const std::string &action,
                const std::string &target_type,
                const std::string &target_id,
                const std::string &result,
                const std::string &detail,
                uint64_t duration_ms);

private:
    repositories::EnterpriseRepository::ptr m_repo;
};

} // namespace services
} // namespace enterprise_ops

#endif
