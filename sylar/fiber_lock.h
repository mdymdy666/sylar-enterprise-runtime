#ifndef SYLAR_FIBER_LOCK_H
#define SYLAR_FIBER_LOCK_H
#include "fiber.h"
#include "thread.h"
#include <pthread.h>
#include <deque>
namespace sylar
{
    class FiberMutex
    {
    public:
        typedef ScopedLockImpl<FiberMutex> Lock;
        FiberMutex();
        ~FiberMutex();
        void lock();
        void unlock();
        bool trylock();

    private:
        FiberMutex(const FiberMutex &) = delete;
        FiberMutex(FiberMutex &&) = delete;
        FiberMutex &operator=(const FiberMutex &) = delete;
        FiberMutex &operator=(FiberMutex &&) = delete;

    private:
        pthread_mutex_t m_mutex;
        std::atomic<int> m_waiting{0};
        std::deque<Fiber::ptr> m_waiters;
        Fiber::ptr m_owner;
        int m_recursive_count{0};
    };
}

#endif