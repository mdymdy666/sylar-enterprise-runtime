#include "controllers.h"
#include "controller_utils.h"
#include "../dto/validators.h"

namespace enterprise_ops
{
namespace controllers
{

namespace
{

static int64_t RouteId(sylar::netservice::Context::ptr c)
{
    try
    {
        return std::stoll(c->getRouteParam("id", "0"));
    }
    catch (...)
    {
        return 0;
    }
}

static repositories::CreateOrderInput ParseOrderInput(sylar::netservice::Context::ptr c,
                                                      const dto::Json &body)
{
    repositories::CreateOrderInput input;
    input.tenant_id = CurrentTenant(c);
    input.customer_user_id = body.value("customer_user_id", CurrentUserId(c));
    input.customer_name = body.value("customer_name", "Enterprise Customer");
    if (body.contains("items") && body["items"].is_array())
    {
        for (auto &raw : body["items"])
        {
            repositories::OrderLineInput line;
            line.sku = raw.value("sku", "");
            line.warehouse_code = raw.value("warehouse_code", "SHA-01");
            line.quantity = raw.value("quantity", 0);
            input.items.push_back(line);
        }
    }
    return input;
}

} // namespace

void RegisterOrderRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();

    router->addGet("/api/orders", [&ctx](sylar::netservice::Context::ptr c) {
        auto orders = ctx.orders->list(CurrentTenant(c), ListOptionsFromContext(c));
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", dto::Array(orders)}}));
        return 0;
    });

    router->addPost("/api/orders", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "order:write"))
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
        auto input = ParseOrderInput(c, body);
        auto validation = dto::ValidateOrderCreate(input);
        if (!validation.ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "VALIDATION_FAILED", validation.message());
            return 0;
        }
        std::string error;
        models::Order order = ctx.orders->create(c, input, &error);
        if (!order.id)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "CREATE_ORDER_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::CREATED,
                       dto::Success(dto::ToJson(order)));
        return 0;
    });

    router->addPost("/api/orders/preview", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "order:write"))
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
        repositories::CreateOrderInput input = ParseOrderInput(c, body);
        auto validation = dto::ValidateOrderCreate(input);
        if (!validation.ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "VALIDATION_FAILED", validation.message());
            return 0;
        }
        auto preview = ctx.orders->preview(c, input);
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(dto::OrderPreviewToJson(preview)));
        return 0;
    });

    router->addGet("/api/orders/{id}", [&ctx](sylar::netservice::Context::ptr c) {
        models::Order order = ctx.orders->get(CurrentTenant(c), RouteId(c));
        if (!order.id)
        {
            WriteError(c, sylar::http::HttpStatus::NOT_FOUND,
                       "ORDER_NOT_FOUND", "order not found");
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(dto::ToJson(order)));
        return 0;
    });

    router->addPost("/api/orders/{id}/approve", [&ctx](sylar::netservice::Context::ptr c) {
        std::string error;
        bool ok = ctx.orders->approve(c, CurrentTenant(c), RouteId(c), &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "APPROVE_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(dto::ToJson(ctx.orders->get(CurrentTenant(c), RouteId(c)))));
        return 0;
    });

    router->addPost("/api/orders/{id}/reject", [&ctx](sylar::netservice::Context::ptr c) {
        dto::Json body;
        dto::ParseBody(c, body, nullptr);
        std::string error;
        bool ok = ctx.orders->reject(c, CurrentTenant(c), RouteId(c),
                                     body.value("reason", "risk rejected"), &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "REJECT_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(dto::ToJson(ctx.orders->get(CurrentTenant(c), RouteId(c)))));
        return 0;
    });

    router->addPost("/api/orders/{id}/pay", [&ctx](sylar::netservice::Context::ptr c) {
        std::string error;
        bool ok = ctx.orders->pay(c, CurrentTenant(c), RouteId(c), &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "PAY_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(dto::ToJson(ctx.orders->get(CurrentTenant(c), RouteId(c)))));
        return 0;
    });

    router->addPost("/api/orders/{id}/ship", [&ctx](sylar::netservice::Context::ptr c) {
        std::string error;
        bool ok = ctx.orders->ship(c, CurrentTenant(c), RouteId(c), &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "SHIP_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success(dto::ToJson(ctx.orders->get(CurrentTenant(c), RouteId(c)))));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
