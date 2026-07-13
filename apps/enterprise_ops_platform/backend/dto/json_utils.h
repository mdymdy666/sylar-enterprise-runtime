#ifndef ENTERPRISE_OPS_DTO_JSON_UTILS_H
#define ENTERPRISE_OPS_DTO_JSON_UTILS_H

#include "../models/entities.h"
#include "db/pool.h"
#include "json.hpp"
#include "netservice/netservice.h"
#include "security/security.h"

#include <string>
#include <vector>

namespace enterprise_ops
{
namespace dto
{

using Json = nlohmann::json;

Json Success(const Json &data = Json::object());
Json Error(const std::string &code, const std::string &message,
           const std::string &trace_id = "");
bool ParseBody(sylar::netservice::Context::ptr ctx, Json &out,
               std::string *error = nullptr);
void WriteJson(sylar::netservice::Context::ptr ctx,
               sylar::http::HttpStatus status,
               const Json &body);
sylar::db::PageRequest PageFromContext(sylar::netservice::Context::ptr ctx);
int64_t IntParam(sylar::netservice::Context::ptr ctx,
                 const std::string &name,
                 int64_t def = 0);
std::string StringParam(sylar::netservice::Context::ptr ctx,
                        const std::string &name,
                        const std::string &def = "");

Json ToJson(const models::Tenant &v);
Json ToJson(const models::User &v, bool include_security = false);
Json ToJson(const models::Role &v);
Json ToJson(const models::Permission &v);
Json ToJson(const models::Product &v);
Json ToJson(const models::Warehouse &v);
Json ToJson(const models::Inventory &v);
Json ToJson(const models::OrderItem &v);
Json ToJson(const models::Order &v);
Json ToJson(const models::RiskRule &v);
Json ToJson(const models::AuditEventRecord &v);
Json ToJson(const sylar::security::Principal &v);

template <class PreviewLine>
Json OrderPreviewLineToJson(const PreviewLine &v)
{
    return {
        {"sku", v.sku},
        {"product_name", v.product_name},
        {"warehouse_code", v.warehouse_code},
        {"quantity", v.quantity},
        {"available_qty", v.available_qty},
        {"reserved_qty", v.reserved_qty},
        {"unit_price", v.unit_price},
        {"line_amount", v.line_amount},
        {"product_found", v.product_found},
        {"inventory_found", v.inventory_found},
        {"enough_inventory", v.enough_inventory},
        {"message", v.message}};
}

template <class Preview>
Json OrderPreviewToJson(const Preview &v)
{
    Json lines = Json::array();
    for (auto &line : v.lines)
    {
        lines.push_back(OrderPreviewLineToJson(line));
    }
    return {
        {"tenant_id", v.tenant_id},
        {"customer_user_id", v.customer_user_id},
        {"customer_name", v.customer_name},
        {"total_amount", v.total_amount},
        {"can_create", v.can_create},
        {"expected_status", v.expected_status},
        {"risk", {
            {"score", v.risk.score},
            {"requires_review", v.risk.requires_review},
            {"reason", v.risk.reason}}},
        {"warnings", v.warnings},
        {"lines", lines}};
}

template <class T>
Json Array(const std::vector<T> &items)
{
    Json out = Json::array();
    for (auto &i : items)
    {
        out.push_back(ToJson(i));
    }
    return out;
}

} // namespace dto
} // namespace enterprise_ops

#endif
