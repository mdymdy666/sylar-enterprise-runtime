#include "../sylar/hook.h"
#include "../sylar/iomanager.h"
#include "../sylar/util.h"
#include "socket_test_utils.h"

#include <assert.h>
#include <atomic>
#include <unistd.h>

void test_hooked_sleep_concurrency()
{
    std::atomic<int> step{0};
    uint64_t begin = sylar::GetCurrentMS();

    sylar::IOManager iom(1, false, "hook_sleep_ext");
    iom.schedule([&]() {
        ::usleep(30000);
        step += 10;
    });
    iom.schedule([&]() {
        ::usleep(10000);
        step += 1;
    });

    while (step.load() != 11)
    {
        ::usleep(1000);
    }
    iom.stop();
    uint64_t cost = sylar::GetCurrentMS() - begin;
    assert(cost < 120);
}

void test_hooked_socket_roundtrip_extended()
{
    LocalTcpServer server("pong", 20);
    std::atomic<bool> ok{false};
    std::atomic<bool> done{false};

    sylar::IOManager iom(1, false, "hook_sock_ext");
    iom.schedule([&]() {
        ok = run_socket_roundtrip(server.port());
        done = true;
    });
    while (!done)
    {
        ::usleep(1000);
    }
    iom.stop();
    assert(ok);
}

int main()
{
    test_hooked_sleep_concurrency();
    test_hooked_socket_roundtrip_extended();
    return 0;
}
