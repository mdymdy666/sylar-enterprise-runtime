#ifndef ENTERPRISE_OPS_CONTROLLERS_CONTROLLER_UTILS_H
#define ENTERPRISE_OPS_CONTROLLERS_CONTROLLER_UTILS_H

#include "../dto/json_utils.h"
#include "../repositories/enterprise_repository.h"

namespace enterprise_ops
{
namespace controllers
{

int64_t CurrentTenant(sylar::netservice::Context::ptr ctx);
int64_t CurrentUserId(sylar::netservice::Context::ptr ctx);
bool RequirePermission(sylar::netservice::Context::ptr ctx,
                       const std::string &permission);
std::string BearerToken(sylar::netservice::Context::ptr ctx);
void WriteError(sylar::netservice::Context::ptr ctx,
                sylar::http::HttpStatus status,
                const std::string &code,
                const std::string &message);
repositories::ListOptions ListOptionsFromContext(sylar::netservice::Context::ptr ctx);

} // namespace controllers
} // namespace enterprise_ops

#endif
