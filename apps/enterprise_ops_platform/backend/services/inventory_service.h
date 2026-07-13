#ifndef ENTERPRISE_OPS_SERVICES_INVENTORY_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_INVENTORY_SERVICE_H

#include "audit_logger.h"

namespace enterprise_ops
{
namespace services
{

class InventoryService
{
public:
    typedef std::shared_ptr<InventoryService> ptr;

    InventoryService(repositories::EnterpriseRepository::ptr repo,
                     AuditLogger::ptr audit);

    std::vector<models::Inventory> list(int64_t tenant_id,
                                        const repositories::ListOptions &options);
    bool adjust(sylar::netservice::Context::ptr ctx,
                int64_t tenant_id,
                const std::string &sku,
                const std::string &warehouse,
                int64_t delta,
                const std::string &reason,
                std::string *error);

private:
    repositories::EnterpriseRepository::ptr m_repo;
    AuditLogger::ptr m_audit;
};

} // namespace services
} // namespace enterprise_ops

#endif
