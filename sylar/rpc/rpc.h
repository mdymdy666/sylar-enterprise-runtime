#ifndef SYLAR_RPC_RPC_H
#define SYLAR_RPC_RPC_H

#include "../address.h"
#include "../socket_stream.h"
#include "../tcp_server.h"
#include "../thread.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

/*
 * 模块架构说明：sylar/rpc 是轻量二进制 RPC 框架。
 *
 * 解决的问题：
 * - 企业应用需要演示跨服务风控调用能力，但不应引入重型第三方 RPC。
 * - 本模块复用 sylar TcpServer、SocketStream、IOManager 和配置系统，实现请求/响应帧协议。
 *
 * 主要调用链：
 * - RpcClient::call -> RpcCodec::writeFrame -> SocketStream -> RpcServer::handleClient。
 * - RpcServer 解码 RpcRequest -> RpcServiceRegistry::dispatch -> handler/interceptor -> RpcResponse。
 *
 * 实现难点和边界：
 * - 协议只保证本项目需要的 service/method/payload 模型，不提供完整 IDL。
 * - 服务端读帧前会应用 RpcOptions::call_timeout_ms，避免停止阶段被默认 TCP 读超时拖住。
 * - payload 是字符串，序列化格式由上层自定。
 */
namespace sylar
{
namespace rpc
{

enum class RpcError : int32_t
{
    OK = 0,
    NOT_FOUND = 1,
    BAD_REQUEST = 2,
    TIMEOUT = 3,
    INTERNAL = 4,
    PROTOCOL_ERROR = 5,
    RESOURCE_EXHAUSTED = 6,
    CLOSED = 7
};

enum class RpcFrameType : uint8_t
{
    REQUEST = 1,
    RESPONSE = 2
};

const char *RpcErrorToString(RpcError error);

// RpcOptions 汇总超时、最大帧体和协议错误处理策略，来自 config 时会 normalize 防止极端值。
struct RpcOptions
{
    uint64_t call_timeout_ms = 3000;
    uint64_t connect_timeout_ms = 3000;
    uint32_t max_body_size = 4 * 1024 * 1024;
    bool close_on_protocol_error = true;

    static RpcOptions FromConfig();
    void normalize();
};

struct RpcFrame
{
    uint16_t magic = 0;
    uint8_t version = 0;
    RpcFrameType type = RpcFrameType::REQUEST;
    uint16_t flags = 0;
    uint64_t sequence = 0;
    std::string body;
};

struct RpcRequest
{
    typedef std::shared_ptr<RpcRequest> ptr;

    uint64_t sequence = 0;
    std::string service;
    std::string method;
    std::string payload;
};

struct RpcResponse
{
    typedef std::shared_ptr<RpcResponse> ptr;

    uint64_t sequence = 0;
    RpcError error = RpcError::OK;
    std::string error_message;
    std::string payload;

    bool ok() const { return error == RpcError::OK; }
    static RpcResponse Success(uint64_t sequence, const std::string &payload);
    static RpcResponse Error(uint64_t sequence, RpcError error,
                             const std::string &message);
};

// RpcContext 是单次 RPC 调用上下文，保存 peer 和拦截器/handler 共享的小属性。
class RpcContext
{
public:
    typedef std::shared_ptr<RpcContext> ptr;

    void setPeer(const std::string &peer) { m_peer = peer; }
    const std::string &getPeer() const { return m_peer; }

    void setAttribute(const std::string &name, const std::string &value);
    std::string getAttribute(const std::string &name,
                             const std::string &def = "") const;

private:
    std::string m_peer;
    std::map<std::string, std::string> m_attributes;
};

/*
 * IRpcCodec 抽象帧编码和业务对象编码。
 * 这样做是为了把传输边界和序列化边界分开，后续可替换编码而不改 RpcServer/RpcClient。
 */
class IRpcCodec
{
public:
    typedef std::shared_ptr<IRpcCodec> ptr;
    virtual ~IRpcCodec() {}

    virtual bool writeFrame(Stream::ptr stream, const RpcFrame &frame,
                            RpcError *error) = 0;
    virtual bool readFrame(Stream::ptr stream, RpcFrame &frame,
                           const RpcOptions &options, RpcError *error) = 0;
    virtual bool encodeRequest(const RpcRequest &request, std::string &body,
                               std::string *error) = 0;
    virtual bool decodeRequest(const std::string &body, RpcRequest &request,
                               std::string *error) = 0;
    virtual bool encodeResponse(const RpcResponse &response, std::string &body,
                                std::string *error) = 0;
    virtual bool decodeResponse(const std::string &body, RpcResponse &response,
                                std::string *error) = 0;
};

class RpcCodec : public IRpcCodec
{
public:
    typedef std::shared_ptr<RpcCodec> ptr;

    bool writeFrame(Stream::ptr stream, const RpcFrame &frame,
                    RpcError *error) override;
    bool readFrame(Stream::ptr stream, RpcFrame &frame,
                   const RpcOptions &options, RpcError *error) override;
    bool encodeRequest(const RpcRequest &request, std::string &body,
                       std::string *error) override;
    bool decodeRequest(const std::string &body, RpcRequest &request,
                       std::string *error) override;
    bool encodeResponse(const RpcResponse &response, std::string &body,
                        std::string *error) override;
    bool decodeResponse(const std::string &body, RpcResponse &response,
                        std::string *error) override;
};

typedef std::function<RpcResponse(const RpcRequest &, RpcContext &)> RpcHandler;

/*
 * RpcServiceRegistry 保存 service.method 到 handler 的映射。
 * 内部用 RWMutex 保护，注册通常发生在启动阶段，dispatch 是运行时热路径。
 */
class RpcServiceRegistry
{
public:
    typedef std::shared_ptr<RpcServiceRegistry> ptr;

    bool registerHandler(const std::string &service,
                         const std::string &method,
                         RpcHandler handler);
    bool unregisterHandler(const std::string &service,
                           const std::string &method);
    bool hasHandler(const std::string &service,
                    const std::string &method) const;
    RpcResponse dispatch(const RpcRequest &request, RpcContext &ctx) const;
    size_t size() const;
    void clear();

private:
    static bool validName(const std::string &name);
    static std::string makeKey(const std::string &service,
                               const std::string &method);

private:
    mutable RWMutex m_mutex;
    std::map<std::string, RpcHandler> m_handlers;
};

class RpcService
{
public:
    typedef std::shared_ptr<RpcService> ptr;
    virtual ~RpcService() {}
    virtual bool registerTo(RpcServiceRegistry &registry) = 0;
};

// RpcInterceptor 是 RPC 横切扩展点，可做鉴权、限流、审计或测试计数。
class RpcInterceptor
{
public:
    typedef std::shared_ptr<RpcInterceptor> ptr;
    virtual ~RpcInterceptor() {}
    virtual bool before(const RpcRequest &request, RpcResponse &response,
                        RpcContext &ctx);
    virtual void after(const RpcRequest &request, const RpcResponse &response,
                       RpcContext &ctx);
};

class FunctionRpcInterceptor : public RpcInterceptor
{
public:
    typedef std::shared_ptr<FunctionRpcInterceptor> ptr;
    typedef std::function<bool(const RpcRequest &, RpcResponse &, RpcContext &)> Before;
    typedef std::function<void(const RpcRequest &, const RpcResponse &, RpcContext &)> After;

    FunctionRpcInterceptor(Before before, After after = After());

    bool before(const RpcRequest &request, RpcResponse &response,
                RpcContext &ctx) override;
    void after(const RpcRequest &request, const RpcResponse &response,
               RpcContext &ctx) override;

private:
    Before m_before;
    After m_after;
};

/*
 * RpcServer 继承 TcpServer，负责接收连接、循环读帧、分发请求和写响应。
 * 它拥有 registry/codec/options/interceptors 的共享配置，运行时读取时会先复制指针和选项。
 */
class RpcServer : public TcpServer
{
public:
    typedef std::shared_ptr<RpcServer> ptr;

    RpcServer(IOManager *worker = IOManager::GetThis(),
              IOManager *accept_worker = IOManager::GetThis());

    RpcServiceRegistry::ptr getRegistry() const;
    void setRegistry(RpcServiceRegistry::ptr registry);
    void setCodec(IRpcCodec::ptr codec);
    IRpcCodec::ptr getCodec() const;
    void setOptions(const RpcOptions &options);
    RpcOptions getOptions() const;
    void addInterceptor(RpcInterceptor::ptr interceptor);
    void addInterceptor(FunctionRpcInterceptor::Before before,
                        FunctionRpcInterceptor::After after = FunctionRpcInterceptor::After());
    void clearInterceptors();
    RpcResponse handleRequest(const RpcRequest &request, RpcContext &ctx);

protected:
    void handleClient(Socket::ptr client) override;

private:
    void writeResponse(Stream::ptr stream, const RpcResponse &response,
                       IRpcCodec::ptr codec);

private:
    mutable Mutex m_mutex;
    RpcServiceRegistry::ptr m_registry;
    IRpcCodec::ptr m_codec;
    RpcOptions m_options;
    std::vector<RpcInterceptor::ptr> m_interceptors;
};

/*
 * RpcClient 是同步 RPC 客户端。
 * 它持有一个 socket/stream，call 期间加锁保证同一连接上的序列号和读写成对。
 */
class RpcClient
{
public:
    typedef std::shared_ptr<RpcClient> ptr;

    RpcClient();
    ~RpcClient();

    void setCodec(IRpcCodec::ptr codec);
    void setOptions(const RpcOptions &options);
    RpcOptions getOptions() const;
    bool connect(Address::ptr address, uint64_t timeout_ms = (uint64_t)-1);
    bool isConnected() const;
    void close();

    bool call(const std::string &service, const std::string &method,
              const std::string &payload, RpcResponse &response,
              uint64_t timeout_ms = (uint64_t)-1);
    bool call(const RpcRequest &request, RpcResponse &response,
              uint64_t timeout_ms = (uint64_t)-1);

private:
    mutable Mutex m_mutex;
    Socket::ptr m_socket;
    SocketStream::ptr m_stream;
    IRpcCodec::ptr m_codec;
    RpcOptions m_options;
    std::atomic<uint64_t> m_sequence;
};

} // namespace rpc
} // namespace sylar

#endif
