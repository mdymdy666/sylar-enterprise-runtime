# sylar-enterprise-runtime

一个基于 sylar 的 C++ 协程网络框架扩展项目：底层保留 Fiber、Scheduler、IOManager、hook、Socket、HTTP、DB、ORM、RPC 等基座能力；上层补充 security、audit、metrics、admin、governance、DB pool/migration 等企业级能力，并用一个前后端分离的 Enterprise Ops Platform 验证完整业务闭环。

> 推荐仓库名：`sylar-enterprise-runtime`
>
> GitHub 描述建议：`C++ coroutine network framework with enterprise security, audit, metrics, governance, SQLite migrations, RPC, and a full-stack supply-chain ops demo.`

## 面试官快速入口

| 入口 | 说明 |
|---|---|
| [docs/INTERVIEW_ENTRY.md](docs/INTERVIEW_ENTRY.md) | 面试/答辩讲解路线，一页总导航 |
| [docs/00_演示总览.md](docs/00_演示总览.md) | 3-5 分钟项目总览 |
| [docs/02_基座_协程调度_IOManager_hook.md](docs/02_基座_协程调度_IOManager_hook.md) | Fiber / Scheduler / IOManager / hook 深讲 |
| [docs/11_应用扩展_安全审计指标治理.md](docs/11_应用扩展_安全审计指标治理.md) | 企业级横切能力：安全、审计、指标、管理、治理 |
| [docs/12_应用扩展_EnterpriseOpsPlatform.md](docs/12_应用扩展_EnterpriseOpsPlatform.md) | 企业应用架构、API、状态机、前端交互 |
| [docs/90_测试与正确性证明.md](docs/90_测试与正确性证明.md) | 构建、测试和正确性边界 |
| [apps/enterprise_ops_platform/docs/RUNBOOK.md](apps/enterprise_ops_platform/docs/RUNBOOK.md) | 应用运行手册 |

## 能力结构

```mermaid
flowchart TB
  subgraph Base["sylar 基座"]
    Fiber["Fiber / Scheduler"]
    IO["IOManager / epoll / Timer / hook"]
    Net["Socket / TcpServer / HTTP / netservice"]
    Data["DB / SQLite / ORM"]
    Rpc["RPC"]
  end

  subgraph Enterprise["企业级扩展"]
    Sec["security: Principal / RBAC / token / signature"]
    Audit["audit: Memory/File sink / helper"]
    Metrics["metrics: Counter / Gauge / Summary"]
    Admin["admin: health / metrics / recent audit"]
    Gov["governance: rate limit / circuit breaker / cache"]
    Pool["db pool / transaction / migration"]
  end

  subgraph App["Enterprise Ops Platform"]
    FE["Frontend SPA"]
    API["HTTP API"]
    Biz["Auth / Order / Inventory / Risk"]
    Repo["Repository"]
    DB["SQLite"]
  end

  Fiber --> IO --> Net --> API
  Data --> Pool --> Repo --> DB
  Rpc --> Biz
  Sec --> API
  Audit --> Biz
  Metrics --> Admin
  Gov --> API
  FE --> API --> Biz --> Repo
```

## 重点亮点

- **协程网络基座**：`Fiber + Scheduler + IOManager + hook` 将 `read/recv/connect/sleep` 等阻塞风格调用接入 epoll 与 Timer，应用侧保持同步写法，底层异步调度。
- **HTTP 应用框架层**：`netservice` 提供 `Context`、`Router`、`RouteGroup`、middleware、filter、error handler，企业应用控制器直接基于它注册 API。
- **数据层增强**：SQLite 动态加载、DB 抽象、轻量 ORM、连接池、事务 guard、migration runner、慢查询审计。
- **企业级横切能力**：security、audit、metrics、admin、governance 均有源码、测试和企业应用接入点。
- **真实全栈应用验证**：`apps/enterprise_ops_platform` 包含后端、前端、配置、API 文档、运行手册和应用级测试。
- **新增 IOManager 证明测试**：`test_iomanager_socket_dual_trigger` 验证 socket hook 的 event/timer 双唤醒路径；`test_iomanager_tree_logging` 验证多个 IOManager 分工协作和日志 Appender 捕获证据。

## 企业应用业务闭环

Enterprise Ops Platform 是一个多租户供应链订单履约与风控运营平台，覆盖：

- 登录获取 Bearer token；
- 基于权限访问订单、库存、用户、角色、风控、审计、健康指标；
- 创建订单时校验租户、权限、库存、金额、风控规则；
- 普通订单进入 `APPROVED`，高风险订单进入 `PENDING_REVIEW`；
- 审核、拒绝、支付、发货和库存扣减；
- 所有关键操作写入审计，admin 可查看 health、metrics、recent audit。

## 目录

```text
sylar/                         # 框架基座与企业级扩展模块
tests/                         # 框架单元/集成测试
apps/enterprise_ops_platform/   # 前后端分离企业应用
docs/                          # 面试/答辩演示文档
config/                        # 基础配置
example/ user/                 # 原项目示例与用户示例
```

## 构建与测试

推荐在 Linux/WSL 环境构建：

```bash
cmake -S . -B build/demo_verify -DSYLAR_BUILD_USER_EXAMPLES=ON
cmake --build build/demo_verify -j2
```

如使用本地 SQLite 用户态依赖目录，可设置：

```bash
export LD_LIBRARY_PATH="$PWD/lib:$PWD/build/deps/root/usr/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
```

关键测试：

```bash
./bin/test_iomanager_socket_dual_trigger
./bin/test_iomanager_tree_logging
./bin/test_socket_with_iomanager
./bin/test_hook
./bin/test_security
./bin/test_audit
./bin/test_metrics
./bin/test_admin
./bin/test_governance
./bin/test_db_pool
./bin/test_enterprise_ops_app
./bin/test_netservice
./bin/test_db
./bin/test_orm
./bin/test_rpc
```

## Enterprise Ops Platform 运行

后端 target：

```bash
cmake --build build/demo_verify --target enterprise_ops_backend -j2
./bin/enterprise_ops_backend apps/enterprise_ops_platform/config/enterprise_ops.yml
```

前端是轻量 SPA，位于：

```text
apps/enterprise_ops_platform/frontend/index.html
```

默认本地验证账号见 [API.md](apps/enterprise_ops_platform/docs/API.md)。这些默认账号和密码只用于本地演示，生产环境必须替换。

## 已知边界

- 数据库当前完成 SQLite 可运行实现，未声称 MySQL/PostgreSQL 已实现。
- Bearer token 和 API key 管理是进程内实现，生产应接入集中式 session/token 存储。
- 密码哈希和签名算法是教学/演示级简化实现，生产应替换为成熟密码学方案。
- metrics 是清晰边界的文本导出，不是完整 Prometheus/OpenTelemetry 兼容实现。
- 当前测试覆盖功能正确性和关键集成路径，不等于长稳压测或生产级安全验证。

