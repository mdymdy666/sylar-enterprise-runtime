#include "../sylar/fiber.h"
#include "../sylar/macro.h"
#include <iostream>
#include <cstdlib>
#include <chrono>
#include <string>
#include <atomic>

// ===================== 模拟真实业务组件 =====================
// 1. 模拟链路追踪工具（微服务必备）
class TraceIdManager {
public:
    // 线程局部存储：当前链路ID
    static thread_local std::string t_trace_id;

    // 生成随机链路ID
    static std::string GenerateTraceId() {
        static std::atomic<uint64_t> s_id{0};
        return "trace_" + std::to_string(++s_id);
    }

    // 设置当前链路ID
    static void SetCurrent(const std::string& id) {
        t_trace_id = id;
    }

    // 清空当前链路ID
    static void ClearCurrent() {
        t_trace_id = "";
    }

    // 获取当前链路ID
    static std::string GetCurrent() {
        return t_trace_id;
    }
};
thread_local std::string TraceIdManager::t_trace_id = "";

// 2. 模拟监控上报工具（生产环境必备）
class Monitor {
public:
    // 上报协程执行耗时
    static void ReportFiberCost(uint64_t fiber_id, uint64_t cost_ms) {
        std::cout << "[监控上报] 协程" << fiber_id << "执行耗时：" << cost_ms << "ms | 链路ID：" << TraceIdManager::GetCurrent() << std::endl;
    }
};

// ===================== 协程业务逻辑 =====================
// 协程执行函数：读取数据 + 模拟业务处理（带链路追踪）
void need_data() {
    // 获取当前协程的data指针
    void **fiber_data = sylar::Fiber::GetThis()->getData();
    if (fiber_data == nullptr || *fiber_data == nullptr) {
        std::cerr << "[fiber " << sylar::Fiber::GetFiberId() << "] [trace:" << TraceIdManager::GetCurrent() << "] 数据指针为空！" << std::endl;
        return;
    }

    // 解析数据并验证
    int *data = (int*)(*fiber_data);
    std::cout << "[fiber " << sylar::Fiber::GetFiberId() << "] [trace:" << TraceIdManager::GetCurrent() << "] 读取到数据：";
    for (int i = 0; i < 10; ++i) {
        std::cout << data[i] << " ";
    }
    std::cout << std::endl;

    // 模拟业务处理耗时（50ms）
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

// ===================== 测试函数 =====================
void test_fiber() {
    // 1. 创建协程（use_caller=true，匹配call()调用）
    sylar::Fiber::ptr test_fiber = std::make_shared<sylar::Fiber>(
        need_data, 
        0,  // 使用配置默认栈大小
        true // caller模式，匹配call()
    );
    uint64_t fiber_id = test_fiber->getId();

    // 2. 分配并初始化数据
    void *data_ = malloc(sizeof(int) * 10);
    int *data = (int*)data_;
    for (int i = 0; i < 10; ++i) {
        data[i] = i;
    }

    // 3. 定义回调变量（用于跨回调传递数据，比如时间戳）
    uint64_t start_ts = 0;
    std::string fiber_trace_id;

    // 4. 设置回调（核心：实现真实业务场景的生命周期管理）
    // 4.1 swapIn前：注入链路ID + 绑定数据 + 记录开始时间（核心价值：初始化）
    test_fiber->setBeforeSwapInCallback([&](){
        // 生成并绑定当前协程的链路ID（微服务追踪必备）
        fiber_trace_id = TraceIdManager::GenerateTraceId();
        TraceIdManager::SetCurrent(fiber_trace_id);
        
        // 绑定数据到协程（数据传递）
        test_fiber->setData(&data_);
        
        // 记录协程开始执行时间（耗时统计）
        start_ts = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count();

        std::cout << "[回调 before_swapIn] 协程" << fiber_id << " | 注入链路ID：" << fiber_trace_id << " | 绑定数据指针" << std::endl;
    });

    // 4.2 swapIn后：记录协程启动日志（可选，日志增强）
    test_fiber->setAfterSwapInCallback([&](){
        std::cout << "[回调 after_swapIn] 协程" << fiber_id << " | [trace:" << TraceIdManager::GetCurrent() << "] 已切入执行" << std::endl;
    });

    // 4.3 swapOut前：统计耗时 + 清理链路ID（核心价值：资源回收）
    test_fiber->setBeforeSwapOutCallback([&](){
        // 计算协程执行耗时
        uint64_t end_ts = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count();
        uint64_t cost_ms = end_ts - start_ts;

        // 上报监控数据（生产环境会发到Prometheus/ELK）
        Monitor::ReportFiberCost(fiber_id, cost_ms);

        // 清理协程数据（避免野指针）
        test_fiber->freeData();

        // 清空链路ID（避免污染下一个协程）
        TraceIdManager::ClearCurrent();

        std::cout << "[回调 before_swapOut] 协程" << fiber_id << " | 执行耗时：" << cost_ms << "ms | 已清理数据和链路ID" << std::endl;
    });

    // 4.4 swapOut后：确认切出完成（日志/监控兜底）
    test_fiber->setAfterSwapOutCallback([&](){
        std::cout << "[回调 after_swapOut] 协程" << fiber_id << " | 已切回主线程，链路ID：" << TraceIdManager::GetCurrent() << "(已清空)" << std::endl;
    });

    // 5. 执行协程（caller模式）
    std::cout << "\n===== 开始执行协程 " << fiber_id << " =====" << std::endl;
    test_fiber->call();

    // 6. 释放堆内存（最终兜底，避免泄漏）
    std::cout << "\n===== 协程" << fiber_id << "执行完毕，内存已释放 =====" << std::endl;
}

// ===================== 主函数 =====================
int main() {
    // 初始化主线程协程上下文（必须）
    sylar::Fiber::GetThis();
    test_fiber();
    return 0;
}