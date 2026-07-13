#include "../sylar/scheduler.h"
#include "../sylar/iomanager.h"
#include "../sylar/log.h"

#include <iostream>

void test_task(int id) {
    SYLAR_LOG_INFO(SYLAR_INFO_LOGGER()) << "执行任务: " << id << " | 线程ID: " << sylar::GetThreadId();
    // 模拟任务耗时
    sleep(2);
    
}

int main() {
    // 创建4线程调度器
    sylar::IOManager::ptr scheduler(new sylar::IOManager(4, false, "TestScheduler"));

    sylar::IOManager::GetThis();
    // 提交100个任务，观察负载分布
    for (int i = 0; i < 100000; ++i) {
        scheduler->schedule(std::bind(test_task, i));
    }

    
    sleep(2);
    // 等待任务执行
    scheduler->stop();

    return 0;
}