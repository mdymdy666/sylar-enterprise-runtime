#include "../sylar/sylar.h"

#include <signal.h>
#include <stdlib.h>
#include <yaml-cpp/yaml.h>

static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("ha_order_service");

static sylar::ConfigVar<std::string>::ptr g_bind =
    sylar::Config::Lookup("example.order.bind", std::string("0.0.0.0:8090"),
                          "order service bind address");
static sylar::ConfigVar<std::string>::ptr g_db_path =
    sylar::Config::Lookup("example.order.db", std::string("/tmp/sylar_orders.sqlite"),
                          "order sqlite database path");
static sylar::ConfigVar<int>::ptr g_worker_threads =
    sylar::Config::Lookup("example.order.worker_threads", 4,
                          "order service worker thread count");
static sylar::ConfigVar<bool>::ptr g_readonly =
    sylar::Config::Lookup("example.order.readonly", false,
                          "reject write requests when true");

static bool g_stop = false;

static sylar::orm::Table::ptr make_order_table()
{
    sylar::orm::Table::ptr table(new sylar::orm::Table("orders"));
    table->addColumn(sylar::orm::Column("id", "INTEGER", true, true, false))
         .addColumn(sylar::orm::Column("user_name", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("sku", "TEXT", false, false, false))
         .addColumn(sylar::orm::Column("amount", "INTEGER", false, false, false, "0"))
         .addColumn(sylar::orm::Column("status", "TEXT", false, false, false, "'created'"))
         .addColumn(sylar::orm::Column("created_at", "INTEGER", false, false, false, "0"));
    return table;
}

static sylar::Mutex g_db_mutex;
static std::string g_opened_path;
static sylar::db::SQLiteConnection::ptr g_db;
static sylar::orm::Table::ptr g_order_table = make_order_table();
static sylar::orm::Mapper g_order_mapper(g_order_table);

static sylar::db::SQLiteConnection::ptr get_db()
{
    sylar::Mutex::Lock lock(g_db_mutex);
    std::string path = g_db_path->getValue();
    if (!g_db || !g_db->isConnected() || g_opened_path != path)
    {
        g_db = sylar::db::SQLiteConnection::Create(path);
        if (!g_db)
        {
            SYLAR_LOG_ERROR(g_logger) << "open db fail path=" << path;
            return nullptr;
        }
        g_opened_path = path;
        if (g_order_mapper.createTable(g_db) != 0)
        {
            SYLAR_LOG_ERROR(g_logger) << "create orders table fail "
                                      << g_db->getErrStr();
            return nullptr;
        }
    }
    return g_db;
}

static std::string order_to_json(const sylar::orm::Entity &order)
{
    std::stringstream ss;
    ss << "{\"id\":" << order.getInt64("id")
       << ",\"user\":\"" << sylar::netservice::JsonEscape(order.getString("user_name"))
       << "\",\"sku\":\"" << sylar::netservice::JsonEscape(order.getString("sku"))
       << "\",\"amount\":" << order.getInt64("amount")
       << ",\"status\":\"" << sylar::netservice::JsonEscape(order.getString("status"))
       << "\",\"created_at\":" << order.getInt64("created_at") << "}";
    return ss.str();
}

static void write_error(sylar::netservice::Context::ptr ctx,
                        sylar::http::HttpStatus status,
                        int code, const std::string &message)
{
    ctx->json(status, sylar::netservice::MakeJsonError(code, message,
                                                       ctx->getTraceId()));
}

static bool ensure_writable(sylar::netservice::Context::ptr ctx)
{
    if (!g_readonly->getValue())
    {
        return true;
    }
    write_error(ctx, sylar::http::HttpStatus::FORBIDDEN, 403,
                "service is readonly");
    return false;
}

static void install_routes(sylar::netservice::HttpService::ptr service)
{
    service->getRouter()->addGet("/health", [](sylar::netservice::Context::ptr ctx) {
        std::stringstream ss;
        ss << "{\"status\":\"ok\",\"db\":\"" << sylar::netservice::JsonEscape(g_db_path->getValue())
           << "\",\"readonly\":" << (g_readonly->getValue() ? "true" : "false")
           << "}";
        ctx->json(sylar::http::HttpStatus::OK, ss.str());
        return 0;
    });

    service->getRouter()->addPost("/orders", [](sylar::netservice::Context::ptr ctx) {
        if (!ensure_writable(ctx))
        {
            return 0;
        }
        std::string user = ctx->getParam("user");
        std::string sku = ctx->getParam("sku");
        int64_t amount = strtoll(ctx->getParam("amount", "1").c_str(), nullptr, 10);
        if (user.empty() || sku.empty() || amount <= 0)
        {
            write_error(ctx, sylar::http::HttpStatus::BAD_REQUEST, 400,
                        "user, sku and positive amount are required");
            return 0;
        }
        auto db = get_db();
        if (!db)
        {
            write_error(ctx, sylar::http::HttpStatus::INTERNAL_SERVER_ERROR,
                        500, "database unavailable");
            return 0;
        }
        sylar::orm::Entity order(g_order_table);
        order.setString("user_name", user);
        order.setString("sku", sku);
        order.setInt64("amount", amount);
        order.setString("status", "created");
        order.setInt64("created_at", sylar::GetTime());
        if (g_order_mapper.insert(db, order) != 0)
        {
            write_error(ctx, sylar::http::HttpStatus::INTERNAL_SERVER_ERROR,
                        500, db->getErrStr());
            return 0;
        }
        ctx->json(sylar::http::HttpStatus::OK, order_to_json(order));
        return 0;
    });

    service->getRouter()->addGet("/orders", [](sylar::netservice::Context::ptr ctx) {
        auto db = get_db();
        if (!db)
        {
            write_error(ctx, sylar::http::HttpStatus::INTERNAL_SERVER_ERROR,
                        500, "database unavailable");
            return 0;
        }
        auto orders = g_order_mapper.queryAll(db, "id DESC");
        std::stringstream ss;
        ss << "{\"items\":[";
        for (size_t i = 0; i < orders.size(); ++i)
        {
            if (i)
            {
                ss << ",";
            }
            ss << order_to_json(*orders[i]);
        }
        ss << "]}";
        ctx->json(sylar::http::HttpStatus::OK, ss.str());
        return 0;
    });

    service->getRouter()->addGet("/orders/{id}", [](sylar::netservice::Context::ptr ctx) {
        auto db = get_db();
        if (!db)
        {
            write_error(ctx, sylar::http::HttpStatus::INTERNAL_SERVER_ERROR,
                        500, "database unavailable");
            return 0;
        }
        int64_t id = strtoll(ctx->getRouteParam("id").c_str(), nullptr, 10);
        auto order = g_order_mapper.queryByPrimaryKey(db, sylar::orm::Value(id));
        if (!order)
        {
            write_error(ctx, sylar::http::HttpStatus::NOT_FOUND, 404,
                        "order not found");
            return 0;
        }
        ctx->json(sylar::http::HttpStatus::OK, order_to_json(*order));
        return 0;
    });

    service->getRouter()->addPost("/orders/{id}/pay", [](sylar::netservice::Context::ptr ctx) {
        if (!ensure_writable(ctx))
        {
            return 0;
        }
        auto db = get_db();
        if (!db)
        {
            write_error(ctx, sylar::http::HttpStatus::INTERNAL_SERVER_ERROR,
                        500, "database unavailable");
            return 0;
        }
        int64_t id = strtoll(ctx->getRouteParam("id").c_str(), nullptr, 10);
        auto order = g_order_mapper.queryByPrimaryKey(db, sylar::orm::Value(id));
        if (!order)
        {
            write_error(ctx, sylar::http::HttpStatus::NOT_FOUND, 404,
                        "order not found");
            return 0;
        }
        order->setString("status", "paid");
        if (g_order_mapper.update(db, *order) != 0)
        {
            write_error(ctx, sylar::http::HttpStatus::INTERNAL_SERVER_ERROR,
                        500, db->getErrStr());
            return 0;
        }
        ctx->json(sylar::http::HttpStatus::OK, order_to_json(*order));
        return 0;
    });

    service->getRouter()->addPost("/admin/reload", [service](sylar::netservice::Context::ptr ctx) {
        std::string file = ctx->getParam("file", "config/ha_order_service.yml");
        try
        {
            service->reloadConfig(YAML::LoadFile(file));
            ctx->json(sylar::http::HttpStatus::OK,
                      "{\"ok\":true,\"message\":\"config reloaded\"}");
        }
        catch (std::exception &e)
        {
            write_error(ctx, sylar::http::HttpStatus::BAD_REQUEST, 400, e.what());
        }
        return 0;
    });
}

static void on_signal(int)
{
    g_stop = true;
}

int main(int argc, char **argv)
{
    sylar::InitUtil();
    SYLAR_LOG_INIT();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    if (argc > 1)
    {
        sylar::Config::LoadFromYaml(YAML::LoadFile(argv[1]));
    }

    sylar::IOManager accept_iom(1, false, "order_accept");
    sylar::IOManager worker_iom(g_worker_threads->getValue(), false, "order_worker");
    sylar::netservice::HttpService::ptr service(
        new sylar::netservice::HttpService(true, &worker_iom, &accept_iom));
    install_routes(service);

    accept_iom.schedule([service]() {
        if (!service->bind(g_bind->getValue()))
        {
            SYLAR_LOG_ERROR(g_logger) << "bind fail: " << g_bind->getValue();
            g_stop = true;
            return;
        }
        service->start();
        SYLAR_LOG_INFO(g_logger) << "ha_order_service started at "
                                 << g_bind->getValue();
    });

    while (!g_stop)
    {
        sleep(1);
    }
    service->stop();
    return 0;
}
