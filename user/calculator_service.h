#ifndef SYLAR_USER_CALCULATOR_SERVICE_H
#define SYLAR_USER_CALCULATOR_SERVICE_H

#include "../sylar/rpc/rpc.h"

#include <sstream>
#include <string>

namespace sylar_user
{

class CalculatorService : public sylar::rpc::RpcService
{
public:
    typedef std::shared_ptr<CalculatorService> ptr;

    bool registerTo(sylar::rpc::RpcServiceRegistry &registry) override
    {
        bool ok = true;
        ok = registry.registerHandler(
                 "calculator", "add",
                 [](const sylar::rpc::RpcRequest &request,
                    sylar::rpc::RpcContext &ctx) {
                     (void)ctx;
                     int lhs = 0;
                     int rhs = 0;
                     if (!parsePair(request.payload, lhs, rhs))
                     {
                         return sylar::rpc::RpcResponse::Error(
                             request.sequence, sylar::rpc::RpcError::BAD_REQUEST,
                             "expected payload: <int> <int>");
                     }
                     return sylar::rpc::RpcResponse::Success(
                         request.sequence, std::to_string(lhs + rhs));
                 }) &&
             ok;
        ok = registry.registerHandler(
                 "calculator", "sub",
                 [](const sylar::rpc::RpcRequest &request,
                    sylar::rpc::RpcContext &ctx) {
                     (void)ctx;
                     int lhs = 0;
                     int rhs = 0;
                     if (!parsePair(request.payload, lhs, rhs))
                     {
                         return sylar::rpc::RpcResponse::Error(
                             request.sequence, sylar::rpc::RpcError::BAD_REQUEST,
                             "expected payload: <int> <int>");
                     }
                     return sylar::rpc::RpcResponse::Success(
                         request.sequence, std::to_string(lhs - rhs));
                 }) &&
             ok;
        return ok;
    }

private:
    static bool parsePair(const std::string &payload, int &lhs, int &rhs)
    {
        std::stringstream ss(payload);
        ss >> lhs >> rhs;
        return !ss.fail();
    }
};

} // namespace sylar_user

#endif
