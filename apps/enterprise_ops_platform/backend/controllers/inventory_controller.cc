#include "controllers.h"
#include "controller_utils.h"
#include "../dto/validators.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterInventoryRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();
    router->addGet("/api/inventory", [&ctx](sylar::netservice::Context::ptr c) {
        auto items = ctx.inventory->list(CurrentTenant(c), ListOptionsFromContext(c));
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", dto::Array(items)}}));
        return 0;
    });

    router->addPost("/api/inventory/adjust", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "inventory:write"))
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
        std::string sku = body.value("sku", "");
        std::string warehouse = body.value("warehouse_code", "SHA-01");
        int64_t delta = body.value("delta", 0);
        auto validation = dto::ValidateInventoryAdjust(sku, warehouse, delta);
        if (!validation.ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "VALIDATION_FAILED", validation.message());
            return 0;
        }
        std::string error;
        bool ok = ctx.inventory->adjust(c, CurrentTenant(c), sku,
                                        warehouse,
                                        delta,
                                        body.value("reason", "manual adjustment"),
                                        &error);
        if (!ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "INVENTORY_ADJUST_FAILED", error);
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"adjusted", true}}));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
