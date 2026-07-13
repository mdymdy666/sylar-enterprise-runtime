#include "scheduler.h"
#include "log.h"
#include "macro.h"
#include "hook.h"
namespace sylar
{
    static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("SchedulerModule");
    static thread_local Scheduler *t_scheduler = nullptr;
    static thread_local Fiber *t_scheduler_fiber = nullptr;

    Scheduler::Scheduler(size_t thread_num, bool use_caller, const std::string &name)
    {
        SS() << "Scheduler ()   call";
        m_name = "MTrd_" + name;
        if (use_caller)
        {
            sylar::Fiber::GetThis();
            --thread_num;
            SYLAR_ASSERT(GetThis() == nullptr);
            t_scheduler = this;
            m_rootFiber.reset(new Fiber(std::bind(&Scheduler::run, this), 16*1024, false));
            sylar::Thread::SetName(m_name);
            t_scheduler_fiber = m_rootFiber.get();
            m_rootThread = sylar::GetThreadId();
            m_threadIds.push_back(m_rootThread);
        }
        else
        {
            m_rootThread = -1;
        }
        m_threadCount = thread_num;
        SS() << "Scheduler ()  end";
    }
    Scheduler::~Scheduler()
    {
        SS() << "Scheduler::~Scheduler()  ";
        SYLAR_ASSERT(m_stopping);
        if (GetThis() == this)
        {
            t_scheduler = nullptr;
        }
    }
    Scheduler *Scheduler::GetThis()
    {
        if (t_scheduler)
        {

            return t_scheduler;
        }
        SYLAR_LOG_WARN(g_logger) << "Scheduler::GetThis() no t_scheduler ,please run Scheduler::start()";
        return nullptr;
    }
    Fiber *Scheduler::GetMainFiber()
    {
        if (t_scheduler_fiber)
        {
            return t_scheduler_fiber;
        }
        SYLAR_LOG_ERROR(g_logger) << "Scheduler::GetMainFiber() no t_scheduler ,please run Scheduler::start()";
        return nullptr;
    }
    void Scheduler::start()
    {
        SS() << "Scheduler::start()";
        MutexType::Lock lock(m_mutex);

        if (m_stopping)
        {
            SS() << "Scheduler is stopping";
            return;
        }
        m_stopping = false;

        SYLAR_ASSERT(m_threads.empty());
        m_threads.resize(m_threadCount);
        for (size_t i = 0; i < m_threadCount; ++i)
        {
            m_threads[i].reset(new Thread(std::bind(&Scheduler::run, this), m_name + "_" + std::to_string(i)));
            m_threadIds.push_back(m_threads[i]->getId());
        }
        lock.unlock();
        SS() << "Scheduler::start() end";
        // if(m_rootFiber)
        // {
        //     SS()<<"m_rootFiber before swap()";
        //     m_rootFiber->call();
        //     SS()<<"call out "<< m_rootFiber->getId();
        // }
    }
    void Scheduler::stop()
    {
        m_autoStop = true;
        if (m_rootFiber && m_threadCount == 0 && (m_rootFiber->getState() == Fiber::TERM || m_rootFiber->getState() == Fiber::INIT))
        {
            SYLAR_LOG_INFO(g_logger) << this << " stopped";
            m_stopping = true;
            if (stopping())
            {
                return;
            }
        }

        // bool exit_on_this_fiber = false;
        if (m_rootThread != -1)
        {
            SYLAR_ASSERT(GetThis() == this);
        }
        else
        {
            SYLAR_ASSERT(GetThis() != this);
        }
        m_stopping = true;
        for (size_t i = 0; i < m_threadCount; ++i)
        {
            tickle();
        }

        if (m_rootFiber)
        {
            tickle();
        }
        if (m_rootFiber)
        {
            // while (!stopping())
            // {
            //     if (m_rootFiber->getState() == Fiber::TERM || m_rootFiber->getState() == Fiber::EXCEPT)
            //     {
            //         m_rootFiber.reset(new Fiber(std::bind(&Scheduler::run, this), 0, true));
            //         SS() << "root fiber is term reset ";
            //         t_scheduler_fiber=m_rootFiber.get();
            //     }
            //     m_rootFiber->call();
            // }
            if (!stopping())
            {
                m_rootFiber->call();
            }
        }
        std::vector<Thread::ptr> thrs;
        {
            MutexType::Lock lock(m_mutex);
            thrs.swap(m_threads);
        }
        for (auto &i : thrs)
        {
            i->join();
        }
    }
    void Scheduler::run()
    {
        auto tmp_ = Fiber::GetThis();
        SYLAR_LOG_INFO(g_logger) << m_name << " Scheduler:: run ()";
        set_hook_enable(true);

        setThis();
        if (sylar::GetThreadId() != m_rootThread)
        {
            t_scheduler_fiber = Fiber::GetThis().get();
        }
        Fiber::ptr idle_fiber(new Fiber(std::bind(&Scheduler::idle, this)));
        Fiber::ptr cb_fiber;
        FiberOrTask ft;
        while (true)
        {
            ft.reset();
            bool tickle_me = false;
            bool is_active = false;
            {
                MutexType::Lock lock(m_mutex);
                auto it = m_fiberOrTasks.begin();
                while (it != m_fiberOrTasks.end())
                {
                    if (it->threadId != -1 && it->threadId != sylar::GetThreadId())
                    {
                        ++it;
                        tickle_me = true;
                        continue;
                    }
                    SYLAR_ASSERT(it->fiber || it->cb);
                    if (it->fiber && it->fiber->getState() == Fiber::EXEC)
                    {
                        ++it;
                        continue;
                    }
                    ft = *it;
                    m_fiberOrTasks.erase(it++);
                    ++m_activeThreadCount;
                    is_active = true;
                    break;
                }
                tickle_me |= it != m_fiberOrTasks.end();
            }
            if (tickle_me)
            {
                tickle();
            }
            if (ft.fiber && (ft.fiber->getState() != Fiber::TERM && ft.fiber->getState() != Fiber::EXCEPT))
            {
                ft.fiber->swapIn();
                --m_activeThreadCount;
                if (ft.fiber->getState() == Fiber::READY)
                {
                    schedule(ft.fiber);
                }
                else if (ft.fiber->getState() != Fiber::TERM && ft.fiber->getState() != Fiber::EXCEPT)
                {
                    ft.fiber->m_state = Fiber::HOLD;
                }
                ft.reset();
            }
            else if (ft.cb)
            {
                if (cb_fiber)
                {
                    cb_fiber->reset(ft.cb);
                }
                else
                {
                    cb_fiber.reset(new Fiber(ft.cb));
                }
                ft.reset();
                cb_fiber->swapIn();
                --m_activeThreadCount;
                if (cb_fiber->getState() == Fiber::READY)
                {
                    schedule(cb_fiber);
                    cb_fiber.reset();
                }
                else if (cb_fiber->getState() == Fiber::EXCEPT || cb_fiber->getState() == Fiber::TERM)
                {
                    cb_fiber->reset(nullptr);
                }
                else
                {
                    cb_fiber->m_state = Fiber::HOLD;
                    cb_fiber.reset();
                }
            }
            else
            {
                if (is_active)
                {
                    --m_activeThreadCount;
                    continue;
                }
                if (idle_fiber->getState() == Fiber::TERM)
                {
                    SYLAR_LOG_INFO(g_logger) << "idle fiber term ";
                    tickle();
                    break;
                    // continue;
                }
                ++m_idleThreadCount;
                idle_fiber->swapIn();
                --m_idleThreadCount;
                if (idle_fiber->getState() != Fiber::TERM && idle_fiber->getState() != Fiber::EXCEPT)
                {
                    idle_fiber->m_state = Fiber::HOLD;
                }
            }
        }
        SS() << "Scheduler::run () exit";
    }

    void Scheduler::setThis()
    {
        t_scheduler = this;
    }
    void Scheduler::tickle()
    {
        SYLAR_LOG_INFO(g_logger) << "tickle";
    }
    bool Scheduler::stopping()
    {
        MutexType::Lock lock(m_mutex);
        return m_autoStop && m_stopping && m_fiberOrTasks.empty() && m_activeThreadCount == 0;
    }
    void Scheduler::idle()
    {
        SYLAR_LOG_INFO(g_logger) << "idle";
        while (!stopping())
        {
            sylar::Fiber::YieldToHold();
        }
    }
    // virtual void tickle();
    // virtual bool stopping();
    // void setThis();
    // virtual void idle();

}
