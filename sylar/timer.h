#ifndef SYLAR_TIMER_H
#define SYLAR_TIMER_H

#include <memory>
#include "thread.h"
#include <set>
#include "util.h"


namespace sylar
{

    class TimerManager;
    class Timer : public std::enable_shared_from_this<Timer>
    {
        
    public:
    friend class TimerManager;
        typedef std::shared_ptr<Timer> ptr;
        uint64_t m_next = 0; // 精确的时间
        Timer(uint64_t ms, std::function<void()> cb, bool recurring, TimerManager *manager);
        Timer(uint64_t next);
        std::function<void()> m_cb;
        bool cancel();
        bool reset(uint64_t ms,bool from_now);
        bool refresh();

    private:
    private:
        bool m_recurring;
        uint64_t m_ms ; // 时间周期
        TimerManager *m_manager ;
    public:
        struct Comparator
        {
            bool operator()(const Timer::ptr &lhs, const Timer::ptr &rhs) const;
        };
    };
    class TimerManager
    {
        friend class Timer;

    public:
        typedef RWMutex RWMutexType;
        TimerManager();
        virtual ~TimerManager();
        Timer::ptr addTimer(uint64_t ms, std::function<void()> cb, bool recurring = false);
        Timer::ptr addConditionTimer(uint64_t ms, std::function<void()> cb, std::weak_ptr<void> weak_cond,
                                     bool recurring = false);
        uint64_t getNextTimer();
        void listExpiredCb(std::vector<std::function<void()>> &cbs);

    protected:
        virtual void onTimeInsertedAtFront() = 0;
        void addTimer(Timer::ptr val,RWMutexType::WriteLock& lock);
        bool hasTimer();

    private:
        RWMutexType m_mutex;
        std::set<Timer::ptr, Timer::Comparator> m_timers;
        bool m_tickled = false;
        bool detectClockRollover(uint64_t now_ms);
        uint64_t m_previouseTime;

    };
}

#endif