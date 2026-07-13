#include "../sylar/hook.h"
#include "../sylar/iomanager.h"
#include "socket_test_utils.h"

#include <assert.h>
#include <atomic>
#include <sys/socket.h>
#include <unistd.h>

void test_hook_without_iomanager_falls_back() {
    sylar::set_hook_enable(true);
    assert(::usleep(1000) == 0);

    int fds[2];
    assert(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    assert(::write(fds[1], "a", 1) == 1);
    char c = 0;
    assert(::read(fds[0], &c, 1) == 1);
    assert(c == 'a');
    ::close(fds[0]);
    ::close(fds[1]);

    sylar::set_hook_enable(false);
}

void test_hook_socket_with_iomanager() {
    LocalTcpServer server("pong", 50);
    std::atomic<bool> done{false};
    std::atomic<bool> ok{false};

    sylar::IOManager iom(1, false, "hook_socket");
    iom.schedule([&]() {
        ok = run_socket_roundtrip(server.port());
        done = true;
    });

    while (!done.load()) {
        ::usleep(1000);
    }

    iom.stop();
    assert(ok.load());
}

int main() {
    test_hook_without_iomanager_falls_back();
    test_hook_socket_with_iomanager();
    return 0;
}
