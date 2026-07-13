#ifndef SYLAR_IOMANAGER_H
#define SYLAR_IOMANAGER_H
#include "scheduler.h"
#include "timer.h"

#include <sys/epoll.h>
#include <sys/types.h>
#include <sys/socket.h>

namespace sylar
{
    class IOManager : public Scheduler , public TimerManager
    {
    public:
        typedef std::shared_ptr<IOManager> ptr;
        typedef RWMutex RWMutexType;
        
        enum Event
        {
            NONE = 0x0,
            READ = 0x1,
            WRITE = 0x4
        };

    private:
        struct FdContext
        {
            typedef Mutex MutexType;

            struct EventContext
            {
                Scheduler *scheduler = nullptr;
                std::shared_ptr<Fiber> fiber = nullptr;
                std::function<void()> cb;
            };
            EventContext& getContext(Event event);
            void resetContext(EventContext& event_ctx);
            void triggerEvent(Event event);

            EventContext read;  // 读事件
            EventContext write; // 写事件
            int fd=0;
            Event m_events = NONE;
            mutable MutexType mutex;
        };

    public:
        IOManager(size_t thread_num = 2, bool use_caller = false, const std::string &name = "Srne");
        ~IOManager() override;
        int addEvent(size_t fd, Event event, std::function<void()> cb = nullptr);
        static void NullFunction(){};
        // 1 ok 0 retry -1 error
        bool delEvent(size_t fd, Event event);
        bool cancelEvent(size_t fd, Event event);
        bool cancelAll(size_t fd);
        static IOManager *GetThis();

    protected:
        void tickle() override;
        bool stopping() override;
        void idle() override;

        void contextResize(size_t size);
        bool stopping(uint64_t &timeout);
        void onTimeInsertedAtFront() override;

    private:
        int m_epfd = 0;
        int m_tickleFds[2];
        std::atomic<size_t> m_pendingEventCount{0L};
        mutable RWMutexType m_mutex;
        std::vector<FdContext *> m_fdContexts;
    };

}

#endif
