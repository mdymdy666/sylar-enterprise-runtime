#include "catalog_service.h"

namespace enterprise_ops
{
namespace services
{

CatalogService::CatalogService(repositories::EnterpriseRepository::ptr repo,
                               AuditLogger::ptr audit)
    : m_repo(repo),
      m_audit(audit)
{
}

std::vector<models::Product> CatalogService::listProducts(
    int64_t tenant_id, const repositories::ListOptions &options)
{
    return m_repo->listProducts(tenant_id, options);
}

models::Product CatalogService::createProduct(sylar::netservice::Context::ptr ctx,
                                              const models::Product &product)
{
    uint64_t begin = sylar::GetCurrentMS();
    models::Product created = m_repo->createProduct(product);
    if (m_audit)
    {
        m_audit->record(ctx, "product.create", "product",
                        created.id ? std::to_string(created.id) : product.sku,
                        created.id ? "OK" : "ERROR",
                        created.id ? "created" : "create product failed",
                        sylar::GetCurrentMS() - begin);
    }
    return created;
}

std::vector<models::Warehouse> CatalogService::listWarehouses(int64_t tenant_id)
{
    return m_repo->listWarehouses(tenant_id);
}

} // namespace services
} // namespace enterprise_ops
