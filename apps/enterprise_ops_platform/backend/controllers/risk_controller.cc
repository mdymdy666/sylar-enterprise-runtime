#include "controllers.h"
#include "controller_utils.h"
#include "../dto/validators.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterRiskRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();
    router->addGet("/api/risk/rules", [&ctx](sylar::netservice::Context::ptr c) {
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", dto::Array(ctx.repo->listRiskRules(CurrentTenant(c)))}}));
        return 0;
    });
    router->addPost("/api/risk/rules", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "risk:write"))
        {
            return 0;
        }
        dto::Json body;
        std::string parse_error;
        if (!dto::ParseBody(c, body, &parse_error))
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST, "BAD_JSON", parse_error);
            return 0;
        }
        uint64_t begin = sylar::GetCurrentMS();
        models::RiskRule rule;
        rule.tenant_id = CurrentTenant(c);
        rule.code = body.value("code", "");
        rule.name = body.value("name", rule.code);
        rule.field = body.value("field", "total_amount");
        rule.op = body.value("op", ">=");
        rule.threshold = body.value("threshold", 0.0);
        rule.score = body.value("score", 80);
        auto validation = dto::ValidateRiskRuleCreate(rule);
        if (!validation.ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "VALIDATION_FAILED", validation.message());
            return 0;
        }
        auto created = ctx.repo->createRiskRule(rule);
        ctx.audit->record(c, "risk_rule.create", "risk_rule",
                          created.id ? std::to_string(created.id) : rule.code,
                          created.id ? "OK" : "ERROR",
                          created.id ? "created" : "create risk rule failed",
                          sylar::GetCurrentMS() - begin);
        if (!created.id)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "CREATE_RISK_RULE_FAILED", "create risk rule failed");
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::CREATED,
                       dto::Success(dto::ToJson(created)));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
