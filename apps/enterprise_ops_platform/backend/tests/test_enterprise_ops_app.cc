#include "../bootstrap/application.h"
/*
 * 学习说明：test_enterprise_ops_app 是新增代码最重要的集成测试。
 * 它不启动真实端口，而是直接调用 netservice::HttpService，覆盖登录、权限、订单、库存、风控、
 * 审计、metrics、admin health 和报表链路，适合用来从外部行为反推内部实现。
 */
#include "../dto/json_utils.h"

#include <assert.h>
#include <cstdio>

namespace
{

struct ApiResponse
{
    sylar::http::HttpStatus status;
    std::string body;
    enterprise_ops::dto::Json json;
};

ApiResponse request(enterprise_ops::bootstrap::EnterpriseOpsApplication &app,
                    sylar::http::HttpMethod method,
                    const std::string &path,
                    const std::string &body = "",
                    const std::string &token = "")
{
    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    size_t qpos = path.find('?');
    if (qpos == std::string::npos)
    {
        req->setPath(path);
    }
    else
    {
        req->setPath(path.substr(0, qpos));
        req->setQuery(path.substr(qpos + 1));
    }
    req->setMethod(method);
    req->setBody(body);
    req->setHeader("Content-Type", "application/json");
    req->setHeader("X-Client-Id", "unit");
    if (!token.empty())
    {
        req->setHeader("Authorization", "Bearer " + token);
    }
    sylar::netservice::Context::ptr ctx(
        new sylar::netservice::Context(req, rsp, nullptr));
    assert(app.service().handle(ctx) == 0);
    ApiResponse out;
    out.status = rsp->getStatus();
    out.body = rsp->getBody();
    if (!out.body.empty() && out.body[0] == '{')
    {
        out.json = enterprise_ops::dto::Json::parse(out.body);
    }
    return out;
}

std::string login(enterprise_ops::bootstrap::EnterpriseOpsApplication &app,
                  const std::string &username)
{
    auto rsp = request(app, sylar::http::HttpMethod::POST,
                       "/api/auth/login",
                       "{\"username\":\"" + username + "\",\"password\":\"password\"}");
    assert(rsp.status == sylar::http::HttpStatus::OK);
    return rsp.json["data"]["token"].get<std::string>();
}

int64_t create_order(enterprise_ops::bootstrap::EnterpriseOpsApplication &app,
                     const std::string &token,
                     const std::string &sku,
                     int qty)
{
    std::string body =
        "{\"customer_name\":\"Unit Customer\",\"items\":[{\"sku\":\"" +
        sku + "\",\"warehouse_code\":\"SHA-01\",\"quantity\":" +
        std::to_string(qty) + "}]}";
    auto rsp = request(app, sylar::http::HttpMethod::POST,
                       "/api/orders", body, token);
    assert(rsp.status == sylar::http::HttpStatus::CREATED);
    return rsp.json["data"]["id"].get<int64_t>();
}

} // namespace

void test_enterprise_ops_flow()
{
    const char *db = "/tmp/enterprise_ops_app_test.sqlite";
    const char *audit = "/tmp/enterprise_ops_app_audit.log";
    std::remove(db);
    std::remove(audit);

    enterprise_ops::bootstrap::AppConfig config;
    config.db_path = db;
    config.audit_file = audit;
    config.rate_limit_requests = 1000;

    enterprise_ops::bootstrap::EnterpriseOpsApplication app;
    std::string error;
    assert(app.initialize(config, &error));

    std::string admin = login(app, "admin");
    std::string ops = login(app, "ops");

    auto rsp = request(app, sylar::http::HttpMethod::GET, "/api/me", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.json["data"]["subject"] == "admin");

    rsp = request(app, sylar::http::HttpMethod::GET, "/api/users", "", ops);
    assert(rsp.status == sylar::http::HttpStatus::FORBIDDEN);

    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/products",
                  "{\"sku\":\"SKU-DENIED\",\"name\":\"Denied\",\"unit_price\":1}",
                  ops);
    assert(rsp.status == sylar::http::HttpStatus::FORBIDDEN);

    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/roles",
                  "{\"code\":\"denied_role\",\"name\":\"Denied Role\"}",
                  ops);
    assert(rsp.status == sylar::http::HttpStatus::FORBIDDEN);

    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/risk/rules",
                  "{\"code\":\"DENIED_RULE\",\"name\":\"Denied\",\"threshold\":1}",
                  ops);
    assert(rsp.status == sylar::http::HttpStatus::FORBIDDEN);

    rsp = request(app, sylar::http::HttpMethod::GET, "/api/products", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(!rsp.json["data"]["items"].empty());

    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/orders/preview",
                  "{\"customer_name\":\"Preview\",\"items\":[{\"sku\":\"SKU-ROUTER\",\"warehouse_code\":\"SHA-01\",\"quantity\":1}]}",
                  ops);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.json["data"]["can_create"].get<bool>());
    assert(rsp.json["data"]["expected_status"] == "APPROVED");

    int64_t normal_id = create_order(app, ops, "SKU-ROUTER", 1);
    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/orders/" + std::to_string(normal_id), "", admin);
    assert(rsp.json["data"]["status"] == "APPROVED");

    std::string finance = login(app, "finance");
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/orders/" + std::to_string(normal_id) + "/pay",
                  "{}", finance);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.json["data"]["payment_status"] == "PAID");

    std::string warehouse = login(app, "warehouse");
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/orders/" + std::to_string(normal_id) + "/ship",
                  "{}", warehouse);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.json["data"]["status"] == "SHIPPED");

    int64_t risk_id = create_order(app, ops, "SKU-LAPTOP", 2);
    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/orders/" + std::to_string(risk_id), "", admin);
    assert(rsp.json["data"]["status"] == "PENDING_REVIEW");

    std::string reviewer = login(app, "reviewer");
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/orders/" + std::to_string(risk_id) + "/approve",
                  "{}", reviewer);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.json["data"]["status"] == "APPROVED");

    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/products",
                  "{\"sku\":\"SKU-NOSTOCK\",\"name\":\"No Stock Item\",\"unit_price\":1}",
                  admin);
    assert(rsp.status == sylar::http::HttpStatus::CREATED);
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/orders/preview",
                  "{\"customer_name\":\"No Stock\",\"items\":[{\"sku\":\"SKU-NOSTOCK\",\"warehouse_code\":\"SHA-01\",\"quantity\":1}]}",
                  ops);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(!rsp.json["data"]["can_create"].get<bool>());
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/orders",
                  "{\"customer_name\":\"No Stock\",\"items\":[{\"sku\":\"SKU-NOSTOCK\",\"warehouse_code\":\"SHA-01\",\"quantity\":1}]}",
                  ops);
    assert(rsp.status == sylar::http::HttpStatus::BAD_REQUEST);
    assert(rsp.body.find("insufficient") != std::string::npos ||
           rsp.body.find("failed") != std::string::npos);

    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/inventory/adjust",
                  "{\"sku\":\"SKU-SENSOR\",\"warehouse_code\":\"SHA-01\",\"delta\":5,\"reason\":\"unit\"}",
                  warehouse);
    assert(rsp.status == sylar::http::HttpStatus::OK);

    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/audit/events?action=order", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(!rsp.json["data"]["items"].empty());

    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/dashboard/summary", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.json["data"]["stats"]["orders_total"].get<int64_t>() >= 2);

    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/analytics/summary", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.json["data"].contains("orders"));
    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/analytics/orders/by-status", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(!rsp.json["data"]["items"].empty());
    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/analytics/risk/top-products?limit=5", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/analytics/inventory/coverage", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(!rsp.json["data"]["items"].empty());

    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/permissions", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(!rsp.json["data"]["items"].empty());
    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/permissions/matrix", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(!rsp.json["data"]["items"].empty());

    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/users?q=ops", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    int64_t ops_id = rsp.json["data"]["items"][0]["id"].get<int64_t>();
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/users/" + std::to_string(ops_id) + "/roles/assign",
                  "{\"role_code\":\"reviewer\"}", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.body.find("reviewer") != std::string::npos);
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/users/" + std::to_string(ops_id) + "/roles/revoke",
                  "{\"role_code\":\"reviewer\"}", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.body.find("REVOKED") != std::string::npos);

    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/roles", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    int64_t operator_role_id = 0;
    for (auto &role : rsp.json["data"]["items"])
    {
        if (role["code"] == "operator")
        {
            operator_role_id = role["id"].get<int64_t>();
        }
    }
    assert(operator_role_id > 0);
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/roles/" + std::to_string(operator_role_id) + "/permissions/grant",
                  "{\"permission_code\":\"audit:read\"}", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/roles/" + std::to_string(operator_role_id) + "/permissions",
                  "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.body.find("audit:read") != std::string::npos);
    rsp = request(app, sylar::http::HttpMethod::POST,
                  "/api/roles/" + std::to_string(operator_role_id) + "/permissions/revoke",
                  "{\"permission_code\":\"audit:read\"}", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);

    rsp = request(app, sylar::http::HttpMethod::GET,
                  "/api/reports/orders.csv", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.body.find("order_no") != std::string::npos);

    rsp = request(app, sylar::http::HttpMethod::GET, "/admin/health", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.body.find("risk_rpc") != std::string::npos);

    rsp = request(app, sylar::http::HttpMethod::GET, "/admin/metrics", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.body.find("enterprise_orders_created") != std::string::npos);

    rsp = request(app, sylar::http::HttpMethod::GET, "/admin/audit/recent", "", admin);
    assert(rsp.status == sylar::http::HttpStatus::OK);
    assert(rsp.body.find("permission.") != std::string::npos ||
           rsp.body.find("order.") != std::string::npos ||
           rsp.body.find("audit") != std::string::npos);
}

int main()
{
    test_enterprise_ops_flow();
    return 0;
}
