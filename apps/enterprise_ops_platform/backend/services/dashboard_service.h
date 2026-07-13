#ifndef ENTERPRISE_OPS_SERVICES_DASHBOARD_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_DASHBOARD_SERVICE_H

#include "../dto/json_utils.h"
#include "catalog_service.h"

namespace enterprise_ops
{
namespace services
{

class DashboardService
{
public:
    typedef std::shared_ptr<DashboardService> ptr;

    explicit DashboardService(repositories::EnterpriseRepository::ptr repo);

    dto::Json summary(int64_t tenant_id);

private:
    repositories::EnterpriseRepository::ptr m_repo;
};

} // namespace services
} // namespace enterprise_ops

#endif
