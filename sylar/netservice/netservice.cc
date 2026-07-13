#include "netservice.h"
#include "../log.h"
#include "../util.h"

#include <atomic>
#include <algorithm>
#include <sstream>

namespace sylar
{
namespace netservice
{

namespace
{

static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("netservice");

static sylar::ConfigVar<std::string>::ptr g_service_name =
    sylar::Config::Lookup("netservice.name", std::string("sylar-netservice"),
                          "netservice name");
static sylar::ConfigVar<bool>::ptr g_trace_enabled =
    sylar::Config::Lookup("netservice.trace.enabled", true,
                          "enable request trace log");
static sylar::ConfigVar<bool>::ptr g_error_detail =
    sylar::Config::Lookup("netservice.error.detail", false,
                          "write exception detail to response");

static std::atomic<uint64_t> s_trace_seed{0};

static std::vector<std::string> SplitPath(const std::string &path)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : path)
    {
        if (c == '/')
        {
            if (!cur.empty())
            {
                out.push_back(cur);
                cur.clear();
            }
        }
        else
        {
            cur.push_back(c);
        }
    }
    if (!cur.empty())
    {
        out.push_back(cur);
    }
    return out;
}

static bool IsParamSegment(const std::string &segment, std::string &name)
{
    if (segment.size() > 1 && segment[0] == ':')
    {
        name = segment.substr(1);
        return !name.empty();
    }
    if (segment.size() > 2 && segment.front() == '{' &&
        segment.back() == '}')
    {
        name = segment.substr(1, segment.size() - 2);
        return !name.empty();
    }
    return false;
}

static std::string MakeTraceId()
{
    std::stringstream ss;
    ss << sylar::GetCurrentMS() << "-" << sylar::GetThreadId()
       << "-" << ++s_trace_seed;
    return ss.str();
}

} // namespace

Context::Context(http::HttpRequest::ptr request,
                 http::HttpResponse::ptr response,
                 http::HttpSession::ptr session)
    : m_request(request),
      m_response(response),
      m_session(session),
      m_startTimeMs(sylar::GetCurrentMS())
{
    m_traceId = request ? request->getHeader("X-Trace-Id") : "";
    if (m_traceId.empty())
    {
        m_traceId = MakeTraceId();
    }
    if (m_response)
    {
        m_response->setHeader("X-Trace-Id", m_traceId);
    }
}

void Context::setRouteParam(const std::string &name, const std::string &value)
{
    m_routeParams[name] = value;
}

std::string Context::getRouteParam(const std::string &name,
                                   const std::string &def) const
{
    auto it = m_routeParams.find(name);
    return it == m_routeParams.end() ? def : it->second;
}

void Context::setAttribute(const std::string &name, const std::string &value)
{
    m_attributes[name] = value;
}

std::string Context::getAttribute(const std::string &name,
                                  const std::string &def) const
{
    auto it = m_attributes.find(name);
    return it == m_attributes.end() ? def : it->second;
}

bool Context::hasAttributeEx(const std::string &name) const
{
    return m_typedAttributes.find(name) != m_typedAttributes.end();
}

void Context::delAttributeEx(const std::string &name)
{
    m_typedAttributes.erase(name);
}

std::string Context::getParam(const std::string &name, const std::string &def)
{
    return m_request ? m_request->getParam(name, def) : def;
}

std::string Context::getHeader(const std::string &name,
                               const std::string &def) const
{
    return m_request ? m_request->getHeader(name, def) : def;
}

void Context::setStatus(http::HttpStatus status)
{
    if (m_response)
    {
        m_response->setStatus(status);
    }
}

void Context::setHeader(const std::string &name, const std::string &value)
{
    if (m_response)
    {
        m_response->setHeader(name, value);
    }
}

void Context::text(http::HttpStatus status, const std::string &body,
                   const std::string &content_type)
{
    if (!m_response)
    {
        return;
    }
    m_response->setStatus(status);
    m_response->setHeader("Content-Type", content_type);
    m_response->setBody(body);
}

void Context::json(http::HttpStatus status, const std::string &body)
{
    text(status, body, "application/json");
}

FunctionHttpFilter::FunctionHttpFilter(Before before, After after)
    : m_before(before),
      m_after(after)
{
}

bool FunctionHttpFilter::before(Context::ptr ctx)
{
    return m_before ? m_before(ctx) : true;
}

void FunctionHttpFilter::after(Context::ptr ctx, int32_t result)
{
    if (m_after)
    {
        m_after(ctx, result);
    }
}

void DefaultErrorHandler::handle(Context::ptr ctx, http::HttpStatus status,
                                 const std::string &message)
{
    ctx->json(status, MakeJsonError((int)status, message, ctx->getTraceId()));
}

void Router::addRoute(http::HttpMethod method, const std::string &pattern,
                      Handler handler, const std::string &name)
{
    Route route;
    route.method = method;
    route.pattern = pattern.empty() ? "/" : pattern;
    route.name = name;
    route.handler = handler;
    route.segments = SplitPath(route.pattern);
    m_routes.push_back(route);
}

bool Router::addRouteSafe(http::HttpMethod method, const std::string &pattern,
                          Handler handler, const std::string &name)
{
    std::string real_pattern = pattern.empty() ? "/" : pattern;
    if (exists(method, real_pattern))
    {
        return false;
    }
    addRoute(method, real_pattern, handler, name);
    return true;
}

void Router::addGet(const std::string &pattern, Handler handler,
                    const std::string &name)
{
    addRoute(http::HttpMethod::GET, pattern, handler, name);
}

bool Router::addGetSafe(const std::string &pattern, Handler handler,
                        const std::string &name)
{
    return addRouteSafe(http::HttpMethod::GET, pattern, handler, name);
}

void Router::addPost(const std::string &pattern, Handler handler,
                     const std::string &name)
{
    addRoute(http::HttpMethod::POST, pattern, handler, name);
}

bool Router::addPostSafe(const std::string &pattern, Handler handler,
                         const std::string &name)
{
    return addRouteSafe(http::HttpMethod::POST, pattern, handler, name);
}

void Router::addPut(const std::string &pattern, Handler handler,
                    const std::string &name)
{
    addRoute(http::HttpMethod::PUT, pattern, handler, name);
}

bool Router::addPutSafe(const std::string &pattern, Handler handler,
                        const std::string &name)
{
    return addRouteSafe(http::HttpMethod::PUT, pattern, handler, name);
}

void Router::addDelete(const std::string &pattern, Handler handler,
                       const std::string &name)
{
    addRoute(http::HttpMethod::DELETE, pattern, handler, name);
}

bool Router::addDeleteSafe(const std::string &pattern, Handler handler,
                           const std::string &name)
{
    return addRouteSafe(http::HttpMethod::DELETE, pattern, handler, name);
}

int32_t Router::handle(Context::ptr ctx) const
{
    bool has_path_match = false;
    for (auto &route : m_routes)
    {
        std::map<std::string, std::string> params;
        bool path_match = false;
        if (match(route, ctx->getRequest()->getMethod(),
                  ctx->getRequest()->getPath(), params, &path_match))
        {
            for (auto &i : params)
            {
                ctx->setRouteParam(i.first, i.second);
            }
            return route.handler(ctx);
        }
        has_path_match = has_path_match || path_match;
    }
    if (has_path_match)
    {
        ctx->json(http::HttpStatus::METHOD_NOT_ALLOWED,
                  MakeJsonError(405, "method not allowed", ctx->getTraceId()));
        return 0;
    }
    ctx->json(http::HttpStatus::NOT_FOUND,
              MakeJsonError(404, "route not found", ctx->getTraceId()));
    return 0;
}

bool Router::match(const Route &route, http::HttpMethod method,
                   const std::string &path,
                   std::map<std::string, std::string> &params,
                   bool *path_match) const
{
    std::vector<std::string> path_segments = SplitPath(path);
    bool matched = true;
    size_t i = 0;
    size_t j = 0;
    for (; i < route.segments.size(); ++i, ++j)
    {
        const std::string &rs = route.segments[i];
        if (rs == "*")
        {
            j = path_segments.size();
            break;
        }
        if (j >= path_segments.size())
        {
            matched = false;
            break;
        }
        std::string param_name;
        if (IsParamSegment(rs, param_name))
        {
            params[param_name] = path_segments[j];
            continue;
        }
        if (rs != path_segments[j])
        {
            matched = false;
            break;
        }
    }
    if (matched && j != path_segments.size())
    {
        matched = false;
    }
    if (path_match)
    {
        *path_match = matched;
    }
    if (!matched)
    {
        return false;
    }
    return route.method == method ||
           route.method == http::HttpMethod::INVALID_METHOD;
}

bool Router::exists(http::HttpMethod method, const std::string &pattern) const
{
    std::string real_pattern = pattern.empty() ? "/" : pattern;
    for (auto &route : m_routes)
    {
        if (route.method == method && route.pattern == real_pattern)
        {
            return true;
        }
    }
    return false;
}

RouteGroup::RouteGroup(Router::ptr router, const std::string &prefix)
    : m_router(router),
      m_prefix(prefix.empty() ? "/" : prefix)
{
    if (m_prefix.size() > 1 && m_prefix.back() == '/')
    {
        m_prefix.resize(m_prefix.size() - 1);
    }
}

bool RouteGroup::addRoute(http::HttpMethod method, const std::string &pattern,
                          Router::Handler handler, const std::string &name)
{
    return m_router ? m_router->addRouteSafe(method, makePath(pattern),
                                            handler, name)
                    : false;
}

bool RouteGroup::addGet(const std::string &pattern, Router::Handler handler,
                        const std::string &name)
{
    return addRoute(http::HttpMethod::GET, pattern, handler, name);
}

bool RouteGroup::addPost(const std::string &pattern, Router::Handler handler,
                         const std::string &name)
{
    return addRoute(http::HttpMethod::POST, pattern, handler, name);
}

bool RouteGroup::addPut(const std::string &pattern, Router::Handler handler,
                        const std::string &name)
{
    return addRoute(http::HttpMethod::PUT, pattern, handler, name);
}

bool RouteGroup::addDelete(const std::string &pattern, Router::Handler handler,
                           const std::string &name)
{
    return addRoute(http::HttpMethod::DELETE, pattern, handler, name);
}

std::string RouteGroup::makePath(const std::string &pattern) const
{
    if (m_prefix == "/")
    {
        return pattern.empty() ? "/" : pattern;
    }
    if (pattern.empty() || pattern == "/")
    {
        return m_prefix;
    }
    if (pattern[0] == '/')
    {
        return m_prefix + pattern;
    }
    return m_prefix + "/" + pattern;
}

HttpService::HttpService(bool keepalive, IOManager *worker,
                         IOManager *accept_worker)
{
    m_router.reset(new Router);
    m_server.reset(new http::HttpServer(keepalive, worker, worker, accept_worker));
    http::ServletDispatch::ptr dispatch(new http::ServletDispatch);
    dispatch->addGlobServlet("/*",
                             std::bind(&HttpService::dispatch, this,
                                       std::placeholders::_1,
                                       std::placeholders::_2,
                                       std::placeholders::_3));
    m_server->setServletDispatch(dispatch);
    m_server->setName(g_service_name->getValue());
    m_errorHandler.reset(new DefaultErrorHandler);
    installDefaultMiddleware();
}

void HttpService::addMiddleware(Middleware middleware)
{
    MiddlewareSpec spec;
    spec.name = "";
    spec.order = 1000 + (int32_t)m_middlewares.size();
    spec.enabled = true;
    spec.middleware = middleware;
    addMiddleware(spec);
}

bool HttpService::addMiddleware(const MiddlewareSpec &spec)
{
    if (!spec.middleware)
    {
        return false;
    }
    Mutex::Lock lock(m_mutex);
    if (!spec.name.empty())
    {
        for (auto &i : m_middlewares)
        {
            if (i.name == spec.name)
            {
                return false;
            }
        }
    }
    m_middlewares.push_back(spec);
    std::stable_sort(m_middlewares.begin(), m_middlewares.end(),
                     [](const MiddlewareSpec &a, const MiddlewareSpec &b)
                     { return a.order < b.order; });
    return true;
}

bool HttpService::setMiddlewareEnabled(const std::string &name, bool enabled)
{
    Mutex::Lock lock(m_mutex);
    for (auto &i : m_middlewares)
    {
        if (i.name == name)
        {
            i.enabled = enabled;
            return true;
        }
    }
    return false;
}

void HttpService::addFilter(IHttpFilter::ptr filter)
{
    if (!filter)
    {
        return;
    }
    Mutex::Lock lock(m_mutex);
    m_filters.push_back(filter);
}

void HttpService::addFilter(FunctionHttpFilter::Before before,
                            FunctionHttpFilter::After after)
{
    addFilter(IHttpFilter::ptr(new FunctionHttpFilter(before, after)));
}

void HttpService::setErrorHandler(IErrorHandler::ptr handler)
{
    Mutex::Lock lock(m_mutex);
    m_errorHandler = handler ? handler : IErrorHandler::ptr(new DefaultErrorHandler);
}

RouteGroup HttpService::group(const std::string &prefix)
{
    return RouteGroup(m_router, prefix);
}

bool HttpService::bind(Address::ptr address)
{
    return m_server->bind(address);
}

bool HttpService::bind(const std::string &address)
{
    Address::ptr addr = Address::LookupAnyIPAddress(address);
    if (!addr)
    {
        SYLAR_LOG_ERROR(g_logger) << "lookup address fail: " << address;
        return false;
    }
    return bind(addr);
}

bool HttpService::start()
{
    return m_server->start();
}

bool HttpService::stop()
{
    return m_server->stop();
}

void HttpService::reloadConfig(const YAML::Node &node)
{
    sylar::Config::LoadFromYaml(node);
    m_server->setName(g_service_name->getValue());
}

int32_t HttpService::handle(Context::ptr ctx)
{
    try
    {
        std::vector<Middleware> middlewares = getEnabledMiddlewares();
        return runMiddleware(ctx, middlewares, 0);
    }
    catch (std::exception &e)
    {
        SYLAR_LOG_ERROR(g_logger) << "request exception trace_id="
                                  << ctx->getTraceId() << " what=" << e.what();
        std::string msg = g_error_detail->getValue() ? e.what()
                                                     : "internal server error";
        writeError(ctx, http::HttpStatus::INTERNAL_SERVER_ERROR, msg);
    }
    catch (...)
    {
        SYLAR_LOG_ERROR(g_logger) << "request unknown exception trace_id="
                                  << ctx->getTraceId();
        writeError(ctx, http::HttpStatus::INTERNAL_SERVER_ERROR,
                   "internal server error");
    }
    return 0;
}

int32_t HttpService::dispatch(http::HttpRequest::ptr request,
                              http::HttpResponse::ptr response,
                              http::HttpSession::ptr session)
{
    Context::ptr ctx(new Context(request, response, session));
    return handle(ctx);
}

int32_t HttpService::runMiddleware(Context::ptr ctx,
                                   const std::vector<Middleware> &middlewares,
                                   size_t index)
{
    if (index >= middlewares.size())
    {
        return runFiltersAndRoute(ctx);
    }
    return middlewares[index](ctx, [this, ctx, &middlewares, index]()
                              { return runMiddleware(ctx, middlewares, index + 1); });
}

int32_t HttpService::runFiltersAndRoute(Context::ptr ctx)
{
    std::vector<IHttpFilter::ptr> filters;
    {
        Mutex::Lock lock(m_mutex);
        filters = m_filters;
    }

    std::vector<IHttpFilter::ptr> entered;
    int32_t result = 0;
    try
    {
        for (auto &filter : filters)
        {
            if (!filter)
            {
                continue;
            }
            if (!filter->before(ctx))
            {
                entered.push_back(filter);
                result = 0;
                for (auto it = entered.rbegin(); it != entered.rend(); ++it)
                {
                    (*it)->after(ctx, result);
                }
                return result;
            }
            entered.push_back(filter);
        }
        result = m_router->handle(ctx);
    }
    catch (...)
    {
        for (auto it = entered.rbegin(); it != entered.rend(); ++it)
        {
            (*it)->after(ctx, result);
        }
        throw;
    }

    for (auto it = entered.rbegin(); it != entered.rend(); ++it)
    {
        (*it)->after(ctx, result);
    }
    return result;
}

std::vector<HttpService::Middleware> HttpService::getEnabledMiddlewares() const
{
    std::vector<Middleware> out;
    Mutex::Lock lock(m_mutex);
    for (auto &i : m_middlewares)
    {
        if (i.enabled && i.middleware)
        {
            out.push_back(i.middleware);
        }
    }
    return out;
}

void HttpService::installDefaultMiddleware()
{
    MiddlewareSpec spec;
    spec.name = "trace";
    spec.order = 0;
    spec.enabled = true;
    spec.middleware = [](Context::ptr ctx, Next next)
    {
                      uint64_t begin = sylar::GetCurrentMS();
                      if (g_trace_enabled->getValue())
                      {
                          SYLAR_LOG_INFO(g_logger)
                              << "request begin trace_id=" << ctx->getTraceId()
                              << " method="
                              << http::HttpMethodToString(ctx->getRequest()->getMethod())
                              << " path=" << ctx->getRequest()->getPath();
                      }
                      int32_t rt = next();
                      if (g_trace_enabled->getValue())
                      {
                          SYLAR_LOG_INFO(g_logger)
                              << "request end trace_id=" << ctx->getTraceId()
                              << " status="
                              << (int)ctx->getResponse()->getStatus()
                              << " cost_ms=" << (sylar::GetCurrentMS() - begin);
                      }
                      return rt;
    };
    addMiddleware(spec);
}

void HttpService::writeError(Context::ptr ctx, http::HttpStatus status,
                             const std::string &message)
{
    IErrorHandler::ptr handler;
    {
        Mutex::Lock lock(m_mutex);
        handler = m_errorHandler;
    }
    try
    {
        if (handler)
        {
            handler->handle(ctx, status, message);
            return;
        }
    }
    catch (std::exception &e)
    {
        SYLAR_LOG_ERROR(g_logger) << "error handler exception trace_id="
                                  << ctx->getTraceId() << " what=" << e.what();
    }
    catch (...)
    {
        SYLAR_LOG_ERROR(g_logger) << "error handler unknown exception trace_id="
                                  << ctx->getTraceId();
    }
    DefaultErrorHandler fallback;
    fallback.handle(ctx, status, message);
}

std::string JsonEscape(const std::string &value)
{
    std::stringstream ss;
    for (char c : value)
    {
        switch (c)
        {
        case '\\':
            ss << "\\\\";
            break;
        case '"':
            ss << "\\\"";
            break;
        case '\n':
            ss << "\\n";
            break;
        case '\r':
            ss << "\\r";
            break;
        case '\t':
            ss << "\\t";
            break;
        default:
            ss << c;
            break;
        }
    }
    return ss.str();
}

std::string MakeJsonError(int code, const std::string &message,
                          const std::string &trace_id)
{
    std::stringstream ss;
    ss << "{\"code\":" << code
       << ",\"message\":\"" << JsonEscape(message)
       << "\",\"trace_id\":\"" << JsonEscape(trace_id) << "\"}";
    return ss.str();
}

} // namespace netservice
} // namespace sylar
