#ifndef SYLAR_NETSERVICE_NETSERVICE_H
#define SYLAR_NETSERVICE_NETSERVICE_H

#include "../address.h"
#include "../config.h"
#include "../http/http_server.h"
#include "../iomanager.h"

#include <functional>
#include <any>
#include <map>
#include <memory>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/netservice 是 HTTP 应用服务层。
 *
 * 解决的问题：
 * - 原 HTTP servlet 能处理请求，但企业应用需要路由参数、中间件、过滤器、统一错误处理和 trace。
 * - 本模块把 sylar/http_server 包装成更接近应用框架的 HttpService。
 *
 * 在 sylar 中的位置：
 * - 下层依赖 http、socket、IOManager、config、log。
 * - 上层被 security、audit、admin、governance 和 Enterprise Ops controllers 使用。
 *
 * 主要调用链：
 * - HttpServer 接到请求 -> HttpService::dispatch -> Context -> middleware 链 -> Router::handle。
 * - Router 匹配 /api/orders/{id} 这类路径 -> controller handler -> service/repository。
 *
 * 实现难点：
 * - 中间件按 order 排序并可禁用，便于安全、审计、限流组合。
 * - Context 支持 typed attributes，让 security Principal 等对象能在链路中安全传递。
 */
namespace sylar
{
namespace netservice
{

/*
 * Context 是一次 HTTP 请求的上下文。
 * 它不拥有业务服务，只持有 request/response/session、trace id、路由参数和属性。
 * 生命周期覆盖一次请求；中间件和 controller 通过它传递 principal、耗时、业务数据。
 * TODO: 对齐 Go context.Context，补充取消信号、deadline/timeout、父子上下文和值传递语义。
 */
class Context
{
public:
    typedef std::shared_ptr<Context> ptr;

    Context(http::HttpRequest::ptr request,
            http::HttpResponse::ptr response,
            http::HttpSession::ptr session);

    http::HttpRequest::ptr getRequest() const { return m_request; }
    http::HttpResponse::ptr getResponse() const { return m_response; }
    http::HttpSession::ptr getSession() const { return m_session; }

    const std::string &getTraceId() const { return m_traceId; }
    void setTraceId(const std::string &v) { m_traceId = v; }
    uint64_t getStartTimeMs() const { return m_startTimeMs; }

    void setRouteParam(const std::string &name, const std::string &value);
    std::string getRouteParam(const std::string &name,
                              const std::string &def = "") const;
    const std::map<std::string, std::string> &getRouteParams() const
    {
        return m_routeParams;
    }

    void setAttribute(const std::string &name, const std::string &value);
    std::string getAttribute(const std::string &name,
                             const std::string &def = "") const;
    template <class T>
    void setAttributeEx(const std::string &name, const T &value)
    {
        m_typedAttributes[name] = value;
    }
    template <class T>
    bool getAttributeEx(const std::string &name, T &value) const
    {
        auto it = m_typedAttributes.find(name);
        if (it == m_typedAttributes.end())
        {
            return false;
        }
        try
        {
            value = std::any_cast<T>(it->second);
            return true;
        }
        catch (const std::bad_any_cast &)
        {
            return false;
        }
    }
    bool hasAttributeEx(const std::string &name) const;
    void delAttributeEx(const std::string &name);

    std::string getParam(const std::string &name,
                         const std::string &def = "");
    std::string getHeader(const std::string &name,
                          const std::string &def = "") const;

    void setStatus(http::HttpStatus status);
    void setHeader(const std::string &name, const std::string &value);
    void text(http::HttpStatus status, const std::string &body,
              const std::string &content_type = "text/plain");
    void json(http::HttpStatus status, const std::string &body);

private:
    http::HttpRequest::ptr m_request;
    http::HttpResponse::ptr m_response;
    http::HttpSession::ptr m_session;
    std::string m_traceId;
    uint64_t m_startTimeMs = 0;
    std::map<std::string, std::string> m_routeParams;
    std::map<std::string, std::string> m_attributes;
    std::map<std::string, std::any> m_typedAttributes;
};

// IHttpFilter 是早期过滤器扩展点；before 可短路请求，after 用于审计/统计等收尾动作。
class IHttpFilter
{
public:
    typedef std::shared_ptr<IHttpFilter> ptr;
    virtual ~IHttpFilter() {}

    virtual bool before(Context::ptr ctx) = 0;
    virtual void after(Context::ptr ctx, int32_t result) = 0;
};

class FunctionHttpFilter : public IHttpFilter
{
public:
    typedef std::shared_ptr<FunctionHttpFilter> ptr;
    typedef std::function<bool(Context::ptr)> Before;
    typedef std::function<void(Context::ptr, int32_t)> After;

    FunctionHttpFilter(Before before, After after = After());

    bool before(Context::ptr ctx) override;
    void after(Context::ptr ctx, int32_t result) override;

private:
    Before m_before;
    After m_after;
};

class IErrorHandler
{
public:
    typedef std::shared_ptr<IErrorHandler> ptr;
    virtual ~IErrorHandler() {}

    virtual void handle(Context::ptr ctx, http::HttpStatus status,
                        const std::string &message) = 0;
};

class DefaultErrorHandler : public IErrorHandler
{
public:
    typedef std::shared_ptr<DefaultErrorHandler> ptr;

    void handle(Context::ptr ctx, http::HttpStatus status,
                const std::string &message) override;
};

/*
 * Router 负责 method + pattern 到 handler 的匹配。
 * 路由表构建后主要读访问；addRouteSafe 用于防止重复路由覆盖，适合应用启动阶段注册。
 */
class Router
{
public:
    typedef std::shared_ptr<Router> ptr;
    typedef std::function<int32_t(Context::ptr)> Handler;

    void addRoute(http::HttpMethod method, const std::string &pattern,
                  Handler handler, const std::string &name = "");
    bool addRouteSafe(http::HttpMethod method, const std::string &pattern,
                      Handler handler, const std::string &name = "");
    void addGet(const std::string &pattern, Handler handler,
                const std::string &name = "");
    bool addGetSafe(const std::string &pattern, Handler handler,
                    const std::string &name = "");
    void addPost(const std::string &pattern, Handler handler,
                 const std::string &name = "");
    bool addPostSafe(const std::string &pattern, Handler handler,
                     const std::string &name = "");
    void addPut(const std::string &pattern, Handler handler,
                const std::string &name = "");
    bool addPutSafe(const std::string &pattern, Handler handler,
                    const std::string &name = "");
    void addDelete(const std::string &pattern, Handler handler,
                   const std::string &name = "");
    bool addDeleteSafe(const std::string &pattern, Handler handler,
                       const std::string &name = "");

    int32_t handle(Context::ptr ctx) const;
    size_t size() const { return m_routes.size(); }

private:
    struct Route
    {
        http::HttpMethod method;
        std::string pattern;
        std::string name;
        Handler handler;
        std::vector<std::string> segments;
    };

    bool match(const Route &route, http::HttpMethod method,
               const std::string &path,
               std::map<std::string, std::string> &params,
               bool *path_match) const;
    bool exists(http::HttpMethod method, const std::string &pattern) const;

private:
    std::vector<Route> m_routes;
};

// RouteGroup 给一组路由加统一前缀，减少 controller 注册 /api 或 /admin 前缀时的重复。
class RouteGroup
{
public:
    typedef std::shared_ptr<RouteGroup> ptr;

    RouteGroup(Router::ptr router, const std::string &prefix);

    bool addRoute(http::HttpMethod method, const std::string &pattern,
                  Router::Handler handler, const std::string &name = "");
    bool addGet(const std::string &pattern, Router::Handler handler,
                const std::string &name = "");
    bool addPost(const std::string &pattern, Router::Handler handler,
                 const std::string &name = "");
    bool addPut(const std::string &pattern, Router::Handler handler,
                const std::string &name = "");
    bool addDelete(const std::string &pattern, Router::Handler handler,
                   const std::string &name = "");

    const std::string &getPrefix() const { return m_prefix; }

private:
    std::string makePath(const std::string &pattern) const;

private:
    Router::ptr m_router;
    std::string m_prefix;
};

/*
 * HttpService 是应用侧 HTTP 门面。
 * 它拥有 Router、底层 HttpServer、middleware/filter/error handler。
 * start/stop 控制网络服务生命周期；handle 可被测试直接调用，避免测试必须启动真实端口。
 */
class HttpService : public std::enable_shared_from_this<HttpService>
{
public:
    typedef std::shared_ptr<HttpService> ptr;
    typedef std::function<int32_t()> Next;
    typedef std::function<int32_t(Context::ptr, Next)> Middleware;
    struct MiddlewareSpec
    {
        std::string name;
        int32_t order = 0;
        bool enabled = true;
        Middleware middleware;
    };

    HttpService(bool keepalive = true,
                IOManager *worker = IOManager::GetThis(),
                IOManager *accept_worker = IOManager::GetThis());

    Router::ptr getRouter() const { return m_router; }
    http::HttpServer::ptr getHttpServer() const { return m_server; }

    void addMiddleware(Middleware middleware);
    bool addMiddleware(const MiddlewareSpec &spec);
    bool setMiddlewareEnabled(const std::string &name, bool enabled);
    void addFilter(IHttpFilter::ptr filter);
    void addFilter(FunctionHttpFilter::Before before,
                   FunctionHttpFilter::After after = FunctionHttpFilter::After());
    void setErrorHandler(IErrorHandler::ptr handler);
    RouteGroup group(const std::string &prefix);
    bool bind(Address::ptr address);
    bool bind(const std::string &address);
    bool start();
    bool stop();
    void reloadConfig(const YAML::Node &node);
    int32_t handle(Context::ptr ctx);

private:
    int32_t dispatch(http::HttpRequest::ptr request,
                     http::HttpResponse::ptr response,
                     http::HttpSession::ptr session);
    int32_t runMiddleware(Context::ptr ctx,
                          const std::vector<Middleware> &middlewares,
                          size_t index);
    int32_t runFiltersAndRoute(Context::ptr ctx);
    std::vector<Middleware> getEnabledMiddlewares() const;
    void installDefaultMiddleware();
    void writeError(Context::ptr ctx, http::HttpStatus status,
                    const std::string &message);

private:
    Router::ptr m_router;
    http::HttpServer::ptr m_server;
    mutable Mutex m_mutex;
    std::vector<MiddlewareSpec> m_middlewares;
    std::vector<IHttpFilter::ptr> m_filters;
    IErrorHandler::ptr m_errorHandler;
};

std::string JsonEscape(const std::string &value);
std::string MakeJsonError(int code, const std::string &message,
                          const std::string &trace_id);

} // namespace netservice
} // namespace sylar

#endif
