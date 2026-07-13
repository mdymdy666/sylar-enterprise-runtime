

#include "../sylar/fiber.h"
#include <iostream>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <chrono>
#include <macro.h>

// ========== 定义带文件/行号的日志宏 ==========
#define LOG_INFO(msg) std::cout << "[" << __FILE__ << ":" << __LINE__ << "] " << msg << std::endl;
#define LOG_INFO_FMT(fmt, ...) printf("[%s : %d ]message-->" fmt "\n",__FILE__,__LINE__,__VA_ARGS__);

// 定义线程安全的共享数据结构（用于回调函数异步传输数据）
struct ShareData
{
    // 原子变量保证线程安全，记录各回调的执行状态
    std::atomic<bool> before_swapIn_called = false;
    std::atomic<bool> after_swapIn_called = false;
    std::atomic<bool> before_swapOut_called = false;
    std::atomic<bool> after_swapOut_called = false;

    // 传输的业务数据
    std::atomic<int> transfer_value = 0;

    // 同步用的条件变量（等待协程执行完成）
    std::mutex mtx;
    std::condition_variable cv;
    bool fiber_finished = false;
};

ShareData g_share_data;

// 协程的核心执行函数
void fiber_main_func()
{
    LOG_INFO("[协程执行] 开始执行协程核心逻辑");

    // 1. 在协程执行中修改传输数据
    g_share_data.transfer_value = 100;
    LOG_INFO_FMT("[协程执行] 设置传输数据为: %d", g_share_data.transfer_value.load());

    // 2. 主动让出CPU，触发swapOut（会执行before/after_swapOut回调）

    sylar::Fiber::ptr cur = sylar::Fiber::GetThis();

    SYLAR_ASSERT(cur->m_state == sylar::Fiber::State::EXEC);
    cur->m_state = sylar::Fiber::State::HOLD;
    cur->back();

    // 3. 被重新调度后继续执行
    LOG_INFO_FMT("[协程执行] 重新被调度，当前传输数据: %d", g_share_data.transfer_value.load());
    g_share_data.transfer_value = 200;
    LOG_INFO_FMT("[协程执行] 再次修改传输数据为: %d", g_share_data.transfer_value.load());

    // 4. 标记协程执行完成
    {
        std::lock_guard<std::mutex> lock(g_share_data.mtx);
        g_share_data.fiber_finished = true;
    }
    g_share_data.cv.notify_one();
}

// 自定义回调函数 - swapIn前
void custom_before_swapIn()
{
    g_share_data.before_swapIn_called = true;
    // 在swapIn前读取当前传输数据
    LOG_INFO_FMT("[before_swapIn回调] 执行，当前传输数据: %d", g_share_data.transfer_value.load());
    // 回调中修改数据（模拟异步注入数据）
    g_share_data.transfer_value = 50;
}

// 自定义回调函数 - swapIn后
void custom_after_swapIn()
{
    g_share_data.after_swapIn_called = true;
    LOG_INFO_FMT("[after_swapIn回调] 执行，当前传输数据: %d", g_share_data.transfer_value.load());
}

// 自定义回调函数 - swapOut前
void custom_before_swapOut()
{
    g_share_data.before_swapOut_called = true;
    LOG_INFO_FMT("[before_swapOut回调] 执行，当前传输数据: %d", g_share_data.transfer_value.load());
    // 回调中读取协程修改的数据
    LOG_INFO_FMT("[before_swapOut回调] 读取到协程设置的数据: %d", g_share_data.transfer_value.load());
}

// 自定义回调函数 - swapOut后
void custom_after_swapOut()
{
    g_share_data.after_swapOut_called = true;
    LOG_INFO_FMT("[after_swapOut回调] 执行，当前传输数据: %d", g_share_data.transfer_value.load());
    // 回调中修改数据（模拟异步更新）
    g_share_data.transfer_value = 150;
}

// 测试主函数
void test_fiber_callback_data_transfer()
{
    LOG_INFO("===== 开始测试协程回调函数异步传输数据 =====");

    // 2. 创建协程实例（栈大小设为128KB，use_caller=false）
    sylar::Fiber::ptr fiber = std::make_shared<sylar::Fiber>(fiber_main_func, 8 * 1024,true);

    // 3. 设置自定义回调函数（核心：通过回调绑定数据传输逻辑）
    fiber->setBeforeSwapInCallback(custom_before_swapIn);
    fiber->setAfterSwapInCallback(custom_after_swapIn);
    fiber->setBeforeSwapOutCallback(custom_before_swapOut);
    fiber->setAfterSwapOutCallback(custom_after_swapOut);

    // 4. 手动触发协程swapIn（模拟调度器调度协程执行）
    LOG_INFO("\n--- 第一次swapIn协程 ---");
    fiber->call();

    // 5. 此时协程已执行到YieldToHold，触发swapOut后回到主线程
    LOG_INFO("\n--- 协程主动让出CPU，触发swapOut ---");

    // 6. 再次swapIn协程，让其继续执行
    LOG_INFO("\n--- 第二次swapIn协程 ---");
    fiber->call();

    // 7. 等待协程执行完成
    std::unique_lock<std::mutex> lock(g_share_data.mtx);
    g_share_data.cv.wait(lock, []()
                         { return g_share_data.fiber_finished; });

    // 8. 验证回调函数执行状态和数据传输结果
    LOG_INFO("\n===== 验证测试结果 =====");
    LOG_INFO_FMT("before_swapIn回调执行: %s", g_share_data.before_swapIn_called ? "✅ 是" : "❌ 否");
    LOG_INFO_FMT("after_swapIn回调执行: %s", g_share_data.after_swapIn_called ? "✅ 是" : "❌ 否");
    LOG_INFO_FMT("before_swapOut回调执行: %s", g_share_data.before_swapOut_called ? "✅ 是" : "❌ 否");
    LOG_INFO_FMT("after_swapOut回调执行: %s", g_share_data.after_swapOut_called ? "✅ 是" : "❌ 否");
    LOG_INFO_FMT("最终传输数据值: %d (预期: 200)", g_share_data.transfer_value.load());

    // 9. 断言验证（可选，生产环境可使用assert）
    if (g_share_data.before_swapIn_called && g_share_data.after_swapIn_called &&
        g_share_data.before_swapOut_called && g_share_data.after_swapOut_called &&
        g_share_data.transfer_value == 200)
    {
        LOG_INFO("\n🎉 测试通过：协程回调函数成功异步传输数据！");
    }
    else
    {
        LOG_INFO("\n❌ 测试失败：数据传输异常！");
    }
}

int main()
{
    // 初始化主线程的协程上下文（必须，否则Fiber::GetThis()会出错）
    sylar::Fiber::GetThis();

    // 执行测试
    test_fiber_callback_data_transfer();

    return 0;
}