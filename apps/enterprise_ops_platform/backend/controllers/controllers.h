#ifndef ENTERPRISE_OPS_CONTROLLERS_CONTROLLERS_H
#define ENTERPRISE_OPS_CONTROLLERS_CONTROLLERS_H

#include "../bootstrap/application.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterAuthRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterDashboardRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterAnalyticsRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterTenantRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterUserRoleRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterPermissionRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterProductRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterInventoryRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterOrderRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterRiskRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterAuditRoutes(bootstrap::EnterpriseOpsApplication &app);
void RegisterReportRoutes(bootstrap::EnterpriseOpsApplication &app);

} // namespace controllers
} // namespace enterprise_ops

#endif
