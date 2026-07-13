#include "calculator_service.h"
#include "../sylar/sylar.h"

#include <assert.h>
#include <atomic>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{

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

} // namespace

int main()
{
    sylar::InitUtil();

    const uint16_t port = find_free_port();
    std::atomic<bool> ready{false};

    sylar::IOManager iom(2, false, "rpc_demo");
    sylar::rpc::RpcServer::ptr server;
    iom.schedule([&]() {
        server.reset(new sylar::rpc::RpcServer);
        sylar_user::CalculatorService service;
        assert(service.registerTo(*server->getRegistry()));
        sylar::Address::ptr addr = sylar::IPv4Address::Create("127.0.0.1", port);
        assert(addr);
        assert(server->bind(addr));
        assert(server->start());
        ready = true;
    });

    while (!ready.load())
    {
        ::usleep(1000);
    }

    sylar::rpc::RpcClient client;
    sylar::Address::ptr addr = sylar::IPv4Address::Create("127.0.0.1", port);
    assert(client.connect(addr, 2000));

    sylar::rpc::RpcResponse response;
    assert(client.call("calculator", "add", "7 5", response, 2000));
    assert(response.ok());
    assert(response.payload == "12");

    assert(client.call("calculator", "sub", "7 5", response, 2000));
    assert(response.ok());
    assert(response.payload == "2");

    bool ok = client.call("calculator", "mul", "7 5", response, 2000);
    assert(!ok);
    assert(response.error == sylar::rpc::RpcError::NOT_FOUND);

    client.close();
    server->stop();
    iom.stop();
    return 0;
}
