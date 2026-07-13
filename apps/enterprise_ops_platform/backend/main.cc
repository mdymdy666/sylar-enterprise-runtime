#include "bootstrap/application.h"
#include "iomanager.h"
#include "log.h"

#include <iostream>
#include <signal.h>
#include <unistd.h>

/*
 * Enterprise Ops 后端启动入口。
 *
 * 阅读重点：
 * - main 只负责进程级生命周期：初始化 sylar 日志/工具、加载配置、创建 IOManager、启动应用。
 * - 真正的业务装配在 bootstrap/application.cc；这样能让集成测试直接构造 Application，
 *   不必启动真实进程和端口。
 * - accept_iom 负责接收连接，worker_iom 负责业务处理，体现 sylar 原框架 IOManager 的分工。
 */
static bool g_enterprise_ops_stop = false;

static void on_enterprise_ops_signal(int)
{
    g_enterprise_ops_stop = true;
}

int main(int argc, char **argv)
{
    sylar::InitUtil();
    SYLAR_LOG_INIT();
    signal(SIGINT, on_enterprise_ops_signal);
    signal(SIGTERM, on_enterprise_ops_signal);

    std::string config_path = "apps/enterprise_ops_platform/config/enterprise_ops.yml";
    if (argc > 1)
    {
        config_path = argv[1];
    }

    enterprise_ops::bootstrap::AppConfig config =
        enterprise_ops::bootstrap::LoadConfig(config_path);
    sylar::IOManager accept_iom(1, false, "enterprise_ops_accept");
    sylar::IOManager worker_iom(4, false, "enterprise_ops_worker");
    // 应用对象显式接收 IOManager，避免内部偷偷使用默认调度器，测试和生产启动都更可控。
    enterprise_ops::bootstrap::EnterpriseOpsApplication app(&worker_iom, &accept_iom);
    std::string error;
    if (!app.initialize(config, &error))
    {
        std::cerr << "enterprise ops initialize failed: " << error << std::endl;
        return 1;
    }

    accept_iom.schedule([&app, &config]() {
        if (!app.start())
        {
            std::cerr << "enterprise ops backend start failed" << std::endl;
            return;
        }
        std::cout << "enterprise ops backend listening on "
                  << config.host << ":" << config.port << std::endl;
    });
    while (!g_enterprise_ops_stop)
    {
        sleep(1);
    }
    app.stop();
    return 0;
}
