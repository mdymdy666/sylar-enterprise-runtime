#include "inventory_service.h"

namespace enterprise_ops
{
namespace services
{

InventoryService::InventoryService(repositories::EnterpriseRepository::ptr repo,
                                   AuditLogger::ptr audit)
    : m_repo(repo),
      m_audit(audit)
{
}

std::vector<models::Inventory> InventoryService::list(int64_t tenant_id,
                                                      const repositories::ListOptions &options)
{
    return m_repo->listInventory(tenant_id, options);
}

bool InventoryService::adjust(sylar::netservice::Context::ptr ctx,
                              int64_t tenant_id,
                              const std::string &sku,
                              const std::string &warehouse,
                              int64_t delta,
                              const std::string &reason,
                              std::string *error)
{
    uint64_t begin = sylar::GetCurrentMS();
    bool ok = m_repo->adjustInventory(tenant_id, sku, warehouse, delta,
                                      reason, error);
    if (m_audit)
    {
        m_audit->record(ctx, "inventory.adjust", "inventory",
                        sku + "@" + warehouse, ok ? "OK" : "ERROR",
                        ok ? reason : (error ? *error : "failed"),
                        sylar::GetCurrentMS() - begin);
    }
    return ok;
}

} // namespace services
} // namespace enterprise_ops
