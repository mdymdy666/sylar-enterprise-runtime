#include "validators.h"

#include <sstream>

namespace enterprise_ops
{
namespace dto
{

namespace
{

static bool IsCodeChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':' ||
           c == '.';
}

static bool IsCode(const std::string &value)
{
    if (value.empty())
    {
        return false;
    }
    for (char c : value)
    {
        if (!IsCodeChar(c))
        {
            return false;
        }
    }
    return true;
}

} // namespace

void ValidationResult::add(const std::string &message)
{
    ok = false;
    errors.push_back(message);
}

std::string ValidationResult::message() const
{
    std::stringstream ss;
    for (size_t i = 0; i < errors.size(); ++i)
    {
        if (i)
        {
            ss << "; ";
        }
        ss << errors[i];
    }
    return ss.str();
}

ValidationResult ValidateUserCreate(const models::User &user,
                                    const std::string &password,
                                    const std::vector<std::string> &roles)
{
    ValidationResult result;
    if (!IsCode(user.username))
    {
        result.add("username must contain only letters, numbers, dot, dash or underscore");
    }
    if (user.display_name.empty())
    {
        result.add("display_name is required");
    }
    if (password.size() < 6)
    {
        result.add("password must be at least 6 characters");
    }
    if (roles.empty())
    {
        result.add("at least one role is required");
    }
    for (auto &role : roles)
    {
        if (!IsCode(role))
        {
            result.add("invalid role code: " + role);
        }
    }
    return result;
}

ValidationResult ValidateProductCreate(const models::Product &product)
{
    ValidationResult result;
    if (!IsCode(product.sku))
    {
        result.add("sku is required and must be code-like");
    }
    if (product.name.empty())
    {
        result.add("product name is required");
    }
    if (product.unit_price < 0)
    {
        result.add("unit_price must be non-negative");
    }
    return result;
}

ValidationResult ValidateRiskRuleCreate(const models::RiskRule &rule)
{
    ValidationResult result;
    if (!IsCode(rule.code))
    {
        result.add("risk rule code is required and must be code-like");
    }
    if (rule.field != "total_amount" && rule.field != "max_quantity")
    {
        result.add("risk rule field must be total_amount or max_quantity");
    }
    if (rule.op != ">=")
    {
        result.add("only >= operator is supported");
    }
    if (rule.threshold < 0)
    {
        result.add("threshold must be non-negative");
    }
    if (rule.score <= 0)
    {
        result.add("score must be positive");
    }
    return result;
}

ValidationResult ValidateOrderCreate(const repositories::CreateOrderInput &input)
{
    ValidationResult result;
    if (input.customer_name.empty())
    {
        result.add("customer_name is required");
    }
    if (input.items.empty())
    {
        result.add("order must contain at least one item");
    }
    for (auto &line : input.items)
    {
        if (!IsCode(line.sku))
        {
            result.add("invalid sku: " + line.sku);
        }
        if (!IsCode(line.warehouse_code))
        {
            result.add("invalid warehouse_code: " + line.warehouse_code);
        }
        if (line.quantity <= 0)
        {
            result.add("quantity must be positive for " + line.sku);
        }
    }
    return result;
}

ValidationResult ValidateInventoryAdjust(const std::string &sku,
                                         const std::string &warehouse_code,
                                         int64_t delta)
{
    ValidationResult result;
    if (!IsCode(sku))
    {
        result.add("sku is required and must be code-like");
    }
    if (!IsCode(warehouse_code))
    {
        result.add("warehouse_code is required and must be code-like");
    }
    if (delta == 0)
    {
        result.add("delta must not be zero");
    }
    return result;
}

} // namespace dto
} // namespace enterprise_ops
