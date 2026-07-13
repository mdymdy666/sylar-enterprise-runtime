#include "../sylar/rpc/rpc.h"
/*
 * 学习说明：test_rpc 覆盖 RPC 帧编码、服务注册、拦截器、客户端/服务端通讯和关闭超时。
 * 如果未来该测试卡住，应优先检查 socket 超时、server stop 和 readFrame 阻塞点。
 */
#include "../sylar/sylar.h"

#include <assert.h>
#include <atomic>
#include <netinet/in.h>
#include <sstream>
#include <string.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace
{

class MemoryStream : public sylar::Stream
{
public:
    typedef std::shared_ptr<MemoryStream> ptr;

    explicit MemoryStream(const std::string &input = "")
        : m_input(input)
    {
    }

    int read(void *buffer, size_t length) override
    {
        if (m_closed)
        {
            return -1;
        }
        size_t left = m_input.size() - m_readPos;
        if (left == 0)
        {
            return 0;
        }
        size_t n = std::min(left, length);
        memcpy(buffer, m_input.data() + m_readPos, n);
        m_readPos += n;
        return (int)n;
    }

    int read(sylar::ByteArray::ptr ba, size_t length) override
    {
        std::string tmp;
        tmp.resize(length);
        int rt = read(&tmp[0], length);
        if (rt > 0)
        {
            ba->write(tmp.data(), rt);
        }
        return rt;
    }

    int write(const void *buffer, size_t length) override
    {
        if (m_closed)
        {
            return -1;
        }
        m_output.append((const char *)buffer, length);
        return (int)length;
    }

    int write(sylar::ByteArray::ptr ba, size_t length) override
    {
        std::string tmp = ba->toString();
        if (tmp.size() > length)
        {
            tmp.resize(length);
        }
        return write(tmp.data(), tmp.size());
    }

    void close() override { m_closed = true; }

    const std::string &output() const { return m_output; }

private:
    std::string m_input;
    std::string m_output;
    size_t m_readPos = 0;
    bool m_closed = false;
};

class EchoService : public sylar::rpc::RpcService
{
public:
    bool registerTo(sylar::rpc::RpcServiceRegistry &registry) override
    {
        return registry.registerHandler(
            "echo", "say",
            [](const sylar::rpc::RpcRequest &request,
               sylar::rpc::RpcContext &ctx) {
                ctx.setAttribute("handled", "1");
                return sylar::rpc::RpcResponse::Success(
                    request.sequence, "echo:" + request.payload);
            });
    }
};

class CountingCodec : public sylar::rpc::RpcCodec
{
public:
    typedef std::shared_ptr<CountingCodec> ptr;

    bool writeFrame(sylar::Stream::ptr stream,
                    const sylar::rpc::RpcFrame &frame,
                    sylar::rpc::RpcError *error) override
    {
        ++writes;
        return sylar::rpc::RpcCodec::writeFrame(stream, frame, error);
    }

    std::atomic<int> writes{0};
};

uint16_t find_free_port()
{
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    int on = 1;
    assert(::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) == 0);

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    assert(::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0);
    socklen_t len = sizeof(addr);
    assert(::getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &len) == 0);
    uint16_t port = ntohs(addr.sin_port);
    ::close(fd);
    return port;
}

sylar::Address::ptr loopback(uint16_t port)
{
    sylar::Address::ptr addr = sylar::IPv4Address::Create("127.0.0.1", port);
    assert(addr);
    return addr;
}

void test_codec_model()
{
    sylar::rpc::RpcCodec codec;
    sylar::rpc::RpcRequest request;
    request.sequence = 10;
    request.service = "svc";
    request.method = "method";
    request.payload = "payload";

    std::string body;
    std::string error;
    assert(codec.encodeRequest(request, body, &error));
    sylar::rpc::RpcRequest decoded;
    assert(codec.decodeRequest(body, decoded, &error));
    assert(decoded.service == "svc");
    assert(decoded.method == "method");
    assert(decoded.payload == "payload");

    sylar::rpc::RpcResponse response =
        sylar::rpc::RpcResponse::Error(10, sylar::rpc::RpcError::BAD_REQUEST,
                                       "bad");
    response.payload = "details";
    assert(codec.encodeResponse(response, body, &error));
    sylar::rpc::RpcResponse decoded_response;
    assert(codec.decodeResponse(body, decoded_response, &error));
    assert(decoded_response.error == sylar::rpc::RpcError::BAD_REQUEST);
    assert(decoded_response.error_message == "bad");
    assert(decoded_response.payload == "details");

    sylar::rpc::RpcFrame frame;
    frame.type = sylar::rpc::RpcFrameType::REQUEST;
    frame.sequence = 42;
    frame.body = body;
    MemoryStream::ptr output(new MemoryStream);
    sylar::rpc::RpcError rpc_error = sylar::rpc::RpcError::OK;
    assert(codec.writeFrame(output, frame, &rpc_error));

    MemoryStream::ptr input(new MemoryStream(output->output()));
    sylar::rpc::RpcFrame decoded_frame;
    sylar::rpc::RpcOptions options;
    assert(codec.readFrame(input, decoded_frame, options, &rpc_error));
    assert(decoded_frame.sequence == 42);
    assert(decoded_frame.body == body);

    std::string bad = output->output();
    bad[0] = '\0';
    MemoryStream::ptr bad_input(new MemoryStream(bad));
    assert(!codec.readFrame(bad_input, decoded_frame, options, &rpc_error));
    assert(rpc_error == sylar::rpc::RpcError::PROTOCOL_ERROR);

    std::string truncated = output->output().substr(0, 5);
    MemoryStream::ptr short_input(new MemoryStream(truncated));
    assert(!codec.readFrame(short_input, decoded_frame, options, &rpc_error));
    assert(rpc_error == sylar::rpc::RpcError::CLOSED);

    std::string oversized = output->output();
    oversized[14] = 0x7f;
    oversized[15] = (char)0xff;
    oversized[16] = (char)0xff;
    oversized[17] = (char)0xff;
    options.max_body_size = 16;
    MemoryStream::ptr over_input(new MemoryStream(oversized));
    assert(!codec.readFrame(over_input, decoded_frame, options, &rpc_error));
    assert(rpc_error == sylar::rpc::RpcError::RESOURCE_EXHAUSTED);

    assert(!codec.decodeRequest("bad", decoded, &error));
}

void test_registry_and_interceptor()
{
    sylar::rpc::RpcServiceRegistry registry;
    EchoService echo;
    assert(echo.registerTo(registry));
    assert(!echo.registerTo(registry));
    assert(registry.hasHandler("echo", "say"));
    assert(registry.size() == 1);

    sylar::rpc::RpcRequest request;
    request.sequence = 1;
    request.service = "echo";
    request.method = "say";
    request.payload = "hello";
    sylar::rpc::RpcContext ctx;
    sylar::rpc::RpcResponse response = registry.dispatch(request, ctx);
    assert(response.ok());
    assert(response.payload == "echo:hello");
    assert(ctx.getAttribute("handled") == "1");

    request.method = "missing";
    response = registry.dispatch(request, ctx);
    assert(response.error == sylar::rpc::RpcError::NOT_FOUND);

    assert(!registry.registerHandler("", "x", sylar::rpc::RpcHandler()));
    assert(registry.unregisterHandler("echo", "say"));
    assert(!registry.hasHandler("echo", "say"));

    sylar::rpc::RpcServer server;
    EchoService service;
    assert(service.registerTo(*server.getRegistry()));

    std::atomic<int> before{0};
    std::atomic<int> after{0};
    server.addInterceptor(
        [&](const sylar::rpc::RpcRequest &req, sylar::rpc::RpcResponse &rsp,
            sylar::rpc::RpcContext &rpc_ctx) {
            (void)req;
            (void)rsp;
            rpc_ctx.setAttribute("before", "1");
            ++before;
            return true;
        },
        [&](const sylar::rpc::RpcRequest &req,
            const sylar::rpc::RpcResponse &rsp,
            sylar::rpc::RpcContext &rpc_ctx) {
            (void)req;
            assert(rsp.ok());
            assert(rpc_ctx.getAttribute("before") == "1");
            ++after;
        });

    request.method = "say";
    ctx = sylar::rpc::RpcContext();
    response = server.handleRequest(request, ctx);
    assert(response.ok());
    assert(before == 1);
    assert(after == 1);

    server.clearInterceptors();
    server.addInterceptor(
        [](const sylar::rpc::RpcRequest &req, sylar::rpc::RpcResponse &rsp,
           sylar::rpc::RpcContext &rpc_ctx) {
            (void)rpc_ctx;
            rsp = sylar::rpc::RpcResponse::Error(
                req.sequence, sylar::rpc::RpcError::BAD_REQUEST, "blocked");
            return false;
        });
    response = server.handleRequest(request, ctx);
    assert(response.error == sylar::rpc::RpcError::BAD_REQUEST);
}

void test_config()
{
    auto call_timeout = sylar::Config::Lookup<uint64_t>(
        "rpc.call_timeout_ms", (uint64_t)3000, "rpc call timeout");
    auto connect_timeout = sylar::Config::Lookup<uint64_t>(
        "rpc.connect_timeout_ms", (uint64_t)3000, "rpc connect timeout");
    auto max_body = sylar::Config::Lookup<uint64_t>(
        "rpc.max_body_size", (uint64_t)(4 * 1024 * 1024),
        "rpc max body");
    auto close_on_error = sylar::Config::Lookup<bool>(
        "rpc.close_on_protocol_error", true, "rpc close on protocol error");

    call_timeout->setValue(0);
    connect_timeout->setValue(0);
    max_body->setValue(0);
    close_on_error->setValue(false);
    sylar::rpc::RpcOptions options = sylar::rpc::RpcOptions::FromConfig();
    assert(options.call_timeout_ms == 3000);
    assert(options.connect_timeout_ms == 3000);
    assert(options.max_body_size == 4 * 1024 * 1024);
    assert(!options.close_on_protocol_error);

    call_timeout->setValue(1234);
    connect_timeout->setValue(2345);
    max_body->setValue(1024);
    close_on_error->setValue(true);
    options = sylar::rpc::RpcOptions::FromConfig();
    assert(options.call_timeout_ms == 1234);
    assert(options.connect_timeout_ms == 2345);
    assert(options.max_body_size == 1024);
    assert(options.close_on_protocol_error);
}

void test_concurrent_registry()
{
    sylar::rpc::RpcServiceRegistry registry;
    assert(registry.registerHandler(
        "calc", "inc",
        [](const sylar::rpc::RpcRequest &request, sylar::rpc::RpcContext &ctx) {
            (void)ctx;
            int value = std::stoi(request.payload);
            return sylar::rpc::RpcResponse::Success(request.sequence,
                                                    std::to_string(value + 1));
        }));

    std::atomic<int> ok{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t)
    {
        threads.emplace_back([&]() {
            for (int i = 0; i < 100; ++i)
            {
                sylar::rpc::RpcRequest request;
                request.sequence = i;
                request.service = "calc";
                request.method = "inc";
                request.payload = "41";
                sylar::rpc::RpcContext ctx;
                sylar::rpc::RpcResponse rsp = registry.dispatch(request, ctx);
                if (rsp.ok() && rsp.payload == "42")
                {
                    ++ok;
                }
            }
        });
    }
    for (auto &thread : threads)
    {
        thread.join();
    }
    assert(ok == 800);
    registry.clear();
    assert(registry.size() == 0);
}

void test_client_server()
{
    const uint16_t port = find_free_port();
    std::atomic<bool> ready{false};

    sylar::IOManager iom(4, false, "rpc_test");
    sylar::rpc::RpcServer::ptr server;
    CountingCodec::ptr server_codec(new CountingCodec);

    iom.schedule([&]() {
        server.reset(new sylar::rpc::RpcServer);
        server->setCodec(server_codec);
        sylar::rpc::RpcOptions options;
        options.call_timeout_ms = 2000;
        options.connect_timeout_ms = 2000;
        options.max_body_size = 1024 * 1024;
        server->setOptions(options);
        EchoService echo;
        assert(echo.registerTo(*server->getRegistry()));
        assert(server->getRegistry()->registerHandler(
            "boom", "throw",
            [](const sylar::rpc::RpcRequest &request,
               sylar::rpc::RpcContext &ctx) -> sylar::rpc::RpcResponse {
                (void)request;
                (void)ctx;
                throw std::runtime_error("handler failed");
            }));
        assert(server->bind(loopback(port)));
        assert(server->start());
        ready = true;
    });

    while (!ready.load())
    {
        ::usleep(1000);
    }

    sylar::rpc::RpcClient client;
    CountingCodec::ptr client_codec(new CountingCodec);
    client.setCodec(client_codec);
    sylar::rpc::RpcOptions client_options;
    client_options.call_timeout_ms = 2000;
    client_options.connect_timeout_ms = 2000;
    client.setOptions(client_options);
    assert(client.connect(loopback(port), 2000));
    assert(client.isConnected());

    sylar::rpc::RpcResponse response;
    assert(client.call("echo", "say", "", response, 2000));
    assert(response.ok());
    assert(response.payload == "echo:");

    assert(client.call("echo", "say", "abc", response, 2000));
    assert(response.ok());
    assert(response.payload == "echo:abc");

    bool ok = client.call("echo", "missing", "abc", response, 2000);
    assert(!ok);
    assert(response.error == sylar::rpc::RpcError::NOT_FOUND);

    ok = client.call("boom", "throw", "", response, 2000);
    assert(!ok);
    assert(response.error == sylar::rpc::RpcError::INTERNAL);

    client.close();
    assert(!client.isConnected());
    assert(client_codec->writes >= 4);
    assert(server_codec->writes >= 4);

    server->stop();
    iom.stop();
}

void test_client_errors()
{
    sylar::rpc::RpcClient client;
    sylar::rpc::RpcResponse response;
    bool ok = client.call("missing", "method", "", response, 100);
    assert(!ok);
    assert(response.error == sylar::rpc::RpcError::CLOSED);

    sylar::rpc::RpcOptions options;
    options.max_body_size = 8;
    client.setOptions(options);
    assert(!client.connect(loopback(find_free_port()), 10));
}

} // namespace

int main()
{
    sylar::InitUtil();
    test_codec_model();
    test_registry_and_interceptor();
    test_config();
    test_concurrent_registry();
    test_client_server();
    test_client_errors();
    return 0;
}
