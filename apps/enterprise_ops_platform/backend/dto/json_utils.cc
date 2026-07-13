#include "json_utils.h"

#include <sstream>

namespace enterprise_ops
{
namespace dto
{

Json Success(const Json &data)
{
    Json out;
    out["success"] = true;
    out["data"] = data;
    return out;
}

Json Error(const std::string &code, const std::string &message,
           const std::string &trace_id)
{
    Json out;
    out["success"] = false;
    out["error"] = {
        {"code", code},
        {"message", message},
        {"trace_id", trace_id}};
    return out;
}

bool ParseBody(sylar::netservice::Context::ptr ctx, Json &out,
               std::string *error)
{
    try
    {
        std::string body = ctx && ctx->getRequest()
                               ? ctx->getRequest()->getBody()
                               : "";
        if (body.empty())
        {
            out = Json::object();
            return true;
        }
        out = Json::parse(body);
        return true;
    }
    catch (std::exception &e)
    {
        if (error)
        {
            *error = e.what();
        }
        return false;
    }
}

void WriteJson(sylar::netservice::Context::ptr ctx,
               sylar::http::HttpStatus status,
               const Json &body)
{
    ctx->json(status, body.dump());
}

sylar::db::PageRequest PageFromContext(sylar::netservice::Context::ptr ctx)
{
    sylar::db::PageRequest page;
    try
    {
        page.page = std::stoi(ctx->getParam("page", "1"));
        page.page_size = std::stoi(ctx->getParam("page_size", "20"));
    }
    catch (...)
    {
        page.page = 1;
        page.page_size = 20;
    }
    page.sort_by = ctx->getParam("sort_by", "id");
    page.sort_dir = ctx->getParam("sort_dir", "ASC");
    return page;
}

int64_t IntParam(sylar::netservice::Context::ptr ctx,
                 const std::string &name,
                 int64_t def)
{
    try
    {
        return std::stoll(ctx->getParam(name, std::to_string(def)));
    }
    catch (...)
    {
        return def;
    }
}

std::string StringParam(sylar::netservice::Context::ptr ctx,
                        const std::string &name,
                        const std::string &def)
{
    return ctx ? ctx->getParam(name, def) : def;
}

Json ToJson(const models::Tenant &v)
{
    return {{"id", v.id}, {"code", v.code}, {"name", v.name}, {"status", v.status}};
}

Json ToJson(const models::User &v, bool include_security)
{
    Json j = {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"username", v.username},
        {"display_name", v.display_name},
        {"email", v.email},
        {"status", v.status},
        {"version", v.version},
        {"roles", v.roles},
        {"permissions", v.permissions}};
    if (include_security)
    {
        j["password_salt"] = v.password_salt;
        j["password_hash"] = v.password_hash;
    }
    return j;
}

Json ToJson(const models::Role &v)
{
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"code", v.code},
        {"name", v.name},
        {"description", v.description},
        {"permissions", v.permissions}};
}

Json ToJson(const models::Permission &v)
{
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"code", v.code},
        {"name", v.name},
        {"resource", v.resource},
        {"action", v.action}};
}

Json ToJson(const models::Product &v)
{
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"sku", v.sku},
        {"name", v.name},
        {"category", v.category},
        {"unit_price", v.unit_price},
        {"status", v.status},
        {"version", v.version}};
}

Json ToJson(const models::Warehouse &v)
{
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"code", v.code},
        {"name", v.name},
        {"region", v.region},
        {"status", v.status}};
}

Json ToJson(const models::Inventory &v)
{
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"product_id", v.product_id},
        {"warehouse_id", v.warehouse_id},
        {"sku", v.sku},
        {"product_name", v.product_name},
        {"warehouse_code", v.warehouse_code},
        {"available_qty", v.available_qty},
        {"reserved_qty", v.reserved_qty},
        {"safety_stock", v.safety_stock},
        {"low_stock", v.available_qty <= v.safety_stock},
        {"status", v.status},
        {"version", v.version}};
}

Json ToJson(const models::OrderItem &v)
{
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"order_id", v.order_id},
        {"product_id", v.product_id},
        {"warehouse_id", v.warehouse_id},
        {"sku", v.sku},
        {"product_name", v.product_name},
        {"quantity", v.quantity},
        {"unit_price", v.unit_price},
        {"line_amount", v.line_amount},
        {"status", v.status}};
}

Json ToJson(const models::Order &v)
{
    Json items = Json::array();
    for (auto &i : v.items)
    {
        items.push_back(ToJson(i));
    }
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"order_no", v.order_no},
        {"customer_user_id", v.customer_user_id},
        {"customer_name", v.customer_name},
        {"status", v.status},
        {"payment_status", v.payment_status},
        {"total_amount", v.total_amount},
        {"risk_score", v.risk_score},
        {"risk_reason", v.risk_reason},
        {"version", v.version},
        {"items", items}};
}

Json ToJson(const models::RiskRule &v)
{
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"code", v.code},
        {"name", v.name},
        {"field", v.field},
        {"op", v.op},
        {"threshold", v.threshold},
        {"score", v.score},
        {"status", v.status},
        {"version", v.version}};
}

Json ToJson(const models::AuditEventRecord &v)
{
    return {
        {"id", v.id},
        {"tenant_id", v.tenant_id},
        {"user_id", v.user_id},
        {"trace_id", v.trace_id},
        {"actor", v.actor},
        {"action", v.action},
        {"target_type", v.target_type},
        {"target_id", v.target_id},
        {"result", v.result},
        {"duration_ms", v.duration_ms},
        {"detail", v.detail},
        {"created_at", v.created_at}};
}

Json ToJson(const sylar::security::Principal &v)
{
    return Json::parse(v.toJson());
}

} // namespace dto
} // namespace enterprise_ops
