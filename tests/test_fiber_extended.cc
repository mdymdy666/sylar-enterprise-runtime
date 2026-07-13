#include "../sylar/fiber.h"
#include "../sylar/scheduler.h"

#include <assert.h>
#include <atomic>

void test_fiber_callbacks()
{
    sylar::Fiber::GetThis();
    int before_in = 0;
    int after_out = 0;
    int step = 0;

    sylar::Fiber::ptr fiber(new sylar::Fiber([&]() {
        step = 1;
        sylar::Fiber::ResumeToHold();
        step = 2;
    }, 0, true));
    fiber->setBeforeSwapInCallback([&]() { ++before_in; });
    fiber->setAfterSwapOutCallback([&]() { ++after_out; });

    fiber->call();
    assert(step == 1);
    assert(fiber->getState() == sylar::Fiber::HOLD);
    fiber->call();
    assert(step == 2);
    assert(fiber->getState() == sylar::Fiber::TERM);
    assert(before_in == 1);
    assert(after_out >= 1);
}

void test_scheduler_multithread()
{
    std::atomic<int> count{0};
    sylar::Scheduler scheduler(3, false, "fiber_ext");
    scheduler.start();
    for (int i = 0; i < 60; ++i)
    {
        scheduler.schedule([&]() {
            ++count;
            sylar::Fiber::YieldToReady();
            ++count;
        });
    }
    scheduler.stop();
    assert(count == 120);
}

int main()
{
    test_fiber_callbacks();
    test_scheduler_multithread();
    return 0;
}
