#ifndef ENTERPRISE_OPS_SERVICES_RISK_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_RISK_SERVICE_H

#include "../repositories/enterprise_repository.h"
#include "rpc/rpc.h"

namespace enterprise_ops
{
namespace services
{

struct RiskDecision
{
    int score = 0;
    bool requires_review = false;
    std::string reason;
};

class RiskService
{
public:
    typedef std::shared_ptr<RiskService> ptr;

    explicit RiskService(repositories::EnterpriseRepository::ptr repo);

    void registerRpcHandlers();
    RiskDecision evaluate(int64_t tenant_id, double total_amount,
                          const std::vector<repositories::OrderLineInput> &items);
    sylar::rpc::RpcServiceRegistry::ptr registry() const { return m_registry; }

private:
    sylar::rpc::RpcResponse evaluateRpc(const sylar::rpc::RpcRequest &request,
                                        sylar::rpc::RpcContext &ctx);

private:
    repositories::EnterpriseRepository::ptr m_repo;
    sylar::rpc::RpcServiceRegistry::ptr m_registry;
};

} // namespace services
} // namespace enterprise_ops

#endif
