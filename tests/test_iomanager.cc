#include "../sylar/iomanager.h"

#include <assert.h>
#include <atomic>
#include <fcntl.h>
#include <unistd.h>

void test_event_wait() {
    int fds[2];
    assert(::pipe(fds) == 0);
    assert(::fcntl(fds[0], F_SETFL, O_NONBLOCK) == 0);

    std::atomic<bool> read_done{false};
    std::atomic<bool> event_added{false};
    sylar::IOManager iom(1, false, "iom_wait");

    iom.schedule([&]() {
        int rt = sylar::IOManager::GetThis()->addEvent(fds[0], sylar::IOManager::READ, [&]() {
            char c = 0;
            assert(::read(fds[0], &c, 1) == 1);
            assert(c == 'x');
            read_done = true;
        });
        assert(rt == 0);
        event_added = true;
    });

    while (!event_added.load()) {
        ::usleep(1000);
    }
    iom.addTimer(50, [&]() { assert(::write(fds[1], "x", 1) == 1); });

    while (!read_done.load()) {
        ::usleep(1000);
    }

    iom.stop();
    ::close(fds[0]);
    ::close(fds[1]);
}

void test_event_cancel() {
    int fds[2];
    assert(::pipe(fds) == 0);
    assert(::fcntl(fds[0], F_SETFL, O_NONBLOCK) == 0);

    std::atomic<bool> cancelled{false};
    std::atomic<bool> event_added{false};
    sylar::IOManager iom(1, false, "iom_cancel");

    iom.schedule([&]() {
        int rt = sylar::IOManager::GetThis()->addEvent(fds[0], sylar::IOManager::READ, [&]() {
            cancelled = true;
        });
        assert(rt == 0);
        event_added = true;
    });

    while (!event_added.load()) {
        ::usleep(1000);
    }
    iom.addTimer(50, [&]() {
        assert(iom.cancelEvent(fds[0], sylar::IOManager::READ));
    });

    while (!cancelled.load()) {
        ::usleep(1000);
    }

    iom.stop();
    ::close(fds[0]);
    ::close(fds[1]);
}

int main() {
    test_event_wait();
    test_event_cancel();
    return 0;
}
