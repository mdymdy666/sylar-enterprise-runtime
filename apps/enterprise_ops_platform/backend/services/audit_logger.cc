#include "audit_logger.h"
#include "security/security.h"

namespace enterprise_ops
{
namespace services
{

AuditLogger::AuditLogger(repositories::EnterpriseRepository::ptr repo)
    : m_repo(repo)
{
}

void AuditLogger::record(sylar::netservice::Context::ptr ctx,
                         const std::string &action,
                         const std::string &target_type,
                         const std::string &target_id,
                         const std::string &result,
                         const std::string &detail,
                         uint64_t duration_ms)
{
    sylar::security::Principal principal;
    sylar::security::SecurityMiddleware::GetPrincipal(ctx, principal);

    sylar::audit::AuditEvent event;
    event.timestamp_ms = sylar::GetCurrentMS();
    event.trace_id = ctx ? ctx->getTraceId() : "";
    event.tenant_id = principal.tenant_id ? principal.tenant_id : 1;
    event.user_id = principal.user_id;
    event.actor = principal.subject;
    event.channel = "enterprise_ops";
    event.action = action;
    event.target_type = target_type;
    event.target_id = target_id;
    event.result = result;
    event.duration_ms = duration_ms;
    event.detail = detail;
    sylar::audit::AuditMgr::GetInstance()->append(event);
    if (m_repo)
    {
        m_repo->appendAudit(event);
    }
}

} // namespace services
} // namespace enterprise_ops
