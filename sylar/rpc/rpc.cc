#include "rpc.h"

#include "../bytearray.h"
#include "../config.h"
#include "../log.h"

#include <algorithm>
#include <errno.h>
#include <stdexcept>
#include <string.h>

namespace sylar
{
namespace rpc
{

namespace
{

static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("rpc");

static sylar::ConfigVar<uint64_t>::ptr g_rpc_call_timeout =
    sylar::Config::Lookup("rpc.call_timeout_ms", (uint64_t)3000,
                          "rpc call timeout in milliseconds");
static sylar::ConfigVar<uint64_t>::ptr g_rpc_connect_timeout =
    sylar::Config::Lookup("rpc.connect_timeout_ms", (uint64_t)3000,
                          "rpc connect timeout in milliseconds");
static sylar::ConfigVar<uint64_t>::ptr g_rpc_max_body_size =
    sylar::Config::Lookup("rpc.max_body_size", (uint64_t)(4 * 1024 * 1024),
                          "rpc max frame body size");
static sylar::ConfigVar<bool>::ptr g_rpc_close_on_protocol_error =
    sylar::Config::Lookup("rpc.close_on_protocol_error", true,
                          "close rpc connection on protocol error");

const uint16_t RPC_MAGIC = 0x5352;
const uint8_t RPC_VERSION = 1;
const size_t RPC_HEADER_SIZE = 18;
const uint32_t RPC_MIN_BODY_SIZE = 1;
const uint32_t RPC_MAX_BODY_SIZE = 64 * 1024 * 1024;
const uint64_t RPC_MAX_TIMEOUT_MS = 60 * 60 * 1000;

void AppendUint16(std::string &out, uint16_t value)
{
    out.push_back((char)((value >> 8) & 0xff));
    out.push_back((char)(value & 0xff));
}

void AppendUint32(std::string &out, uint32_t value)
{
    out.push_back((char)((value >> 24) & 0xff));
    out.push_back((char)((value >> 16) & 0xff));
    out.push_back((char)((value >> 8) & 0xff));
    out.push_back((char)(value & 0xff));
}

void AppendUint64(std::string &out, uint64_t value)
{
    for (int i = 7; i >= 0; --i)
    {
        out.push_back((char)((value >> (i * 8)) & 0xff));
    }
}

uint16_t ReadUint16(const char *data)
{
    return ((uint16_t)(uint8_t)data[0] << 8) |
           (uint16_t)(uint8_t)data[1];
}

uint32_t ReadUint32(const char *data)
{
    return ((uint32_t)(uint8_t)data[0] << 24) |
           ((uint32_t)(uint8_t)data[1] << 16) |
           ((uint32_t)(uint8_t)data[2] << 8) |
           (uint32_t)(uint8_t)data[3];
}

uint64_t ReadUint64(const char *data)
{
    uint64_t value = 0;
    for (int i = 0; i < 8; ++i)
    {
        value = (value << 8) | (uint8_t)data[i];
    }
    return value;
}

void SetError(RpcError *out, RpcError error)
{
    if (out)
    {
        *out = error;
    }
}

void SetStringError(std::string *out, const std::string &error)
{
    if (out)
    {
        *out = error;
    }
}

std::string ByteArrayToString(ByteArray &ba)
{
    ba.setPosition(0);
    return ba.toString();
}

RpcError ReadFailureToError()
{
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ETIMEDOUT)
    {
        return RpcError::TIMEOUT;
    }
    return RpcError::CLOSED;
}

} // namespace

const char *RpcErrorToString(RpcError error)
{
    switch (error)
    {
    case RpcError::OK:
        return "OK";
    case RpcError::NOT_FOUND:
        return "NOT_FOUND";
    case RpcError::BAD_REQUEST:
        return "BAD_REQUEST";
    case RpcError::TIMEOUT:
        return "TIMEOUT";
    case RpcError::INTERNAL:
        return "INTERNAL";
    case RpcError::PROTOCOL_ERROR:
        return "PROTOCOL_ERROR";
    case RpcError::RESOURCE_EXHAUSTED:
        return "RESOURCE_EXHAUSTED";
    case RpcError::CLOSED:
        return "CLOSED";
    default:
        return "UNKNOWN";
    }
}

void RpcOptions::normalize()
{
    if (call_timeout_ms == 0 || call_timeout_ms > RPC_MAX_TIMEOUT_MS)
    {
        call_timeout_ms = 3000;
    }
    if (connect_timeout_ms == 0 || connect_timeout_ms > RPC_MAX_TIMEOUT_MS)
    {
        connect_timeout_ms = 3000;
    }
    if (max_body_size < RPC_MIN_BODY_SIZE)
    {
        max_body_size = 4 * 1024 * 1024;
    }
    if (max_body_size > RPC_MAX_BODY_SIZE)
    {
        max_body_size = RPC_MAX_BODY_SIZE;
    }
}

RpcOptions RpcOptions::FromConfig()
{
    RpcOptions options;
    options.call_timeout_ms = g_rpc_call_timeout->getValue();
    options.connect_timeout_ms = g_rpc_connect_timeout->getValue();
    uint64_t configured_body_size = g_rpc_max_body_size->getValue();
    options.max_body_size = configured_body_size > UINT32_MAX
                                ? UINT32_MAX
                                : (uint32_t)configured_body_size;
    options.close_on_protocol_error = g_rpc_close_on_protocol_error->getValue();
    options.normalize();
    return options;
}

RpcResponse RpcResponse::Success(uint64_t sequence, const std::string &payload)
{
    RpcResponse response;
    response.sequence = sequence;
    response.error = RpcError::OK;
    response.payload = payload;
    return response;
}

RpcResponse RpcResponse::Error(uint64_t sequence, RpcError error,
                               const std::string &message)
{
    RpcResponse response;
    response.sequence = sequence;
    response.error = error;
    response.error_message = message;
    return response;
}

void RpcContext::setAttribute(const std::string &name, const std::string &value)
{
    m_attributes[name] = value;
}

std::string RpcContext::getAttribute(const std::string &name,
                                     const std::string &def) const
{
    auto it = m_attributes.find(name);
    return it == m_attributes.end() ? def : it->second;
}

bool RpcCodec::writeFrame(Stream::ptr stream, const RpcFrame &frame,
                          RpcError *error)
{
    if (!stream)
    {
        SetError(error, RpcError::CLOSED);
        return false;
    }
    if (frame.body.size() > UINT32_MAX)
    {
        SetError(error, RpcError::RESOURCE_EXHAUSTED);
        return false;
    }

    std::string header;
    header.reserve(RPC_HEADER_SIZE);
    AppendUint16(header, RPC_MAGIC);
    header.push_back((char)RPC_VERSION);
    header.push_back((char)frame.type);
    AppendUint16(header, frame.flags);
    AppendUint64(header, frame.sequence);
    AppendUint32(header, (uint32_t)frame.body.size());

    if (stream->writeFixSize(header.data(), header.size()) != (int)header.size())
    {
        SetError(error, ReadFailureToError());
        return false;
    }
    if (!frame.body.empty() &&
        stream->writeFixSize(frame.body.data(), frame.body.size()) !=
            (int)frame.body.size())
    {
        SetError(error, ReadFailureToError());
        return false;
    }
    SetError(error, RpcError::OK);
    return true;
}

bool RpcCodec::readFrame(Stream::ptr stream, RpcFrame &frame,
                         const RpcOptions &options, RpcError *error)
{
    if (!stream)
    {
        SetError(error, RpcError::CLOSED);
        return false;
    }

    char header[RPC_HEADER_SIZE];
    int rt = stream->readFixSize(header, RPC_HEADER_SIZE);
    if (rt != (int)RPC_HEADER_SIZE)
    {
        SetError(error, ReadFailureToError());
        return false;
    }

    uint16_t magic = ReadUint16(header);
    if (magic != RPC_MAGIC)
    {
        SetError(error, RpcError::PROTOCOL_ERROR);
        return false;
    }
    uint8_t version = (uint8_t)header[2];
    if (version != RPC_VERSION)
    {
        SetError(error, RpcError::PROTOCOL_ERROR);
        return false;
    }

    uint8_t type = (uint8_t)header[3];
    if (type != (uint8_t)RpcFrameType::REQUEST &&
        type != (uint8_t)RpcFrameType::RESPONSE)
    {
        SetError(error, RpcError::PROTOCOL_ERROR);
        return false;
    }

    uint32_t body_len = ReadUint32(header + 14);
    if (body_len > options.max_body_size)
    {
        SetError(error, RpcError::RESOURCE_EXHAUSTED);
        return false;
    }

    frame.magic = magic;
    frame.version = version;
    frame.type = (RpcFrameType)type;
    frame.flags = ReadUint16(header + 4);
    frame.sequence = ReadUint64(header + 6);
    frame.body.clear();
    if (body_len > 0)
    {
        frame.body.resize(body_len);
        rt = stream->readFixSize(&frame.body[0], body_len);
        if (rt != (int)body_len)
        {
            SetError(error, ReadFailureToError());
            return false;
        }
    }
    SetError(error, RpcError::OK);
    return true;
}

bool RpcCodec::encodeRequest(const RpcRequest &request, std::string &body,
                             std::string *error)
{
    try
    {
        ByteArray ba;
        ba.writeStringVint(request.service);
        ba.writeStringVint(request.method);
        ba.writeStringVint(request.payload);
        body = ByteArrayToString(ba);
        return true;
    }
    catch (const std::exception &ex)
    {
        SetStringError(error, ex.what());
        return false;
    }
}

bool RpcCodec::decodeRequest(const std::string &body, RpcRequest &request,
                             std::string *error)
{
    try
    {
        ByteArray ba(body.size() + 1);
        ba.write(body.data(), body.size());
        ba.setPosition(0);
        request.service = ba.readStringVint();
        request.method = ba.readStringVint();
        request.payload = ba.readStringVint();
        if (ba.getReadSize() != 0)
        {
            SetStringError(error, "trailing request bytes");
            return false;
        }
        return true;
    }
    catch (const std::exception &ex)
    {
        SetStringError(error, ex.what());
        return false;
    }
}

bool RpcCodec::encodeResponse(const RpcResponse &response, std::string &body,
                              std::string *error)
{
    try
    {
        ByteArray ba;
        ba.writeInt32((int32_t)response.error);
        ba.writeStringVint(response.error_message);
        ba.writeStringVint(response.payload);
        body = ByteArrayToString(ba);
        return true;
    }
    catch (const std::exception &ex)
    {
        SetStringError(error, ex.what());
        return false;
    }
}

bool RpcCodec::decodeResponse(const std::string &body, RpcResponse &response,
                              std::string *error)
{
    try
    {
        ByteArray ba(body.size() + 1);
        ba.write(body.data(), body.size());
        ba.setPosition(0);
        response.error = (RpcError)ba.readInt32();
        response.error_message = ba.readStringVint();
        response.payload = ba.readStringVint();
        if (ba.getReadSize() != 0)
        {
            SetStringError(error, "trailing response bytes");
            return false;
        }
        return true;
    }
    catch (const std::exception &ex)
    {
        SetStringError(error, ex.what());
        return false;
    }
}

bool RpcServiceRegistry::registerHandler(const std::string &service,
                                         const std::string &method,
                                         RpcHandler handler)
{
    if (!validName(service) || !validName(method) || !handler)
    {
        return false;
    }
    RWMutex::WriteLock lock(m_mutex);
    std::string key = makeKey(service, method);
    if (m_handlers.find(key) != m_handlers.end())
    {
        return false;
    }
    m_handlers[key] = handler;
    return true;
}

bool RpcServiceRegistry::unregisterHandler(const std::string &service,
                                           const std::string &method)
{
    RWMutex::WriteLock lock(m_mutex);
    return m_handlers.erase(makeKey(service, method)) > 0;
}

bool RpcServiceRegistry::hasHandler(const std::string &service,
                                    const std::string &method) const
{
    RWMutex::ReadLock lock(m_mutex);
    return m_handlers.find(makeKey(service, method)) != m_handlers.end();
}

RpcResponse RpcServiceRegistry::dispatch(const RpcRequest &request,
                                         RpcContext &ctx) const
{
    RpcHandler handler;
    {
        RWMutex::ReadLock lock(m_mutex);
        auto it = m_handlers.find(makeKey(request.service, request.method));
        if (it == m_handlers.end())
        {
            return RpcResponse::Error(request.sequence, RpcError::NOT_FOUND,
                                      "rpc method not found");
        }
        handler = it->second;
    }

    try
    {
        RpcResponse response = handler(request, ctx);
        response.sequence = request.sequence;
        return response;
    }
    catch (const std::exception &ex)
    {
        SYLAR_LOG_ERROR(g_logger) << "rpc handler exception service="
                                  << request.service << " method="
                                  << request.method << " error=" << ex.what();
        return RpcResponse::Error(request.sequence, RpcError::INTERNAL,
                                  ex.what());
    }
    catch (...)
    {
        SYLAR_LOG_ERROR(g_logger) << "rpc handler unknown exception service="
                                  << request.service << " method="
                                  << request.method;
        return RpcResponse::Error(request.sequence, RpcError::INTERNAL,
                                  "unknown handler exception");
    }
}

size_t RpcServiceRegistry::size() const
{
    RWMutex::ReadLock lock(m_mutex);
    return m_handlers.size();
}

void RpcServiceRegistry::clear()
{
    RWMutex::WriteLock lock(m_mutex);
    m_handlers.clear();
}

bool RpcServiceRegistry::validName(const std::string &name)
{
    return !name.empty() && name.find('.') == std::string::npos;
}

std::string RpcServiceRegistry::makeKey(const std::string &service,
                                        const std::string &method)
{
    return service + "." + method;
}

bool RpcInterceptor::before(const RpcRequest &request, RpcResponse &response,
                            RpcContext &ctx)
{
    (void)request;
    (void)response;
    (void)ctx;
    return true;
}

void RpcInterceptor::after(const RpcRequest &request, const RpcResponse &response,
                           RpcContext &ctx)
{
    (void)request;
    (void)response;
    (void)ctx;
}

FunctionRpcInterceptor::FunctionRpcInterceptor(Before before, After after)
    : m_before(before), m_after(after)
{
}

bool FunctionRpcInterceptor::before(const RpcRequest &request,
                                    RpcResponse &response, RpcContext &ctx)
{
    return m_before ? m_before(request, response, ctx) : true;
}

void FunctionRpcInterceptor::after(const RpcRequest &request,
                                   const RpcResponse &response, RpcContext &ctx)
{
    if (m_after)
    {
        m_after(request, response, ctx);
    }
}

RpcServer::RpcServer(IOManager *worker, IOManager *accept_worker)
    : TcpServer(worker, accept_worker),
      m_registry(new RpcServiceRegistry),
      m_codec(new RpcCodec),
      m_options(RpcOptions::FromConfig())
{
    m_type = "rpc";
    setName("sylar/rpc/1.0.0");
}

RpcServiceRegistry::ptr RpcServer::getRegistry() const
{
    Mutex::Lock lock(m_mutex);
    return m_registry;
}

void RpcServer::setRegistry(RpcServiceRegistry::ptr registry)
{
    if (!registry)
    {
        return;
    }
    Mutex::Lock lock(m_mutex);
    m_registry = registry;
}

void RpcServer::setCodec(IRpcCodec::ptr codec)
{
    if (!codec)
    {
        return;
    }
    Mutex::Lock lock(m_mutex);
    m_codec = codec;
}

IRpcCodec::ptr RpcServer::getCodec() const
{
    Mutex::Lock lock(m_mutex);
    return m_codec;
}

void RpcServer::setOptions(const RpcOptions &options)
{
    RpcOptions normalized = options;
    normalized.normalize();
    Mutex::Lock lock(m_mutex);
    m_options = normalized;
}

RpcOptions RpcServer::getOptions() const
{
    Mutex::Lock lock(m_mutex);
    return m_options;
}

void RpcServer::addInterceptor(RpcInterceptor::ptr interceptor)
{
    if (!interceptor)
    {
        return;
    }
    Mutex::Lock lock(m_mutex);
    m_interceptors.push_back(interceptor);
}

void RpcServer::addInterceptor(FunctionRpcInterceptor::Before before,
                               FunctionRpcInterceptor::After after)
{
    addInterceptor(RpcInterceptor::ptr(new FunctionRpcInterceptor(before, after)));
}

void RpcServer::clearInterceptors()
{
    Mutex::Lock lock(m_mutex);
    m_interceptors.clear();
}

RpcResponse RpcServer::handleRequest(const RpcRequest &request, RpcContext &ctx)
{
    RpcServiceRegistry::ptr registry;
    std::vector<RpcInterceptor::ptr> interceptors;
    {
        Mutex::Lock lock(m_mutex);
        registry = m_registry;
        interceptors = m_interceptors;
    }

    RpcResponse response;
    response.sequence = request.sequence;
    size_t before_count = 0;
    try
    {
        for (; before_count < interceptors.size(); ++before_count)
        {
            if (!interceptors[before_count]->before(request, response, ctx))
            {
                response.sequence = request.sequence;
                for (size_t i = 0; i <= before_count; ++i)
                {
                    interceptors[i]->after(request, response, ctx);
                }
                return response;
            }
        }
        response = registry->dispatch(request, ctx);
    }
    catch (const std::exception &ex)
    {
        response = RpcResponse::Error(request.sequence, RpcError::INTERNAL,
                                      ex.what());
    }
    catch (...)
    {
        response = RpcResponse::Error(request.sequence, RpcError::INTERNAL,
                                      "unknown interceptor exception");
    }

    for (size_t i = 0; i < before_count; ++i)
    {
        try
        {
            interceptors[i]->after(request, response, ctx);
        }
        catch (const std::exception &ex)
        {
            SYLAR_LOG_ERROR(g_logger) << "rpc interceptor after exception "
                                      << ex.what();
        }
        catch (...)
        {
            SYLAR_LOG_ERROR(g_logger) << "rpc interceptor after unknown exception";
        }
    }
    return response;
}

void RpcServer::handleClient(Socket::ptr client)
{
    SocketStream::ptr stream(new SocketStream(client, true));
    std::string peer = client && client->getRemoteAddress()
                           ? client->getRemoteAddress()->toString()
                           : "";

    while (stream->isConnected())
    {
        IRpcCodec::ptr codec;
        RpcOptions options;
        {
            Mutex::Lock lock(m_mutex);
            codec = m_codec;
            options = m_options;
        }
        // TcpServer 默认读超时较长；RPC 停止或客户端断开时如果继续沿用默认值，
        // 测试和服务下线可能被阻塞读拖住。这里每轮读帧前应用 RPC 自己的调用超时。
        client->setRecvTimeout(options.call_timeout_ms);
        client->setSendTimeout(options.call_timeout_ms);

        RpcFrame frame;
        RpcError error = RpcError::OK;
        if (!codec->readFrame(stream, frame, options, &error))
        {
            if (error != RpcError::CLOSED && error != RpcError::TIMEOUT)
            {
                SYLAR_LOG_ERROR(g_logger) << "rpc read frame failed peer="
                                          << peer << " error="
                                          << RpcErrorToString(error);
            }
            if (options.close_on_protocol_error ||
                error == RpcError::CLOSED ||
                error == RpcError::TIMEOUT)
            {
                break;
            }
            continue;
        }

        if (frame.type != RpcFrameType::REQUEST)
        {
            RpcResponse response = RpcResponse::Error(
                frame.sequence, RpcError::PROTOCOL_ERROR,
                "server expected request frame");
            writeResponse(stream, response, codec);
            if (options.close_on_protocol_error)
            {
                break;
            }
            continue;
        }

        RpcRequest request;
        request.sequence = frame.sequence;
        std::string codec_error;
        if (!codec->decodeRequest(frame.body, request, &codec_error))
        {
            RpcResponse response = RpcResponse::Error(
                frame.sequence, RpcError::BAD_REQUEST, codec_error);
            writeResponse(stream, response, codec);
            if (options.close_on_protocol_error)
            {
                break;
            }
            continue;
        }
        request.sequence = frame.sequence;

        RpcContext ctx;
        ctx.setPeer(peer);
        RpcResponse response = handleRequest(request, ctx);
        writeResponse(stream, response, codec);
    }
    stream->close();
}

void RpcServer::writeResponse(Stream::ptr stream, const RpcResponse &response,
                              IRpcCodec::ptr codec)
{
    std::string body;
    std::string codec_error;
    if (!codec->encodeResponse(response, body, &codec_error))
    {
        SYLAR_LOG_ERROR(g_logger) << "rpc encode response failed "
                                  << codec_error;
        return;
    }
    RpcFrame frame;
    frame.type = RpcFrameType::RESPONSE;
    frame.sequence = response.sequence;
    frame.body = body;
    RpcError write_error = RpcError::OK;
    if (!codec->writeFrame(stream, frame, &write_error))
    {
        SYLAR_LOG_ERROR(g_logger) << "rpc write response failed error="
                                  << RpcErrorToString(write_error);
    }
}

RpcClient::RpcClient()
    : m_codec(new RpcCodec),
      m_options(RpcOptions::FromConfig()),
      m_sequence(0)
{
}

RpcClient::~RpcClient()
{
    close();
}

void RpcClient::setCodec(IRpcCodec::ptr codec)
{
    if (!codec)
    {
        return;
    }
    Mutex::Lock lock(m_mutex);
    m_codec = codec;
}

void RpcClient::setOptions(const RpcOptions &options)
{
    RpcOptions normalized = options;
    normalized.normalize();
    Mutex::Lock lock(m_mutex);
    m_options = normalized;
}

RpcOptions RpcClient::getOptions() const
{
    Mutex::Lock lock(m_mutex);
    return m_options;
}

bool RpcClient::connect(Address::ptr address, uint64_t timeout_ms)
{
    if (!address)
    {
        return false;
    }
    Mutex::Lock lock(m_mutex);
    if (m_stream)
    {
        m_stream->close();
    }
    RpcOptions options = m_options;
    if (timeout_ms == (uint64_t)-1)
    {
        timeout_ms = options.connect_timeout_ms;
    }
    m_socket = Socket::CreateTCP(address);
    if (!m_socket || !m_socket->connect(address, timeout_ms))
    {
        m_socket.reset();
        m_stream.reset();
        return false;
    }
    m_socket->setRecvTimeout(options.call_timeout_ms);
    m_socket->setSendTimeout(options.call_timeout_ms);
    m_stream.reset(new SocketStream(m_socket, true));
    return true;
}

bool RpcClient::isConnected() const
{
    Mutex::Lock lock(m_mutex);
    return m_stream && m_stream->isConnected();
}

void RpcClient::close()
{
    Mutex::Lock lock(m_mutex);
    if (m_stream)
    {
        m_stream->close();
    }
    m_stream.reset();
    m_socket.reset();
}

bool RpcClient::call(const std::string &service, const std::string &method,
                     const std::string &payload, RpcResponse &response,
                     uint64_t timeout_ms)
{
    RpcRequest request;
    request.service = service;
    request.method = method;
    request.payload = payload;
    return call(request, response, timeout_ms);
}

bool RpcClient::call(const RpcRequest &request, RpcResponse &response,
                     uint64_t timeout_ms)
{
    Mutex::Lock lock(m_mutex);
    if (!m_stream || !m_stream->isConnected())
    {
        response = RpcResponse::Error(request.sequence, RpcError::CLOSED,
                                      "rpc client is closed");
        return false;
    }

    RpcOptions options = m_options;
    if (timeout_ms != (uint64_t)-1)
    {
        options.call_timeout_ms = timeout_ms;
        options.normalize();
    }
    if (m_socket)
    {
        m_socket->setRecvTimeout(options.call_timeout_ms);
        m_socket->setSendTimeout(options.call_timeout_ms);
    }

    RpcRequest call_request = request;
    call_request.sequence = ++m_sequence;

    std::string body;
    std::string codec_error;
    if (!m_codec->encodeRequest(call_request, body, &codec_error))
    {
        response = RpcResponse::Error(call_request.sequence, RpcError::BAD_REQUEST,
                                      codec_error);
        return false;
    }
    if (body.size() > options.max_body_size)
    {
        response = RpcResponse::Error(call_request.sequence,
                                      RpcError::RESOURCE_EXHAUSTED,
                                      "rpc request body too large");
        return false;
    }

    RpcFrame frame;
    frame.type = RpcFrameType::REQUEST;
    frame.sequence = call_request.sequence;
    frame.body = body;

    RpcError error = RpcError::OK;
    if (!m_codec->writeFrame(m_stream, frame, &error))
    {
        response = RpcResponse::Error(call_request.sequence, error,
                                      RpcErrorToString(error));
        return false;
    }

    RpcFrame response_frame;
    if (!m_codec->readFrame(m_stream, response_frame, options, &error))
    {
        response = RpcResponse::Error(call_request.sequence, error,
                                      RpcErrorToString(error));
        return false;
    }
    if (response_frame.type != RpcFrameType::RESPONSE ||
        response_frame.sequence != call_request.sequence)
    {
        response = RpcResponse::Error(call_request.sequence,
                                      RpcError::PROTOCOL_ERROR,
                                      "rpc response sequence mismatch");
        return false;
    }
    if (!m_codec->decodeResponse(response_frame.body, response, &codec_error))
    {
        response = RpcResponse::Error(call_request.sequence,
                                      RpcError::PROTOCOL_ERROR,
                                      codec_error);
        return false;
    }
    response.sequence = call_request.sequence;
    return response.ok();
}

} // namespace rpc
} // namespace sylar
