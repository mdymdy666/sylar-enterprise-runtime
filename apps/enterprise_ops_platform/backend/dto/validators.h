#ifndef ENTERPRISE_OPS_DTO_VALIDATORS_H
#define ENTERPRISE_OPS_DTO_VALIDATORS_H

#include "../models/entities.h"
#include "../repositories/enterprise_repository.h"

#include <string>
#include <vector>

namespace enterprise_ops
{
namespace dto
{

struct ValidationResult
{
    bool ok = true;
    std::vector<std::string> errors;

    void add(const std::string &message);
    std::string message() const;
};

ValidationResult ValidateUserCreate(const models::User &user,
                                    const std::string &password,
                                    const std::vector<std::string> &roles);
ValidationResult ValidateProductCreate(const models::Product &product);
ValidationResult ValidateRiskRuleCreate(const models::RiskRule &rule);
ValidationResult ValidateOrderCreate(const repositories::CreateOrderInput &input);
ValidationResult ValidateInventoryAdjust(const std::string &sku,
                                         const std::string &warehouse_code,
                                         int64_t delta);

} // namespace dto
} // namespace enterprise_ops

#endif
