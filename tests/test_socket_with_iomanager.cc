#include "../sylar/iomanager.h"
#include "../sylar/sylar.h"
#include "socket_test_utils.h"

#include <assert.h>
#include <atomic>
#include <unistd.h>

static sylar::Logger::ptr g_logger = SYLAR_LOG_ROOT();

void test_socket_with_iomanager() {
    SYLAR_LOG_INFO(g_logger) << "test_socket_with_iomanager start";

    LocalTcpServer server("pong", 50);
    std::atomic<bool> done{false};
    std::atomic<bool> ok{false};

    sylar::IOManager iom(1, false, "socket_iom");
    iom.schedule([&]() {
        ok = run_socket_roundtrip(server.port());
        done = true;
    });

    while (!done.load()) {
        ::usleep(1000);
    }

    iom.stop();
    assert(ok.load());
    SYLAR_LOG_INFO(g_logger) << "test_socket_with_iomanager end";
}

int main() {
    test_socket_with_iomanager();
    return 0;
}
