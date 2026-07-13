#ifndef ENTERPRISE_OPS_SERVICES_ANALYTICS_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_ANALYTICS_SERVICE_H

#include "../repositories/enterprise_repository.h"
#include "../dto/json_utils.h"

namespace enterprise_ops
{
namespace services
{

class AnalyticsService
{
public:
    typedef std::shared_ptr<AnalyticsService> ptr;

    explicit AnalyticsService(repositories::EnterpriseRepository::ptr repo);

    dto::Json summary(int64_t tenant_id);
    dto::Json orderStatus(int64_t tenant_id);
    dto::Json riskProducts(int64_t tenant_id, int limit);
    dto::Json inventoryCoverage(int64_t tenant_id);

private:
    dto::Json statusMetric(const repositories::OrderStatusMetric &row);
    dto::Json riskProductMetric(const repositories::RiskProductMetric &row);
    dto::Json coverageMetric(const repositories::InventoryCoverageMetric &row);

private:
    repositories::EnterpriseRepository::ptr m_repo;
};

} // namespace services
} // namespace enterprise_ops

#endif
