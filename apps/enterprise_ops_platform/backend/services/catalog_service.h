#ifndef ENTERPRISE_OPS_SERVICES_CATALOG_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_CATALOG_SERVICE_H

#include "audit_logger.h"

namespace enterprise_ops
{
namespace services
{

class CatalogService
{
public:
    typedef std::shared_ptr<CatalogService> ptr;

    CatalogService(repositories::EnterpriseRepository::ptr repo,
                   AuditLogger::ptr audit);

    std::vector<models::Product> listProducts(int64_t tenant_id,
                                              const repositories::ListOptions &options);
    models::Product createProduct(sylar::netservice::Context::ptr ctx,
                                  const models::Product &product);
    std::vector<models::Warehouse> listWarehouses(int64_t tenant_id);

private:
    repositories::EnterpriseRepository::ptr m_repo;
    AuditLogger::ptr m_audit;
};

} // namespace services
} // namespace enterprise_ops

#endif
