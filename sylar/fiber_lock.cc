#include "fiber_lock.h"
#include "log.h"
#include "macro.h"

namespace sylar {

static sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("system");

FiberMutex::FiberMutex() {
    int ret = pthread_mutex_init(&m_mutex, nullptr);
    if (ret != 0) {
        SYLAR_LOG_ERROR(g_logger) << "pthread_mutex_init failed, error=" << ret;
        abort();
    }
}

FiberMutex::~FiberMutex() {
    int ret = pthread_mutex_destroy(&m_mutex);
    if (ret != 0) {
        SYLAR_LOG_ERROR(g_logger) << "pthread_mutex_destroy failed, error=" << ret;
    }
}

void FiberMutex::lock() {
    auto current_fiber = Fiber::GetThis();
    
    // 递归锁处理
    if (m_owner == current_fiber) {
        ++m_recursive_count;
        return;
    }
    
    pthread_mutex_lock(&m_mutex);
    
    // 检查是否成功获取锁
    if (m_owner == nullptr) {
        m_owner = current_fiber;
        m_recursive_count = 1;
        pthread_mutex_unlock(&m_mutex);
        return;
    }
    
    // 锁已被其他fiber持有，将当前fiber加入等待队列
    ++m_waiting;
    m_waiters.push_back(current_fiber);
    pthread_mutex_unlock(&m_mutex);
    
    // 让出执行权
    Fiber::YieldToHold();
    
    // 当fiber被唤醒时，重新获取锁
    lock();
}

void FiberMutex::unlock() {
    auto current_fiber = Fiber::GetThis();
    
    // 检查是否是锁的持有者
    if (m_owner != current_fiber) {
        SYLAR_LOG_ERROR(g_logger) << "FiberMutex::unlock() - not owner";
        abort();
    }
    
    pthread_mutex_lock(&m_mutex);
    
    // 处理递归锁
    if (--m_recursive_count > 0) {
        pthread_mutex_unlock(&m_mutex);
        return;
    }
    
    // 没有递归调用了，释放锁
    m_owner.reset();
    m_recursive_count = 0;
    
    // 唤醒等待的fiber
    if (!m_waiters.empty()) {
        auto waiter = m_waiters.front();
        m_waiters.pop_front();
        --m_waiting;
        pthread_mutex_unlock(&m_mutex);
        waiter->swapIn();
    } else {
        pthread_mutex_unlock(&m_mutex);
    }
}

bool FiberMutex::trylock() {
    auto current_fiber = Fiber::GetThis();
    
    // 递归锁处理
    if (m_owner == current_fiber) {
        ++m_recursive_count;
        return true;
    }
    
    pthread_mutex_lock(&m_mutex);
    
    // 检查是否可以获取锁
    if (m_owner == nullptr) {
        m_owner = current_fiber;
        m_recursive_count = 1;
        pthread_mutex_unlock(&m_mutex);
        return true;
    }
    
    pthread_mutex_unlock(&m_mutex);
    return false;
}

} // namespace sylar
