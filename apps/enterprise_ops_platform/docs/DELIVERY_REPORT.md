# Enterprise Ops Platform 交付报告

日期：2026-07-08

## 交付范围

本次交付包含 `apps/enterprise_ops_platform/` 多租户供应链订单履约与风控运营平台，以及 sylar 框架侧的应用级扩展能力：

- `sylar/security`：Principal、Credential、API key、Bearer token、签名认证、RBAC 授权、安全中间件和统一 JSON 错误响应。
- `sylar/audit`：审计事件、内存/文件 sink、审计服务和 HTTP/DB/security helper。
- `sylar/metrics`：Counter、Gauge、Summary/Timer、MetricsRegistry 和 sylar 文本格式 exporter。
- `sylar/admin`：健康检查 registry 和 `/admin/health`、`/admin/metrics`、`/admin/audit/recent`。
- `sylar/governance`：限流、熔断、请求体大小限制、并发保护、TTL cache 和超时策略。
- `sylar/db/pool`：SQLite 连接池、连接 RAII、事务 guard、migration runner、慢查询审计、分页和 SQL 安全 helper。

企业应用后端真实使用 sylar HTTP/netservice、SQLite DB、ORM 元数据、RPC 风控、日志、配置、IOManager、认证授权、审计、指标和治理中间件。前端是静态 SPA，通过 `fetch` 调用真实 API。

## 源码现实核对

本报告按当前源码树进行交付核对。早期说明中曾出现过与源码状态不完全一致的描述；本文仅以当前实际源码、测试和 CMake 目标为准，不声称未实现能力。

## 应用能力

后端能力：

- 启动装配、路由注册、配置加载和模块组装。
- 登录、退出、当前用户、租户、用户、角色、权限矩阵、商品、库存、订单、风控、审计、报表、仪表盘和分析接口。
- SQLite migration 创建 tenants、users、roles、permissions、user_roles、role_permissions、api_keys、products、warehouses、inventory、orders、order_items、risk_rules、audit_events。
- 启动时幂等 seed 租户、管理员、角色、权限、商品、仓库、库存和风控规则。
- 订单状态机覆盖 preview、create、approve、reject、pay、ship；非法状态跳转会被拒绝。
- 写路径使用显式事务；库存预占、释放和发货扣减在事务内完成。

前端能力：

- 登录、仪表盘、订单中心、库存中心、用户权限、权限矩阵、风控规则、审计日志、系统健康与指标、报表和运营分析。
- token 保存、请求封装、错误提示、筛选、表单提交、状态刷新和订单预检。
- 不是 landing page；打开即登录或工作台。

## 本轮审查修复

- `CMakeLists.txt`：移除 `LIB_SRC` 中重复的 `sylar/nocopyable.cc`。
- `tests/test_security.cc`：补充 Bearer token 过期和过期 token 自动清理断言。
- `apps/enterprise_ops_platform/backend/tests/test_enterprise_ops_app.cc`：补充 `ops` 用户对商品、角色、风控规则写接口的 403 覆盖，证明写接口存在细粒度权限控制。
- `apps/enterprise_ops_platform/config/enterprise_ops.yml`：增加中文安全提示，说明默认配置仅用于本地验证。
- `sylar/rpc/rpc.cc`：RPC server 端在阻塞读帧前应用 `RpcOptions::call_timeout_ms` 到 socket 收发超时，修复 `test_rpc` 在关闭阶段可能被 TcpServer 默认 120 秒读超时拖住的问题。
- 项目自有文档统一中文化，第三方许可证和 AUTHORS 未改动。

## 构建与运行

```bash
cd /path/to/sylar
cmake -S . -B build/review_verify -DSYLAR_BUILD_USER_EXAMPLES=ON
cmake --build build/review_verify -j2
LD_LIBRARY_PATH=lib:build/deps/root/usr/lib/x86_64-linux-gnu \
  ./bin/enterprise_ops_backend apps/enterprise_ops_platform/config/enterprise_ops.yml
```

前端可直接打开 `apps/enterprise_ops_platform/frontend/index.html`，或使用 `python3 -m http.server 8091 --bind 0.0.0.0` 提供静态服务。

## 验证结果

本轮在独立 Linux/WSL 构建目录中验证：

```bash
cmake -S . -B build/review_verify -DSYLAR_BUILD_USER_EXAMPLES=ON
cmake --build build/review_verify -j2
./bin/test_security
./bin/test_audit
./bin/test_metrics
./bin/test_admin
./bin/test_governance
./bin/test_db_pool
./bin/test_enterprise_ops_app
./bin/test_config_extended
./bin/test_hook
./bin/test_socket_with_iomanager
./bin/test_netservice
./bin/test_db
./bin/test_orm
./bin/test_rpc
```

最终构建和 14 项指定测试全部通过，`test_rpc` 关闭阶段卡住问题已修复并纳入复测。核心结论见 `REVIEW_REPORT.md` 和根目录 `docs/90_测试与正确性证明.md`。

## 已知边界

- 仅实现 SQLite；未实现 MySQL/Redis。
- Bearer token 存储在进程内，服务重启后失效。
- 密码哈希和签名算法是框架内简化实现，不是生产级密码学方案。
- metrics exporter 是 sylar text metrics format v1，不是完整 Prometheus 兼容格式。
- 前端是静态 SPA，未引入构建工具链。
- 当前交付以源码、测试、CMake 目标和文档为准；生产部署仍需独立安全评审。

