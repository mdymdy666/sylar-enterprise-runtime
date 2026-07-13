#include "../sylar/sylar.h"

sylar::Logger::ptr g_logger = SYLAR_LOG_ROOT();

// 自定义测试类：通过析构函数打印日志，验证是否执行析构（资源是否释放）
class TestDestruct {
public:
    TestDestruct(int id) : m_id(id) {
        SYLAR_LOG_INFO(g_logger) << "TestDestruct 构造 | 协程ID: " << sylar::Fiber::GetFiberId() 
                                 << " | 对象ID: " << m_id;
    }

    ~TestDestruct() {
        SYLAR_LOG_INFO(g_logger) << "TestDestruct 析构 | 协程ID: " << sylar::Fiber::GetFiberId() 
                                 << " | 对象ID: " << m_id;
    }

private:
    int m_id; // 标记对象所属的协程/序号
};

// 协程执行函数：分「正常执行」和「暂停未恢复」两种逻辑
void fiber_func(int fiber_idx, bool is_normal) {
    SYLAR_LOG_INFO(g_logger) << "协程[" << fiber_idx << "] 开始执行 | 是否正常执行: " << (is_normal ? "是" : "否");

    // 创建需要析构的对象（栈对象 + shared_ptr堆对象，覆盖不同资源类型）
    TestDestruct stack_obj(fiber_idx); // 栈对象：正常结束时自动析构，暂停时不析构
    std::shared_ptr<TestDestruct> heap_obj = std::make_shared<TestDestruct>(fiber_idx + 100); // 堆对象（智能指针）

    if (!is_normal) {
        // 异常场景：执行到此处暂停，且后续不恢复 → 暂停点后的代码永远不执行
        SYLAR_LOG_INFO(g_logger) << "协程[" << fiber_idx << "] 执行暂停（HOLD）| 后续代码/析构将无法执行";
        sylar::Fiber::ResumeToHold(); // 暂停协程，切换到HOLD状态
        // 以下代码（包括析构）永远无法执行
        SYLAR_LOG_INFO(g_logger) << "协程[" << fiber_idx << "] 暂停后恢复执行（此日志永远不会打印）";
    } else {
        // 正常场景：短暂暂停后恢复，最终执行完毕
        SYLAR_LOG_INFO(g_logger) << "协程[" << fiber_idx << "] 正常暂停（临时）";
        sylar::Fiber::ResumeToHold(); // 暂停
        SYLAR_LOG_INFO(g_logger) << "协程[" << fiber_idx << "] 恢复执行，即将结束";
    }

    // 协程结束：正常场景会执行到这里，异常场景永远到不了
    SYLAR_LOG_INFO(g_logger) << "协程[" << fiber_idx << "] 执行结束（此日志仅正常协程打印）";
}

void test_multi_fiber() {
    SYLAR_LOG_INFO(g_logger) << "主线程开始 | 主协程ID: " << sylar::Fiber::GetFiberId();
    auto main_fiber = sylar::Fiber::GetThis();

    // 多协程创建：3个协程，1个正常执行，2个暂停未恢复（模拟使用不当）
    const int fiber_count = 3;
    sylar::Fiber::ptr fibers[fiber_count];

    // 协程0：正常执行（暂停后恢复，最终执行完毕）
    fibers[0] = std::make_shared<sylar::Fiber>(std::bind(fiber_func, 0, true), 8*1024, true);
    // 协程1：异常执行（暂停后不恢复，代码/析构缺失）
    fibers[1] = std::make_shared<sylar::Fiber>(std::bind(fiber_func, 1, false), 8*1024, true);
    // 协程2：异常执行（暂停后不恢复，代码/析构缺失）
    fibers[2] = std::make_shared<sylar::Fiber>(std::bind(fiber_func, 2, false), 8*1024, true);

    // 执行协程0（正常）：call() 两次（暂停后恢复）
    SYLAR_LOG_INFO(g_logger) << "主线程调度协程[0]（正常）- 第一次call";
    fibers[0]->call(); 
    SYLAR_LOG_INFO(g_logger) << "主线程调度协程[0]（正常）- 第二次call（恢复）";
    fibers[0]->call(); 
    SYLAR_LOG_INFO(g_logger) << "协程[0] 执行完毕";

    // 执行协程1/2（异常）：仅call() 一次（暂停后不再恢复）
    SYLAR_LOG_INFO(g_logger) << "主线程调度协程[1]（异常）- 仅一次call（暂停后不恢复）";
    fibers[1]->call();
    SYLAR_LOG_INFO(g_logger) << "主线程调度协程[2]（异常）- 仅一次call（暂停后不恢复）";
    fibers[2]->call();

    SYLAR_LOG_INFO(g_logger) << "主线程结束 | 异常协程[1/2]仍处于HOLD状态，析构未执行";
}

int main(int argc, char **argv) {
    test_multi_fiber();
    return 0;
}