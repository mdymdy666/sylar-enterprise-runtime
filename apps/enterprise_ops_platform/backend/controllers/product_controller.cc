#include "controllers.h"
#include "controller_utils.h"
#include "../dto/validators.h"

namespace enterprise_ops
{
namespace controllers
{

void RegisterProductRoutes(bootstrap::EnterpriseOpsApplication &app)
{
    auto &ctx = app.context();
    auto router = app.service().getRouter();

    router->addGet("/api/products", [&ctx](sylar::netservice::Context::ptr c) {
        auto products = ctx.catalog->listProducts(CurrentTenant(c), ListOptionsFromContext(c));
        dto::WriteJson(c, sylar::http::HttpStatus::OK,
                       dto::Success({{"items", dto::Array(products)}}));
        return 0;
    });

    router->addPost("/api/products", [&ctx](sylar::netservice::Context::ptr c) {
        if (!RequirePermission(c, "product:write"))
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
        uint64_t begin = sylar::GetCurrentMS();
        models::Product product;
        product.tenant_id = CurrentTenant(c);
        product.sku = body.value("sku", "");
        product.name = body.value("name", product.sku);
        product.category = body.value("category", "general");
        product.unit_price = body.value("unit_price", 0.0);
        product.status = "ACTIVE";
        auto validation = dto::ValidateProductCreate(product);
        if (!validation.ok)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "VALIDATION_FAILED", validation.message());
            return 0;
        }
        auto created = ctx.catalog->createProduct(c, product);
        (void)begin;
        if (!created.id)
        {
            WriteError(c, sylar::http::HttpStatus::BAD_REQUEST,
                       "CREATE_PRODUCT_FAILED", "create product failed");
            return 0;
        }
        dto::WriteJson(c, sylar::http::HttpStatus::CREATED,
                       dto::Success(dto::ToJson(created)));
        return 0;
    });
}

} // namespace controllers
} // namespace enterprise_ops
