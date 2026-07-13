#include "../sylar/sylar.h"

sylar::Logger::ptr g_logger = SYLAR_LOG_NAME("mytest");
void test2();
void test3();

void test_assert()
{
    SYLAR_ASSERT(false);
}
void test()
{

    test2();
}
void test2()
{
    std::string tmp_str = sylar::BackTraceToString(10, 3, " pre  ");
    auto tmp = g_logger->getAppenders();

    SYLAR_LOG_INFO(g_logger) << tmp_str;
}
void test3()
{
    SYLAR_ASSERT(false);
}
int main()
{
    SYLAR_LOG_INFO(SYLAR_INFO_LOGGER()) << "fiber test begin ()";
    test();

    return 0;
}