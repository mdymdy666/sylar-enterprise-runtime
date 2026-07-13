#ifndef ENTERPRISE_OPS_SERVICES_REPORT_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_REPORT_SERVICE_H

#include "dashboard_service.h"

namespace enterprise_ops
{
namespace services
{

class ReportService
{
public:
    typedef std::shared_ptr<ReportService> ptr;

    explicit ReportService(repositories::EnterpriseRepository::ptr repo);

    std::string ordersCsv(int64_t tenant_id);
    std::string inventoryCsv(int64_t tenant_id);
    std::string auditCsv(int64_t tenant_id);

private:
    std::string csvEscape(const std::string &value) const;
    repositories::EnterpriseRepository::ptr m_repo;
};

} // namespace services
} // namespace enterprise_ops

#endif
