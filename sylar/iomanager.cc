#include "iomanager.h"
#include "macro.h"
#include <unistd.h>
#include "log.h"
#include <fcntl.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/syscall.h>
namespace sylar
{
    static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("IOManagerModule");
    IOManager::FdContext::EventContext &IOManager::FdContext::getContext(IOManager::Event event)
    {
        if (event == IOManager::READ)
        {
            return this->read;
        }
        else if (event == IOManager::WRITE)
        {
            return this->write;
        }
        else
        {
            SYLAR_ASSERT2(false, "IOMnager::FdContext::getContext(): error there is no event found ");
        }
    }

    static std::ostream &operator<<(std::ostream &os, EPOLL_EVENTS events)
    {
        if (!events)
        {
            return os << "0";
        }
        bool first = true;
#define XX(E)          \
    if (events & E)    \
    {                  \
        if (!first)    \
        {              \
            os << "|"; \
        }              \
        os << #E;      \
        first = false; \
    }
        XX(EPOLLIN);
        XX(EPOLLPRI);
        XX(EPOLLOUT);
        XX(EPOLLRDNORM);
        XX(EPOLLRDBAND);
        XX(EPOLLWRNORM);
        XX(EPOLLWRBAND);
        XX(EPOLLMSG);
        XX(EPOLLERR);
        XX(EPOLLHUP);
        XX(EPOLLRDHUP);
        XX(EPOLLONESHOT);
        XX(EPOLLET);
#undef XX
        return os;
    }
    void IOManager::FdContext::resetContext(IOManager::FdContext::EventContext &event_ctx)
    {
        event_ctx.scheduler = nullptr;
        event_ctx.fiber.reset();
        event_ctx.cb = nullptr;
    }

    void IOManager::FdContext::triggerEvent(IOManager::Event event)
    {
        SYLAR_ASSERT(m_events & event);
        m_events = static_cast<Event>(m_events & ~event);
        EventContext &ctx = getContext(event);
        if (ctx.cb)
        {
            SYLAR_ASSERT(ctx.scheduler);
            ctx.scheduler->schedule(&ctx.cb);
        }
        else
        {
            SYLAR_ASSERT(ctx.scheduler);
            SYLAR_ASSERT(ctx.fiber);
            ctx.scheduler->schedule(&ctx.fiber);
        }
        resetContext(ctx);
        return;
    }

    IOManager::IOManager(size_t thread_num, bool use_caller, const std::string &name) : Scheduler(thread_num, use_caller, name)
    {
        m_epfd = epoll_create(1);
        SYLAR_ASSERT(m_epfd > 0);
        int rt = pipe(m_tickleFds);
        SYLAR_ASSERT(rt == 0);
        epoll_event event;
        memset(&event, 0, sizeof(epoll_event));
        event.events = EPOLLIN | EPOLLET;
        event.data.fd = m_tickleFds[0];
        rt = fcntl(m_tickleFds[0], F_SETFL, O_NONBLOCK);
        SYLAR_ASSERT(!rt);
        rt = fcntl(m_tickleFds[1], F_SETFL, O_NONBLOCK);
        SYLAR_ASSERT(!rt);
        rt = epoll_ctl(m_epfd, EPOLL_CTL_ADD, m_tickleFds[0], &event);
        SYLAR_ASSERT(!rt);
        contextResize(32);
        start();
    }
    IOManager::~IOManager()
    {
        stop();
        close(m_epfd);
        close(m_tickleFds[0]);
        close(m_tickleFds[1]);
        for (size_t i = 0; i < m_fdContexts.size(); ++i)
        {
            if (m_fdContexts[i])
            {
                delete m_fdContexts[i];
            }
        }
    }
    int IOManager::addEvent(size_t fd, IOManager::Event event, std::function<void()> cb)
    {
        FdContext *fd_ctx = nullptr;

        RWMutexType::ReadLock lock(m_mutex);
        if (m_fdContexts.size() > fd)
        {
            fd_ctx = m_fdContexts[fd];

            lock.unlock();
        }
        else
        {
            lock.unlock();
            RWMutexType::WriteLock lock2(m_mutex);
            contextResize(fd * 2 + 1);
            fd_ctx = m_fdContexts[fd];
        }

        Scheduler *scheduler = Scheduler::GetThis();
        if (!scheduler)
        {
            SYLAR_LOG_ERROR(g_logger) << "addEvent fd=" << fd << " event=" << event
                                      << " without scheduler";
            return -1;
        }

        FdContext::MutexType::Lock lock3(fd_ctx->mutex);
        if (SYLAR_UNLIKELY(fd_ctx->m_events & event))
        {

            SYLAR_LOG_ERROR(g_logger) << "addEvent assert id =" << fd << "event= "
                                      << event << "fd_ctx.event=" << fd_ctx->m_events;
            SYLAR_ASSERT(!(fd_ctx->m_events & event));

        }
        int op = fd_ctx->m_events ? EPOLL_CTL_MOD : EPOLL_CTL_ADD;
        epoll_event epevent;
        epevent.events = EPOLLET | event | fd_ctx->m_events;
        epevent.data.ptr = fd_ctx;
        int rt = epoll_ctl(m_epfd, op, fd, &epevent);
        if (rt)
        {
            SYLAR_LOG_ERROR(g_logger) << "epoll_ctl:" << m_epfd << ","
                                      << op << "," << fd << "," << epevent.events << "):"
                                      << rt << "(" << errno << ")" << strerror(errno) << ")";
            return -1;
        }

        ++m_pendingEventCount;
        fd_ctx->m_events = (Event)(fd_ctx->m_events | event);
        FdContext::EventContext &event_ctx = fd_ctx->getContext(event);
        SYLAR_ASSERT(!event_ctx.scheduler && !event_ctx.fiber && !event_ctx.cb);
        event_ctx.scheduler = scheduler;
        if (cb)
        {
            event_ctx.cb.swap(cb);
        }
        else
        {
            event_ctx.fiber = Fiber::GetThis();
            SYLAR_ASSERT(event_ctx.fiber->getState() == Fiber::EXEC);
        }
        return 0;
    }
    // 0 ok  -1 error
    bool IOManager::delEvent(size_t fd, IOManager::Event event)
    {

        RWMutexType::ReadLock lock(m_mutex);
        if (m_fdContexts.size() <= fd || fd < 0)
        {
            return false;
        }

        FdContext *fd_ctx = m_fdContexts[fd];
        lock.unlock();
        FdContext::MutexType::Lock lock2(fd_ctx->mutex);
        if (!(fd_ctx->m_events & event))
        {
            return false;
        }
        Event new_events = (Event)(fd_ctx->m_events & ~event);
        int op = new_events ? EPOLL_CTL_MOD : EPOLL_CTL_DEL;
        epoll_event epevent;
        epevent.events = EPOLLET | new_events;
        epevent.data.ptr = fd_ctx;
        int rt = epoll_ctl(m_epfd, op, fd, &epevent);
        if (rt)
        {
            SYLAR_LOG_ERROR(g_logger) << "epoll_ctl:" << m_epfd << "(" << ","
                                      << op << "," << fd << "," << epevent.events << "):"
                                      << rt << "(" << errno << ")" << strerror(errno) << ")";
            return false;
        }
        --m_pendingEventCount;
        fd_ctx->m_events = new_events;
        FdContext::EventContext &event_ctx = fd_ctx->getContext(event);
        fd_ctx->resetContext(event_ctx);
        return true;
    }
    bool IOManager::cancelEvent(size_t fd, IOManager::Event event)
    {
        RWMutexType::ReadLock lock(m_mutex);
        if (m_fdContexts.size() <= fd || fd < 0)
        {
            return false;
        }

        FdContext *fd_ctx = m_fdContexts[fd];
        lock.unlock();
        FdContext::MutexType::Lock lock2(fd_ctx->mutex);
        if (!(fd_ctx->m_events & event))
        {
            return false;
        }
        Event new_events = (Event)(fd_ctx->m_events & ~event);
        int op = new_events ? EPOLL_CTL_MOD : EPOLL_CTL_DEL;
        epoll_event epevent;
        epevent.events = EPOLLET | new_events;
        epevent.data.ptr = fd_ctx;
        int rt = epoll_ctl(m_epfd, op, fd, &epevent);
        if (rt)
        {
            SYLAR_LOG_ERROR(g_logger) << "epoll_ctl:" << m_epfd << "(" << ","
                                      << op << "," << fd << "," << epevent.events << "):"
                                      << rt << "(" << errno << ")" << strerror(errno) << ")";
            return false;
        }
        fd_ctx->triggerEvent(event);
        --m_pendingEventCount;
        return true;
    }
    bool IOManager::cancelAll(size_t fd)
    {
        RWMutexType::ReadLock lock(m_mutex);
        if (m_fdContexts.size() <= fd || fd < 0L)
        {
            return false;
        }

        FdContext *fd_ctx = m_fdContexts[fd];
        lock.unlock();
        FdContext::MutexType::Lock lock2(fd_ctx->mutex);
        if (!(fd_ctx->m_events))
        {
            return false;
        }
        int op = EPOLL_CTL_DEL;
        epoll_event epevent;
        epevent.events = 0;
        epevent.data.ptr = fd_ctx;
        int rt = epoll_ctl(m_epfd, op, fd, &epevent);
        if (rt)
        {
            SYLAR_LOG_ERROR(g_logger) << "epoll_ctl:" << m_epfd << "(" << ","
                                      << op << "," << fd << "," << epevent.events << "):"
                                      << rt << "(" << errno << ")" << strerror(errno) << ")";
            return false;
        }

        if (fd_ctx->m_events & READ)
        {
            // FdContext::EventContext &event_ctx = fd_ctx->getContext(READ);
            fd_ctx->triggerEvent(IOManager::READ);
            --m_pendingEventCount;
        }
        if (fd_ctx->m_events & WRITE)
        {
            // FdContext::EventContext &event_ctx = fd_ctx->getContext(WRITE);
            fd_ctx->triggerEvent(IOManager::WRITE);
            --m_pendingEventCount;
        }

        return true;
    }

    IOManager *IOManager::GetThis()
    {
        return dynamic_cast<IOManager *>(Scheduler::GetThis());
    }
    void IOManager::contextResize(size_t size)
    {
        size_t old_size = m_fdContexts.size();
        m_fdContexts.resize(size);
        for (size_t i = old_size; i < m_fdContexts.size(); ++i)
        {
            m_fdContexts[i] = new FdContext();
            m_fdContexts[i]->fd = i;
        }
    }
    void IOManager::tickle()
    {
        int rt = syscall(SYS_write, m_tickleFds[1], "6", 1);
        if (rt != 1 && errno != EAGAIN)
        {
            SYLAR_LOG_ERROR(g_logger) << "tickle write error errno=" << errno
                                      << " errstr=" << strerror(errno);
        }
    }

    bool IOManager::stopping(uint64_t &timeout)
    {
        timeout = getNextTimer();
        return timeout == ~0ull && m_pendingEventCount == 0 && Scheduler::stopping();
    }
    bool IOManager::stopping()
    {
        uint64_t timeout = 0;

        return stopping(timeout);
    }
    void IOManager::idle()
    {

        SYLAR_LOG_INFO(g_logger) << "idle";
        epoll_event *events = new epoll_event[64]();
        std::shared_ptr<epoll_event> shared_events(events, [](epoll_event *ptr)
                                                   { delete[] ptr; });
        while (true)
        {
            uint64_t next_timeout = 0;
            if (stopping(next_timeout))
            {
                SYLAR_LOG_INFO(g_logger) << "name = " << m_name << "idle stopping exit";
                break;
            }
            size_t rt = 0;

            do
            {
                static const int MAX_TIMEOUT = 1000;
                if (next_timeout != ~0ull)
                {
                    next_timeout = (int)next_timeout > MAX_TIMEOUT ? MAX_TIMEOUT : next_timeout;
                }
                else
                {
                    next_timeout = MAX_TIMEOUT;
                }
                rt = epoll_wait(m_epfd, events, 64, (int)next_timeout);
                if (rt < 0 && errno == EINTR)
                {
                }
                else
                {
                    break;
                }
            } while (true);
            std::vector<std::function<void()>> cbs;
            listExpiredCb(cbs);
            if (!cbs.empty())
            {
                schedule(cbs.begin(), cbs.end());
                cbs.clear();
            }
            for (size_t i = 0; i < rt; ++i)
            {
                epoll_event &event = events[i];
                if (event.data.fd == m_tickleFds[0])
                {
                    uint8_t dummy;
                    while (syscall(SYS_read, m_tickleFds[0], &dummy, 1) == 1)
                        ;
                    continue;
                }
                FdContext *fd_ctx = static_cast<FdContext *>(event.data.ptr);
                FdContext::MutexType::Lock lock(fd_ctx->mutex);
                if (event.events & (EPOLLERR | EPOLLHUP))
                {
                    event.events |= (EPOLLIN | EPOLLOUT);
                }
                int real_events = NONE;
                if (event.events & EPOLLIN)
                {
                    real_events |= READ;
                }
                if (event.events & EPOLLOUT)
                {
                    real_events |= WRITE;
                }
                if ((fd_ctx->m_events & real_events) == NONE)
                {
                    continue;
                }
                real_events &= fd_ctx->m_events;
                int left_events = (fd_ctx->m_events & ~real_events);
                int op = left_events ? EPOLL_CTL_MOD : EPOLL_CTL_DEL;
                event.events = EPOLLET | left_events;
                int rt2 = epoll_ctl(m_epfd, op, fd_ctx->fd, &event);
                if (rt2)
                {
                    SYLAR_LOG_ERROR(g_logger) << "epoll_ctl:" << m_epfd << "(" << ","
                                              << op << "," << fd_ctx->fd << "," << events << "):"
                                              << rt << "(" << errno << ")" << strerror(errno) << ")";
                    continue;
                }

                if (real_events & READ)
                {
                    fd_ctx->triggerEvent(READ);
                    --m_pendingEventCount;
                }
                if (real_events & WRITE)
                {
                    fd_ctx->triggerEvent(WRITE);
                    --m_pendingEventCount;
                }
            }

            Fiber::ptr cur = Fiber::GetThis();
            auto raw_ptr = cur.get();
            cur.reset();
            raw_ptr->swapOut();
        }
    }
    void IOManager::onTimeInsertedAtFront()
    {
        tickle();
    }
}
