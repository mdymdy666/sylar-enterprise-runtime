#include "risk_service.h"
#include "../dto/json_utils.h"

namespace enterprise_ops
{
namespace services
{

RiskService::RiskService(repositories::EnterpriseRepository::ptr repo)
    : m_repo(repo),
      m_registry(new sylar::rpc::RpcServiceRegistry)
{
    registerRpcHandlers();
}

void RiskService::registerRpcHandlers()
{
    m_registry->registerHandler(
        "risk", "evaluate",
        std::bind(&RiskService::evaluateRpc, this,
                  std::placeholders::_1, std::placeholders::_2));
}

RiskDecision RiskService::evaluate(int64_t tenant_id, double total_amount,
                                   const std::vector<repositories::OrderLineInput> &items)
{
    dto::Json payload;
    payload["tenant_id"] = tenant_id;
    payload["total_amount"] = total_amount;
    payload["line_count"] = items.size();
    payload["max_quantity"] = 0;
    for (auto &item : items)
    {
        if (item.quantity > payload["max_quantity"].get<int64_t>())
        {
            payload["max_quantity"] = item.quantity;
        }
    }
    sylar::rpc::RpcRequest request;
    request.sequence = sylar::GetCurrentUS();
    request.service = "risk";
    request.method = "evaluate";
    request.payload = payload.dump();
    sylar::rpc::RpcContext ctx;
    ctx.setAttribute("tenant_id", std::to_string(tenant_id));
    sylar::rpc::RpcResponse response = m_registry->dispatch(request, ctx);
    RiskDecision decision;
    if (!response.ok())
    {
        decision.score = 100;
        decision.requires_review = true;
        decision.reason = response.error_message;
        return decision;
    }
    dto::Json out = dto::Json::parse(response.payload);
    decision.score = out.value("score", 0);
    decision.requires_review = out.value("requires_review", false);
    decision.reason = out.value("reason", "");
    return decision;
}

sylar::rpc::RpcResponse RiskService::evaluateRpc(const sylar::rpc::RpcRequest &request,
                                                 sylar::rpc::RpcContext &ctx)
{
    (void)ctx;
    try
    {
        dto::Json in = dto::Json::parse(request.payload);
        int64_t tenant_id = in.value("tenant_id", 1);
        double total = in.value("total_amount", 0.0);
        int64_t max_quantity = in.value("max_quantity", 0);
        int score = 0;
        std::string reason;
        auto rules = m_repo->listRiskRules(tenant_id);
        for (auto &rule : rules)
        {
            if (rule.status != "ACTIVE")
            {
                continue;
            }
            bool hit = false;
            if (rule.field == "total_amount" && rule.op == ">=")
            {
                hit = total >= rule.threshold;
            }
            if (rule.field == "max_quantity" && rule.op == ">=")
            {
                hit = max_quantity >= (int64_t)rule.threshold;
            }
            if (hit)
            {
                score += rule.score;
                if (!reason.empty())
                {
                    reason += "; ";
                }
                reason += rule.code;
            }
        }
        dto::Json out;
        out["score"] = score;
        out["requires_review"] = score >= 80;
        out["reason"] = reason;
        return sylar::rpc::RpcResponse::Success(request.sequence, out.dump());
    }
    catch (std::exception &e)
    {
        return sylar::rpc::RpcResponse::Error(
            request.sequence, sylar::rpc::RpcError::BAD_REQUEST, e.what());
    }
}

} // namespace services
} // namespace enterprise_ops
