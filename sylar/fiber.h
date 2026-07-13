#ifndef SYLAR_FIBER_H
#define SYLAR_FIBER_H

#include <ucontext.h>
#include <memory>
#include "thread.h"
#include <stdint.h>
#include <functional>
#include <atomic>
namespace sylar
{

    class Fiber : public std::enable_shared_from_this<Fiber>
    {

    public:
        friend class Scheduler;
        typedef std::shared_ptr<Fiber> ptr;
        using CallBackFunctionType = std::function<void()>;
        enum State
        {
            INIT,
            HOLD,
            EXCEPT,
            EXEC,
            TERM,
            READY
        };

        // 状态	    英文含义	    中文解释	说明
        // INIT	    Initial	        初始状态	协程刚被创建，还未开始运行（构造函数执行完毕，但 m_cb 还没被调用）。
        // READY	Ready	        就绪状态	协程已经准备好运行，等待被调度器（scheduler）选中并切换到运行状态。
        // EXEC	    Executing	    运行状态	协程正在执行中（m_cb 函数正在运行）。
        // HOLD	    Holding     	暂停状态	协程主动暂停（比如调用 YieldToHold()），此时它让出 CPU 执行权，等待再次被唤醒。
        // EXCEPT	Exception	    异常状态	协程在执行过程中发生了未捕获的异常，导致状态变为异常。
        // TERM	    Terminated	    终止状态	协程的 m_cb 函数执行完毕，或者因异常退出，协程生命周期结束。
    private:
        Fiber();

    public:
        Fiber(std::function<void()> cb, size_t stacksize = 0, bool use_call = false);
        ~Fiber();
        static int64_t getDefaultFiberStackSize()
        {
            static const int64_t s_default_fiber_stack_size = 8 * 1024;
            return s_default_fiber_stack_size;
        }

        void reset(std::function<void()> new_cb);

        void call();

        void swapIn();

        void swapOut();

        void back();

        int32_t setData(void **data)
        {
            m_data = data;
            return 0; // 补充返回值，原代码缺少返回值会编译报错
        }
        void **getData()
        {
            return m_data;
        }
        void freeData()
        {
            if (m_data)
            {
                free(*m_data);
                *m_data = nullptr;
                m_data = nullptr;
            }
        }
        State getState() const;
        uint64_t getId() const
        {
            return m_id;
        }

        // ===================== 新增的回调函数设置/获取方法 =====================
        // 设置 swapIn 前的回调函数
        void setBeforeSwapInCallback(CallBackFunctionType cb)
        {
            m_callBacks.before_swapIn = cb;
        }

        // 获取 swapIn 前的回调函数
        CallBackFunctionType getBeforeSwapInCallback() const
        {
            return m_callBacks.before_swapIn;
        }

        // 设置 swapIn 后的回调函数
        void setAfterSwapInCallback(CallBackFunctionType cb)
        {
            m_callBacks.after_swapIn = cb;
        }

        // 获取 swapIn 后的回调函数
        CallBackFunctionType getAfterSwapInCallback() const
        {
            return m_callBacks.after_swapIn;
        }

        // 设置 swapOut 前的回调函数
        void setBeforeSwapOutCallback(CallBackFunctionType cb)
        {
            m_callBacks.before_swapOut = cb;
        }

        // 获取 swapOut 前的回调函数
        CallBackFunctionType getBeforeSwapOutCallback() const
        {
            return m_callBacks.before_swapOut;
        }

        // 设置 swapOut 后的回调函数
        void setAfterSwapOutCallback(CallBackFunctionType cb)
        {
            m_callBacks.after_swapOut = cb;
        }

        // 获取 swapOut 后的回调函数
        CallBackFunctionType getAfterSwapOutCallback() const
        {
            return m_callBacks.after_swapOut;
        }
        // ======================================================================

    public:
        struct FiberCallBack
        {
            // 四个时机的回调函数，默认绑定类的静态默认实现
            CallBackFunctionType before_swapIn = DefaultBeforeSwapIn;
            CallBackFunctionType after_swapIn = DefaultAfterSwapIn;
            CallBackFunctionType before_swapOut = DefaultBeforeSwapOut;
            CallBackFunctionType after_swapOut = DefaultAfterSwapOut;
        };

    public:
        static uint64_t GetThreadFiberId();
        static void SetThis(Fiber *f);
        static Fiber::ptr GetThis();
        static void YieldToReady();
        static void YieldToHold();
        static void ResumeToReady();
        static void ResumeToHold();
        static uint64_t TotalFibers();
        static void MainFunction();
        static void CallerMainFunction();
        static uint64_t GetFiberId();
        static void DefaultBeforeSwapIn() {}
        static void DefaultAfterSwapIn() {}
        static void DefaultBeforeSwapOut() {}
        static void DefaultAfterSwapOut() {}
        State m_state = INIT;
        void **m_data = nullptr;
        FiberCallBack m_callBacks;

        uint64_t m_id;
        uint32_t m_stacksize;
        ucontext_t m_ctx;
        void *m_stack = nullptr;
        std::function<void()> m_cb;
        bool m_useCall = false;
    };
}
#endif