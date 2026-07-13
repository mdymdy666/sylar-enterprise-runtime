#include "../sylar/iomanager.h"
#include "../sylar/sylar.h"
#include "socket_test_utils.h"

#include <assert.h>

static sylar::Logger::ptr g_logger = SYLAR_LOG_ROOT();

void test_socket() {
    SYLAR_LOG_INFO(g_logger) << "test_socket start";

    sylar::IOManager iom(1, false, "socket_bg");
    LocalTcpServer server("pong", 20);

    assert(run_socket_roundtrip(server.port()));

    iom.stop();
    SYLAR_LOG_INFO(g_logger) << "test_socket end";
}

int main() {
    test_socket();
    return 0;
}
