#include "../sylar/sylar.h"

sylar::Logger::ptr g_logger = SYLAR_LOG_ROOT();

void run_in_fiber()
{
    SYLAR_LOG_INFO(g_logger) << "run_in_fiber begin";
    sylar::Fiber::ResumeToHold();
    SYLAR_LOG_INFO(g_logger) << "run_in_fiber end";
    std::shared_ptr<int> tmp = std::make_shared<int>(6);
    sylar::Fiber::ResumeToHold();
}

void test_fiber()
{

    auto ok_ = sylar::Fiber::GetThis();
    SYLAR_LOG_INFO(g_logger) << "main begin";
    SS()<< ok_.get() <<"  "; 
    sylar::Fiber::ptr fiber(new sylar::Fiber(run_in_fiber,8*1024,true));
    fiber->call();
    SYLAR_LOG_INFO(g_logger) << "main after swapin";
    fiber->call();
    SYLAR_LOG_INFO(g_logger) << "main after end";
    //fiber->call();
    
}
int main(int argc, char **argv)
{

    // sylar::Thread::SetName("666");
    // SYLAR_LOG_INFO(g_logger) << "main begin real";
    // std::vector<sylar::Thread::ptr> vecs;
    // for (size_t i = 0; i < 5; ++i)
    // {
    //     vecs.push_back(std::make_shared<sylar::Thread>(test_fiber, "thread name " + std::to_string(i)));
    // }
    // for (size_t i = 0; i < 5; ++i)
    // {
    //     vecs[i]->join();
    // }
    //SYLAR_LOG_INFO(g_logger) << "main after end real";
    test_fiber();
    return 0;
}