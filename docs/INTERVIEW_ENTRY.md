# sylar-enterprise-runtime 面试讲解入口

这份文档用于面试/答辩时快速决定“先讲什么、打开哪个文件、用什么测试证明”。

## 一句话定位

`sylar-enterprise-runtime` 是一个 C++ 协程网络框架增强项目：用 sylar 的 Fiber、Scheduler、IOManager、hook、Socket、HTTP、DB、ORM、RPC 做基座，向上补齐安全、审计、指标、管理、治理、数据库连接池和 migration，并用 Enterprise Ops Platform 这个前后端分离企业应用验证框架能力。

## 讲解路线

```mermaid
flowchart LR
  A["1. 项目定位"] --> B["2. 协程网络基座"]
  B --> C["3. HTTP/netservice 与 DB/ORM/RPC"]
  C --> D["4. 企业级扩展"]
  D --> E["5. Enterprise Ops Platform"]
  E --> F["6. 测试与边界"]
  F --> G["7. 深入改进方向"]
```

## 推荐 15 分钟版

| 时间 | 讲什么 | 打开文件 |
|---|---|---|
| 1 分钟 | 项目结构和价值 | [README.md](../README.md) |
| 3 分钟 | Fiber/Scheduler/IOManager/hook 如何让阻塞调用协程化 | [02_基座_协程调度_IOManager_hook.md](02_基座_协程调度_IOManager_hook.md) |
| 2 分钟 | netservice 如何承载企业 HTTP API | [03_基座_日志配置网络HTTP.md](03_基座_日志配置网络HTTP.md) |
| 2 分钟 | DB pool、事务、migration、ORM、RPC | [04_基座_DB_ORM_RPC.md](04_基座_DB_ORM_RPC.md) |
| 3 分钟 | security/audit/metrics/admin/governance | [11_应用扩展_安全审计指标治理.md](11_应用扩展_安全审计指标治理.md) |
| 3 分钟 | Enterprise Ops Platform 业务闭环 | [12_应用扩展_EnterpriseOpsPlatform.md](12_应用扩展_EnterpriseOpsPlatform.md) |
| 1 分钟 | 测试证据和生产边界 | [90_测试与正确性证明.md](90_测试与正确性证明.md) |

## 必讲源码点

| 模块 | 源码 | 为什么值得讲 |
|---|---|---|
| Fiber | [sylar/fiber.h](../sylar/fiber.h) / [sylar/fiber.cc](../sylar/fiber.cc) | 用户态协程、独立栈、状态机 |
| Scheduler | [sylar/scheduler.h](../sylar/scheduler.h) / [sylar/scheduler.cc](../sylar/scheduler.cc) | 协程和回调调度，线程局部 Scheduler 归属 |
| IOManager | [sylar/iomanager.h](../sylar/iomanager.h) / [sylar/iomanager.cc](../sylar/iomanager.cc) | epoll 事件、Timer 到期、Fiber 恢复 |
| hook | [sylar/hook.cc](../sylar/hook.cc) | `read/recv/connect/sleep` 阻塞接口协程化 |
| netservice | [sylar/netservice/netservice.h](../sylar/netservice/netservice.h) | Context、Router、Middleware、Filter、ErrorHandler |
| DB pool | [sylar/db/pool.h](../sylar/db/pool.h) | 连接池、事务 guard、migration runner |
| security | [sylar/security/security.h](../sylar/security/security.h) | Principal、Credential、RBAC、token、signature |
| Enterprise app | [apps/enterprise_ops_platform/backend/bootstrap/application.h](../apps/enterprise_ops_platform/backend/bootstrap/application.h) | 应用组合根，证明模块不是孤立空壳 |

## 关键测试证据

| 测试 | 证明什么 |
|---|---|
| [test_iomanager_socket_dual_trigger.cc](../tests/test_iomanager_socket_dual_trigger.cc) | socket hook 的 epoll READ 事件唤醒和 timeout timer 唤醒都真实工作 |
| [test_iomanager_tree_logging.cc](../tests/test_iomanager_tree_logging.cc) | 多个独立 IOManager 分工协作，LogAppender 捕获任务所在 IOManager 名称 |
| [test_socket_with_iomanager.cc](../tests/test_socket_with_iomanager.cc) | socket 在 IOManager 协程中完成 roundtrip |
| [test_hook.cc](../tests/test_hook.cc) | hook fallback 与 IOManager 内 socket hook 基础路径 |
| [test_security.cc](../tests/test_security.cc) | 认证、授权、token 过期、签名、防重放 |
| [test_db_pool.cc](../tests/test_db_pool.cc) | 连接池、事务提交/回滚、migration 幂等 |
| [test_enterprise_ops_app.cc](../apps/enterprise_ops_platform/backend/tests/test_enterprise_ops_app.cc) | 登录、权限、订单、库存、风控、审计、admin 的应用闭环 |

## 面试时可以主动说明的边界

- 当前线程局部 `Scheduler::GetThis()` 不支持“外层 IOManager 工作线程再作为内层 IOManager 的 caller/root 线程”这种嵌套绑定；要做需要改 Scheduler/IOManager 核心设计。
- `test_iomanager_tree_logging` 证明的是多个独立 IOManager 的职责分派，不是嵌套主线程绑定。
- SQLite 已实现可运行路径；MySQL/PostgreSQL 是后续扩展方向。
- security/metrics 是演示级框架能力，不冒充生产级密码学或完整 Prometheus/OpenTelemetry。

## 推荐现场命令

```bash
cmake -S . -B build/interview_verify -DSYLAR_BUILD_USER_EXAMPLES=ON
cmake --build build/interview_verify --target \
  test_iomanager_socket_dual_trigger \
  test_iomanager_tree_logging \
  test_enterprise_ops_app \
  test_security test_db_pool test_rpc -j2

export LD_LIBRARY_PATH="$PWD/lib:$PWD/build/deps/root/usr/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"

./bin/test_iomanager_socket_dual_trigger
./bin/test_iomanager_tree_logging
./bin/test_enterprise_ops_app
./bin/test_security
./bin/test_db_pool
./bin/test_rpc
```

## 上传仓库前检查

```bash
git status
git ls-files | grep -E 'build/|bin/|lib/|temp/|_cleanup_quarantine' && echo "unexpected generated files"
```

推荐仓库名：`sylar-enterprise-runtime`。

