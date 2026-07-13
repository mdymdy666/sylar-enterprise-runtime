#include "../sylar/iomanager.h"
#include "../sylar/log.h"
#include "../sylar/sylar.h"
#include "socket_test_utils.h"

#include <assert.h>
#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("iom_tree_test");

// 这个测试不是只看 stdout，而是通过自定义 LogAppender 捕获日志内容并断言。
// root IOManager 负责任务编排；socket_event IOManager 负责 socket READ 事件路径；
// socket_timer IOManager 负责 socket recv timeout timer 路径。每个任务都把
// IOManager::GetThis()->getName() 写入日志，最后由 CaptureLogAppender 证明任务
// 确实运行在对应的 IOManager 上。

class CaptureLogAppender : public sylar::LogAppender {
public:
    typedef std::shared_ptr<CaptureLogAppender> ptr;

    void log(sylar::LogEvent::ptr event) override {
        sylar::Mutex::Lock lock(m_captureMutex);
        m_messages.push_back(event->getContent());
    }

    std::string toYamlString() override {
        return "type: CaptureLogAppender";
    }

    bool contains(const std::string &needle) {
        sylar::Mutex::Lock lock(m_captureMutex);
        for (const auto &msg : m_messages) {
            if (msg.find(needle) != std::string::npos) {
                return true;
            }
        }
        return false;
    }

    size_t countContains(const std::string &needle) {
        sylar::Mutex::Lock lock(m_captureMutex);
        size_t count = 0;
        for (const auto &msg : m_messages) {
            if (msg.find(needle) != std::string::npos) {
                ++count;
            }
        }
        return count;
    }

    std::vector<std::string> snapshot() {
        sylar::Mutex::Lock lock(m_captureMutex);
        return m_messages;
    }

private:
    sylar::Mutex m_captureMutex;
    std::vector<std::string> m_messages;
};

static uint64_t now_ms() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

static sylar::Socket::ptr connect_and_send(uint16_t port, uint64_t recv_timeout_ms) {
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

static bool wait_until_done(const std::atomic<bool> &root_done,
                            const std::atomic<bool> &event_done,
                            const std::atomic<bool> &timer_done,
                            uint64_t timeout_ms) {
    const uint64_t begin = now_ms();
    while (!root_done.load() || !event_done.load() || !timer_done.load()) {
        if (now_ms() - begin > timeout_ms) {
            return false;
        }
        ::usleep(1000);
    }
    return true;
}

void test_iomanager_tree_roles_with_log_appender() {
    g_logger->clearAppenders();
    g_logger->setLevel(sylar::LogLevel::DEBUG);
    CaptureLogAppender::ptr capture(new CaptureLogAppender);
    g_logger->addAppender(capture);

    std::atomic<bool> root_done{false};
    std::atomic<bool> event_done{false};
    std::atomic<bool> timer_done{false};
    std::atomic<bool> event_ok{false};
    std::atomic<bool> timer_ok{false};

    LocalTcpServer event_server("pong", 80);
    LocalTcpServer timer_server("late", 900);

    sylar::IOManager root(1, false, "iom_tree_root");
    sylar::IOManager event_iom(1, false, "iom_tree_socket_event");
    sylar::IOManager timer_iom(1, false, "iom_tree_socket_timer");

    root.schedule([&]() {
        sylar::IOManager *iom = sylar::IOManager::GetThis();
        assert(iom);
        SYLAR_LOG_INFO(g_logger)
            << "iom_tree role=root stage=dispatch name="
            << iom->getName();

        event_iom.schedule([&]() {
            sylar::Socket::ptr sock = connect_and_send(event_server.port(), 2000);

            char response[16] = {0};
            const uint64_t begin = now_ms();
            int rt = sock->recv(response, sizeof(response));
            const uint64_t elapsed = now_ms() - begin;
            int saved_errno = errno;
            sock->close();

            sylar::IOManager *event_current = sylar::IOManager::GetThis();
            assert(event_current);
            event_ok = rt == 4
                       && std::string(response, rt) == "pong"
                       && elapsed >= 40
                       && elapsed < 1000;

            SYLAR_LOG_INFO(g_logger)
                << "iom_tree role=socket_event stage=recv_success name="
                << event_current->getName()
                << " rt=" << rt
                << " errno=" << saved_errno
                << " elapsed_ms=" << elapsed;
            event_done = true;
        });

        timer_iom.schedule([&]() {
            sylar::Socket::ptr sock = connect_and_send(timer_server.port(), 120);

            char response[16] = {0};
            const uint64_t begin = now_ms();
            int rt = sock->recv(response, sizeof(response));
            const uint64_t elapsed = now_ms() - begin;
            int saved_errno = errno;
            sock->close();

            sylar::IOManager *timer_current = sylar::IOManager::GetThis();
            assert(timer_current);
            timer_ok = rt <= 0
                       && elapsed >= 50
                       && elapsed < 600;

            SYLAR_LOG_INFO(g_logger)
                << "iom_tree role=socket_timer stage=recv_timeout name="
                << timer_current->getName()
                << " rt=" << rt
                << " errno=" << saved_errno
                << " elapsed_ms=" << elapsed;
            timer_done = true;
        });

        SYLAR_LOG_INFO(g_logger)
            << "iom_tree role=root stage=dispatch_done name="
            << iom->getName();
        root_done = true;
    });

    assert(wait_until_done(root_done, event_done, timer_done, 5000));

    event_iom.stop();
    timer_iom.stop();
    root.stop();

    if (!event_ok.load() || !timer_ok.load()) {
        for (const auto &msg : capture->snapshot()) {
            std::cerr << "[captured] " << msg << std::endl;
        }
    }

    assert(event_ok.load());
    assert(timer_ok.load());

    assert(capture->contains("iom_tree role=root"));
    assert(capture->contains("stage=dispatch"));
    assert(capture->contains("stage=dispatch_done"));
    assert(capture->contains("name=MTrd_iom_tree_root"));
    assert(capture->countContains("name=MTrd_iom_tree_root") >= 2);

    assert(capture->contains("iom_tree role=socket_event"));
    assert(capture->contains("stage=recv_success"));
    assert(capture->contains("name=MTrd_iom_tree_socket_event"));

    assert(capture->contains("iom_tree role=socket_timer"));
    assert(capture->contains("stage=recv_timeout"));
    assert(capture->contains("name=MTrd_iom_tree_socket_timer"));
}

int main() {
    ::signal(SIGPIPE, SIG_IGN);
    test_iomanager_tree_roles_with_log_appender();
    return 0;
}
