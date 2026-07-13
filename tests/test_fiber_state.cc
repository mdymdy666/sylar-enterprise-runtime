#include "../sylar/fiber.h"
#include "../sylar/scheduler.h"

#include <assert.h>
#include <atomic>

void test_call_back_state() {
    sylar::Fiber::GetThis();
    int step = 0;

    sylar::Fiber::ptr fiber(new sylar::Fiber([&]() {
        step = 1;
        sylar::Fiber::ResumeToHold();
        step = 2;
    }, 0, true));

    fiber->call();
    assert(step == 1);
    assert(fiber->getState() == sylar::Fiber::HOLD);

    fiber->call();
    assert(step == 2);
    assert(fiber->getState() == sylar::Fiber::TERM);
}

void test_yield_to_ready_reschedules() {
    std::atomic<int> step{0};
    sylar::Scheduler scheduler(1, false, "fiber_state");
    scheduler.start();
    scheduler.schedule([&]() {
        if (step++ == 0) {
            sylar::Fiber::YieldToReady();
        }
        step++;
    });
    scheduler.stop();
    assert(step.load() == 2);
}

int main() {
    test_call_back_state();
    test_yield_to_ready_reschedules();
    return 0;
}
