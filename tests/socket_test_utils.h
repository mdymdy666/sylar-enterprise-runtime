#ifndef SYLAR_TESTS_SOCKET_TEST_UTILS_H
#define SYLAR_TESTS_SOCKET_TEST_UTILS_H

#include "../sylar/socket.h"

#include <arpa/inet.h>
#include <assert.h>
#include <atomic>
#include <string>
#include <string.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

class LocalTcpServer {
public:
    explicit LocalTcpServer(const std::string &response = "pong", int response_delay_ms = 0)
        : m_response(response)
        , m_responseDelayMs(response_delay_ms) {
        m_listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
        assert(m_listenFd >= 0);

        int val = 1;
        assert(::setsockopt(m_listenFd, SOL_SOCKET, SO_REUSEADDR, &val, sizeof(val)) == 0);

        sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;

        assert(::bind(m_listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0);
        assert(::listen(m_listenFd, SOMAXCONN) == 0);

        socklen_t len = sizeof(addr);
        assert(::getsockname(m_listenFd, reinterpret_cast<sockaddr *>(&addr), &len) == 0);
        m_port = ntohs(addr.sin_port);

        m_thread = std::thread([this]() { run(); });
    }

    ~LocalTcpServer() {
        if (m_listenFd >= 0) {
            ::close(m_listenFd);
            m_listenFd = -1;
        }
        if (m_thread.joinable()) {
            m_thread.join();
        }
    }

    uint16_t port() const { return m_port; }

private:
    void run() {
        int client = ::accept(m_listenFd, nullptr, nullptr);
        if (client < 0) {
            return;
        }

        char buf[128];
        (void)::read(client, buf, sizeof(buf));
        if (m_responseDelayMs > 0) {
            ::usleep(m_responseDelayMs * 1000);
        }
        (void)::write(client, m_response.data(), m_response.size());
        ::close(client);
    }

private:
    int m_listenFd = -1;
    uint16_t m_port = 0;
    std::string m_response;
    int m_responseDelayMs = 0;
    std::thread m_thread;
};

static bool run_socket_roundtrip(uint16_t port) {
    sylar::IPAddress::ptr addr = sylar::IPv4Address::Create("127.0.0.1", port);
    assert(addr);

    sylar::Socket::ptr sock = sylar::Socket::CreateTCP(addr);
    assert(sock);
    sock->setRecvTimeout(2000);
    sock->setSendTimeout(2000);

    if (!sock->connect(addr, 2000)) {
        return false;
    }

    const char request[] = "ping";
    if (sock->send(request, sizeof(request) - 1) != (int)sizeof(request) - 1) {
        return false;
    }

    char response[16] = {0};
    int rt = sock->recv(response, sizeof(response));
    if (rt <= 0) {
        return false;
    }
    return std::string(response, rt) == "pong";
}

#endif
