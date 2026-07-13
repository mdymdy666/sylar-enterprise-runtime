#include "../sylar/iomanager.h"
#include "../sylar/sylar.h"

#include <arpa/inet.h>
#include <assert.h>
#include <atomic>
#include <chrono>
#include <signal.h>
#include <string>
#include <string.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>

static sylar::Logger::ptr g_logger = SYLAR_LOG_ROOT();

// 本测试专门覆盖 socket hook 中的双唤醒路径：
// 1. test_socket_read_event_trigger 验证 recv 遇到 EAGAIN 后注册 epoll READ，
//    服务端写入数据触发 IOManager::FdContext::triggerEvent，恢复等待 Fiber。
// 2. test_socket_read_timer_trigger 验证 recv 同时注册 READ 事件和 timeout timer，
//    服务端长时间不写时由 TimerManager::addConditionTimer 的回调取消 READ 事件，
//    再恢复等待 Fiber 并让 recv 在超时附近返回。
// 二者共同证明 hook.cc::do_io 中 IOManager::addEvent 与 timeout timer 两套机制
// 都真实作用于 socket recv，而不是只测试普通 pipe 或纯 timer。

static uint64_t now_ms() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

class DelayedTcpServer {
public:
    DelayedTcpServer(int response_delay_ms, std::string response)
        : m_responseDelayMs(response_delay_ms)
        , m_response(std::move(response)) {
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

    ~DelayedTcpServer() {
        if (m_listenFd >= 0) {
            ::shutdown(m_listenFd, SHUT_RDWR);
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

        if (!m_response.empty()) {
            (void)::send(client, m_response.data(), m_response.size(), MSG_NOSIGNAL);
        }
        ::close(client);
    }

private:
    int m_listenFd = -1;
    uint16_t m_port = 0;
    int m_responseDelayMs = 0;
    std::string m_response;
    std::thread m_thread;
};

static sylar::Socket::ptr make_connected_socket(uint16_t port, uint64_t recv_timeout_ms) {
    sylar::IPAddress::ptr addr = sylar::IPv4Address::Create("127.0.0.1", port);
    assert(addr);

    sylar::Socket::ptr sock = sylar::Socket::CreateTCP(addr);
    assert(sock);
    assert(sock->connect(addr, 2000));
    sock->setRecvTimeout(recv_timeout_ms);
    sock->setSendTimeout(2000);
    assert(sock->getRecvTimeout() == (int64_t)recv_timeout_ms);

    const char request[] = "ping";
    assert(sock->send(request, sizeof(request) - 1) == (int)sizeof(request) - 1);
    return sock;
}

void test_socket_read_event_trigger() {
    const int server_delay_ms = 80;
    const uint64_t recv_timeout_ms = 2000;
    DelayedTcpServer server(server_delay_ms, "pong");

    std::atomic<bool> done{false};
    std::atomic<bool> ok{false};

    sylar::IOManager iom(1, false, "socket_event_trigger");
    iom.schedule([&]() {
        sylar::Socket::ptr sock = make_connected_socket(server.port(), recv_timeout_ms);

        char response[16] = {0};
        uint64_t begin = now_ms();
        int rt = sock->recv(response, sizeof(response));
        uint64_t elapsed = now_ms() - begin;
        int saved_errno = errno;
        sock->close();

        SYLAR_LOG_INFO(g_logger) << "socket event trigger recv rt=" << rt
                                 << " errno=" << saved_errno
                                 << " elapsed_ms=" << elapsed;

        ok = rt == 4
             && std::string(response, rt) == "pong"
             && elapsed >= (uint64_t)(server_delay_ms / 2)
             && elapsed < 1000;
        done = true;
    });

    while (!done.load()) {
        ::usleep(1000);
    }

    iom.stop();
    assert(ok.load());
}

void test_socket_read_timer_trigger() {
    const int server_delay_ms = 800;
    const uint64_t recv_timeout_ms = 120;
    DelayedTcpServer server(server_delay_ms, "late");

    std::atomic<bool> done{false};
    std::atomic<bool> ok{false};

    sylar::IOManager iom(1, false, "socket_timer_trigger");
    iom.schedule([&]() {
        sylar::Socket::ptr sock = make_connected_socket(server.port(), recv_timeout_ms);

        char response[16] = {0};
        uint64_t begin = now_ms();
        int rt = sock->recv(response, sizeof(response));
        uint64_t elapsed = now_ms() - begin;
        int saved_errno = errno;
        sock->close();

        SYLAR_LOG_INFO(g_logger) << "socket timer trigger recv rt=" << rt
                                 << " errno=" << saved_errno
                                 << " elapsed_ms=" << elapsed;

        ok = rt <= 0
             && elapsed >= 50
             && elapsed < 600;
        done = true;
    });

    while (!done.load()) {
        ::usleep(1000);
    }

    iom.stop();
    assert(ok.load());
}

int main() {
    ::signal(SIGPIPE, SIG_IGN);
    test_socket_read_event_trigger();
    test_socket_read_timer_trigger();
    return 0;
}
