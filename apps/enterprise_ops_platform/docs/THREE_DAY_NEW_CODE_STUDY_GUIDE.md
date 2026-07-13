# 三天读懂 sylar 新增企业级框架代码学习指南

本文帮助你学习相对最初 sylar 版本后续扩展或重点增强的代码。目标不是背文件名，而是建立一条清晰路线：从 sylar 原底座，到新增框架能力，再到 Enterprise Ops 企业应用，最后能用测试反推实现。

适合两类读者：

- 刚接触 sylar 的小白：先理解每个模块解决什么问题，再看关键调用链。
- 已读过 sylar 原框架的人：重点看新增模块如何把 log/config/thread/fiber/IOManager/http/socket 组合成应用级框架。

## 1. 学习前准备

项目核心目录：

- `sylar/`：框架源码。新增重点包括 `db`、`orm`、`netservice`、`rpc`、`security`、`audit`、`metrics`、`admin`、`governance`。
- `tests/`：框架测试。新增测试是理解接口行为的最好入口。
- `apps/enterprise_ops_platform/`：真实企业应用，包含后端、前端、配置和文档。
- `docs/`、`apps/enterprise_ops_platform/docs/`：面向评审和运行维护的说明文档。

原 sylar 基础模块简要说明：

- `log`：日志输出，新增模块大量用它记录错误和关键状态。
- `config`：配置中心，RPC、netservice、SQLite 路径等会从配置读取默认值。
- `thread/fiber/scheduler/IOManager`：协程与 IO 调度底座，HTTP 服务和 RPC server/client 都依赖它。
- `socket/http/tcp_server`：网络和 HTTP 基础能力，`netservice` 和 `rpc` 是在其上继续封装。

新增模块总览：

- DB / SQLite / ORM / DB pool：把 sylar 推向可持久化应用。
- netservice：把底层 HTTP servlet 包装成应用路由、中间件和上下文模型。
- RPC：提供轻量服务间调用能力。
- security：认证、授权、token、签名、防重放。
- audit：关键操作审计和最近事件查询。
- metrics/admin：指标、健康检查和管理端路由。
- governance：限流、熔断、并发保护、请求体限制、TTL cache。
- Enterprise Ops：用供应链订单履约与风控业务验证所有能力。

推荐构建命令：

```bash
cd /path/to/sylar
cmake -S . -B build/comment_learning_verify -DSYLAR_BUILD_USER_EXAMPLES=ON
cmake --build build/comment_learning_verify -j2
```

推荐测试命令：

```bash
export LD_LIBRARY_PATH="$PWD/lib:$PWD/build/deps/root/usr/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
./bin/test_db
./bin/test_orm
./bin/test_db_pool
./bin/test_netservice
./bin/test_rpc
./bin/test_security
./bin/test_audit
./bin/test_metrics
./bin/test_admin
./bin/test_governance
./bin/test_enterprise_ops_app
```

如何阅读 `.h`、`.cc`、测试文件：

- 先读 `.h` 顶部模块说明，回答“它解决什么问题”。
- 再读类注释和 public 方法，回答“调用者能拿它做什么”。
- 然后读 `.cc` 中关键分支，尤其是锁、事务、错误处理和资源释放。
- 最后读测试，确认你的理解能被断言证明。

如何用测试反推实现：

- 找测试中的第一个断言，看它依赖哪个 public API。
- 回到 `.h` 找 API 的职责，再进 `.cc` 看状态变化。
- 对失败路径尤其要看：返回码、错误字符串、rollback、401/403、超时。

## 2. 新增模块总架构图

```mermaid
flowchart TD
  Browser["前端 SPA\nindex.html/styles.css/app.js"] --> API["HTTP API /api/* /admin/*"]
  API --> Net["sylar/netservice\nContext Router Middleware"]
  Net --> Sec["sylar/security\nBearer/RBAC/Signature"]
  Net --> Gov["sylar/governance\n限流/熔断/并发/Body"]
  Net --> Ctl["Enterprise Controllers"]
  Ctl --> Svc["Enterprise Services\n订单/库存/风控/权限/审计"]
  Svc --> Repo["EnterpriseRepository"]
  Repo --> Pool["sylar/db/pool\n连接池/事务/migration"]
  Pool --> SQLite["sylar/db/sqlite\n动态加载 SQLite"]
  Svc --> Audit["sylar/audit"]
  Net --> Metrics["sylar/metrics"]
  API --> Admin["sylar/admin\nhealth metrics audit"]
  Svc --> RPC["sylar/rpc\n风控服务演示"]
  Net --> Base["sylar 原底座\nlog/config/thread/fiber/IOManager/http/socket"]
  RPC --> Base
  SQLite --> Base
```

## 3. 新增模块清单

DB / SQLite / ORM / DB pool：

- 做了什么：提供数据库接口、SQLite 实现、轻量 ORM、连接池、事务、migration、慢查询审计、分页排序 helper。
- 为什么需要：企业应用必须持久化用户、角色、库存、订单和审计。
- 如何实现：`db.h` 定义接口；`sqlite.cc` 动态加载 SQLite；`pool.cc` 管理连接和事务；`orm.cc` 生成基础 SQL。
- 对接下层：log、config、Mutex、SQLite 动态库。
- 提供上层：EnterpriseRepository、test_db、test_orm、test_db_pool。
- 关键类：`Connection`、`Statement`、`ResultSet`、`SQLiteConnection`、`SQLiteConnectionPool`、`TransactionGuard`、`MigrationRunner`、`Mapper`。
- 学习难点：动态加载、事务回滚、migration 幂等、SQL 安全允许列表。

netservice：

- 做了什么：应用级 HTTP 服务封装。
- 为什么需要：原 HTTP 层不够适合复杂业务路由和中间件组合。
- 如何实现：`Context` 保存请求状态，`Router` 做路径匹配，`HttpService` 串 middleware/filter/error handler。
- 对接下层：http/http_server、IOManager、config。
- 提供上层：security、audit、admin、governance、企业 controllers。
- 关键类：`Context`、`Router`、`RouteGroup`、`HttpService`。
- 学习难点：中间件顺序、路由参数、测试如何不启动端口。

RPC：

- 做了什么：轻量二进制请求/响应 RPC。
- 为什么需要：验证服务间调用和风控扩展点。
- 如何实现：固定帧头 + ByteArray 编码 request/response + TcpServer 读写循环。
- 对接下层：TcpServer、SocketStream、IOManager、config。
- 提供上层：RiskService 演示、test_rpc。
- 关键类：`RpcCodec`、`RpcServiceRegistry`、`RpcServer`、`RpcClient`。
- 学习难点：帧边界、超时、拦截器、关闭时避免阻塞。

security：

- 做了什么：认证、授权、token、API key、签名、防重放、统一错误响应。
- 为什么需要：企业应用必须区分 admin/ops/reviewer/warehouse/finance 等角色。
- 如何实现：认证器链 + RBAC 授权器 + netservice middleware。
- 对接下层：netservice、Mutex。
- 提供上层：AuthService、controller 权限校验、admin 保护。
- 关键类：`Principal`、`Credential`、`BearerTokenAuthenticator`、`RbacAuthorizer`、`SignatureVerifier`、`SecurityMiddleware`。
- 学习难点：认证和授权分离、token 进程内状态、签名时间窗和 nonce。

audit：

- 做了什么：审计事件、内存 sink、文件 sink、HTTP/DB/security helper。
- 为什么需要：关键操作必须可追踪。
- 如何实现：`AuditService` 管理 sink，`AuditEvent` 统一字段。
- 对接下层：netservice、文件 IO、Mutex。
- 提供上层：admin 最近审计、企业 AuditLogger、慢查询审计。
- 关键类：`AuditEvent`、`MemoryAuditSink`、`FileAuditSink`、`AuditService`。
- 学习难点：锁外执行 sink、内存上限、防止敏感信息扩散。

metrics/admin：

- 做了什么：指标采集、文本导出、健康检查、管理路由。
- 为什么需要：系统需要看请求量、耗时、健康状态和最近审计。
- 如何实现：`MetricsRegistry` 管理 Counter/Gauge/Summary；`AdminRouteInstaller` 注册 `/admin/*`。
- 对接下层：netservice、audit、metrics。
- 提供上层：前端健康页、测试、运维排障。
- 关键类：`Counter`、`Gauge`、`Summary`、`Timer`、`HealthRegistry`、`AdminRouteInstaller`。
- 学习难点：文本格式不是完整 Prometheus，health check 回调不能太重。

governance：

- 做了什么：限流、熔断、并发保护、请求体限制、TTL cache、超时策略。
- 为什么需要：企业服务不能无限接受请求或让故障无限扩散。
- 如何实现：本地状态 + Mutex + netservice middleware。
- 对接下层：netservice、时间函数。
- 提供上层：EnterpriseOpsApplication middleware、test_governance。
- 关键类：`RateLimiter`、`CircuitBreaker`、`ConcurrencyLimiter`、`BodySizeLimiter`、`TtlCache`。
- 学习难点：这是单进程治理，不是分布式治理。

## 4. 第一天学习计划：框架扩展底座

主题：先读懂新增框架能力。顺序不要跳。

### 4.1 DB / SQLite / DB pool

阅读目标：理解 sylar 如何获得数据库能力。

阅读顺序：

1. `sylar/db/db.h`：看 `Connection`、`Statement`、`ResultSet`、`Transaction`。
2. `sylar/db/db.cc`：看异常和基础工具实现。
3. `sylar/db/sqlite.h`：看 `SQLiteConnection` 和 `SQLiteManager`。
4. `sylar/db/sqlite.cc`：重点看动态加载、statement finalize、transaction 析构。
5. `sylar/db/pool.h`：看 `PooledConnection`、`SQLiteConnectionPool`、`TransactionGuard`、`MigrationRunner`。
6. `sylar/db/pool.cc`：看 acquire/release、commit/rollback、migration 幂等、慢查询审计。

配套测试：`tests/test_db.cc`、`tests/test_db_pool.cc`。

建议画图：

```text
Repository -> pool.acquire -> SQLiteConnection -> prepare/bind/execute -> TransactionGuard commit/rollback
```

自测问题：

- 为什么 SQLite 使用动态加载？
- 为什么 PooledConnection 不允许复制？
- migration 为什么要记录版本？

常见误区：

- 不要以为 `SqlEscape` 能替代所有 bind；写入优先用 Statement bind。
- 不要把连接池理解成分布式数据库连接池，它只管理本进程 SQLite 连接。

### 4.2 ORM

阅读文件：`sylar/orm/orm.h`、`sylar/orm/orm.cc`。

重点类：`Value`、`Column`、`Table`、`Entity`、`Mapper`。

配套测试：`tests/test_orm.cc`。

读完应掌握：

- Table 如何生成 create/insert/update/delete/select SQL。
- Mapper 如何把 Entity 绑定到 Statement。
- 为什么这个 ORM 很轻，不支持关系映射和复杂查询构造。

### 4.3 netservice

阅读文件：`sylar/netservice/netservice.h`、`sylar/netservice/netservice.cc`。

重点类和函数：

- `Context::getParam/getHeader/json/text`
- `Router::addRoute/handle/match`
- `HttpService::addMiddleware/handle/dispatch`
- `RouteGroup`

配套测试：`tests/test_netservice.cc`。

调用链：

```text
HttpServer -> HttpService::dispatch -> middleware chain -> Router::handle -> controller handler
```

常见误区：middleware 不是 filter；middleware 可以包住后续链路，filter 更像前后置钩子。

### 4.4 RPC

阅读文件：`sylar/rpc/rpc.h`、`sylar/rpc/rpc.cc`。

重点类和函数：

- `RpcOptions::normalize`
- `RpcCodec::writeFrame/readFrame`
- `RpcServiceRegistry::registerHandler/dispatch`
- `RpcServer::handleClient`
- `RpcClient::call`

配套测试：`tests/test_rpc.cc`。

难点：帧头长度、body size 限制、读写超时、server stop。

### 4.5 security

阅读文件：`sylar/security/security.h`、`sylar/security/security.cc`。

重点类和函数：

- `Principal::hasRole/hasPermission`
- `RbacAuthorizer::authorize`
- `BearerTokenAuthenticator::authenticate`
- `SignatureVerifier::verify/pruneReplayCache`
- `SecurityMiddleware::handle/extractCredential/writeError`

配套测试：`tests/test_security.cc`。

调用链：

```text
HTTP request -> SecurityMiddleware -> authenticator -> authorizer -> Context principal -> controller
```

常见误区：认证成功不等于授权成功；401 是未认证，403 是权限不足。

### 4.6 audit

阅读文件：`sylar/audit/audit.h`、`sylar/audit/audit.cc`。

重点：`AuditEvent` 字段、`MemoryAuditSink` 上限、`FileAuditSink`、`AuditService::append/recent`。

配套测试：`tests/test_audit.cc`。

自测：为什么 sink 写入要在服务锁外执行？

### 4.7 metrics / admin

阅读文件：

- `sylar/metrics/metrics.h`
- `sylar/metrics/metrics.cc`
- `sylar/admin/admin.h`
- `sylar/admin/admin.cc`

配套测试：`tests/test_metrics.cc`、`tests/test_admin.cc`。

重点：

- `Counter/Gauge/Summary/Timer`
- `MetricsRegistry::exportText`
- `HealthRegistry::runChecks`
- `AdminRouteInstaller::install`

### 4.8 governance

阅读文件：`sylar/governance/governance.h`、`sylar/governance/governance.cc`。

配套测试：`tests/test_governance.cc`。

重点：限流窗口、熔断状态、并发 acquire/release、请求体限制、TTL cache 过期删除。

## 5. 第二天学习计划：Enterprise Ops 后端应用

主题：理解真实企业应用如何使用 sylar 新能力。

阅读顺序：

1. `apps/enterprise_ops_platform/backend/main.cc`
   - 看进程启动、配置路径、IOManager、应用 start/stop。
2. `apps/enterprise_ops_platform/backend/bootstrap/application.h`
   - 看 `AppConfig`、`ApplicationContext`、`EnterpriseOpsApplication`。
3. `apps/enterprise_ops_platform/backend/bootstrap/application.cc`
   - 看 `initialize` 如何创建 repository/service/security/metrics/audit/admin。
   - 看 `installMiddleware` 如何安装 CORS、治理、审计、指标。
   - 看 `installSecurityPolicies` 如何定义公共路径和权限。
   - 看 `installHealthChecks` 如何注册 DB/RPC/security 检查。
   - 看 `installRoutes` 如何安装 controller。
4. `apps/enterprise_ops_platform/config/enterprise_ops.yml`
   - 看 host、port、db_path、audit_file、治理参数。
5. `apps/enterprise_ops_platform/backend/models/entities.h`
   - 看实体结构、订单状态、支付状态。
6. `apps/enterprise_ops_platform/backend/models/entities.cc`
   - 看 `IsValidOrderTransition` 和 ORM table 示例。
7. `apps/enterprise_ops_platform/backend/repositories/enterprise_repository.h`
8. `apps/enterprise_ops_platform/backend/repositories/enterprise_repository.cc`
   - 看 `initialize`、`buildMigrations`、`seed`。
   - 看 `createOrder`、`transitionOrder`、库存函数和审计函数。
9. 服务层：
   - `services/auth_service.*`：登录、密码校验、token 生成、Principal 权限填充。
   - `services/order_service.*`：订单创建、预检、审批、拒绝、支付、发货。
   - `services/inventory_service.*`：库存查询和调整。
   - `services/risk_service.*`：风控规则计算。
   - `services/audit_logger.*`：业务审计写入。
10. `controllers/*.cc`
    - 看每个 API 如何解析 JSON、检查权限、调用 service、统一写响应。

配套测试：`apps/enterprise_ops_platform/backend/tests/test_enterprise_ops_app.cc`。

建议边读边画的调用链：

```text
POST /api/orders -> OrderController -> OrderService::create -> RiskService -> EnterpriseRepository::createOrder -> SQLite transaction -> AuditLogger
```

读完后的自测问题：

- migration 创建了哪些表？
- admin 和 ops 的权限差异在哪里体现？
- 为什么高风险订单不立即预占库存？
- 发货时库存如何扣减？

常见误区：

- controller 不是业务规则中心，业务规则主要在 service/repository。
- repository 不是简单 DAO，它还承担事务边界和状态机集中保护。

## 6. 第三天学习计划：前后端闭环、测试驱动和整体串联

主题：从用户操作开始，串完整条链路。

阅读文件：

1. `apps/enterprise_ops_platform/frontend/index.html`
   - 看登录区、工作台、各业务页面容器。
2. `apps/enterprise_ops_platform/frontend/styles.css`
   - 看企业后台紧凑布局、表格、表单、状态提示。
3. `apps/enterprise_ops_platform/frontend/app.js`
   - 重点看 `state`、`api()`、`login`、`loadDashboard`、订单/库存/审计/健康函数。
4. `apps/enterprise_ops_platform/docs/API.md`
   - 对照后端 controller 看路径和请求体。
5. `apps/enterprise_ops_platform/docs/RUNBOOK.md`
   - 看运行和排障命令。
6. `apps/enterprise_ops_platform/docs/DELIVERY_REPORT.md`
7. `apps/enterprise_ops_platform/docs/REVIEW_REPORT.md`
8. `apps/enterprise_ops_platform/backend/tests/test_enterprise_ops_app.cc`
   - 用测试证明前后端主流程背后的 API 都存在。

完整调用链 1：登录链路

```text
前端登录表单 -> api("/api/auth/login") -> AuthController -> AuthService
-> EnterpriseRepository::findUserByUsername -> VerifyPassword
-> BearerTokenAuthenticator::addToken -> AuditLogger -> 前端保存 token
```

完整调用链 2：创建订单链路

```text
前端订单表单 -> POST /api/orders -> OrderController -> OrderService::create
-> Product 查询 -> RiskService::evaluate -> EnterpriseRepository::createOrder
-> TransactionGuard -> orders/order_items/可选库存预占 -> audit -> metrics
```

完整调用链 3：发货链路

```text
前端发货按钮 -> POST /api/orders/{id}/ship -> OrderController
-> OrderService::ship -> EnterpriseRepository::transitionOrder
-> IsValidOrderTransition(PAID, SHIPPED) -> shipInventory
-> 状态更新 -> commit -> 审计
```

完整调用链 4：健康检查链路

```text
GET /admin/health -> SecurityMiddleware 鉴权 -> AdminRouteInstaller::health
-> HealthRegistry::runChecks -> database/risk_rpc/security checks -> JSON
```

完整调用链 5：指标链路

```text
HTTP middleware -> MetricsRegistry counter/summary -> 业务 service metrics
-> GET /admin/metrics -> AdminRouteInstaller::metrics -> MetricsRegistry::exportText
```

完整调用链 6：审计查询链路

```text
业务操作 -> AuditLogger -> AuditService::append -> Memory/File sink
-> GET /api/audit/events 或 /admin/audit/recent -> repository/audit service -> JSON
```

测试如何证明这些能力存在：

- `test_enterprise_ops_app` 直接构造应用并模拟 HTTP 请求。
- 登录断言证明 AuthController/AuthService/security token 可用。
- 权限不足断言证明 RBAC 不是摆设。
- 订单创建/审批/支付/发货断言证明状态机和库存路径可用。
- admin health/metrics/audit 断言证明管理端真实安装。

## 7. 学习后的验收题

入门题：

1. sylar 原底座主要提供哪些能力？提示：日志、配置、协程、IO、HTTP、socket。
2. 新增 DB 抽象层解决什么问题？答：让上层不直接依赖具体数据库 API。
3. 为什么 Enterprise Ops 是前后端分离？答：前端通过 fetch 调后端 API，后端只提供 JSON/CSV。
4. 什么是 Principal？答：认证后的用户/租户/角色/权限快照。
5. 什么是 migration？答：可重复执行的数据库版本变更。
6. 为什么需要审计？答：关键操作要能追踪谁、何时、对什么、结果如何。
7. metrics 和 health 有什么区别？答：metrics 是指标数据，health 是健康状态判断。
8. governance 模块解决什么问题？答：限制请求、保护服务、避免故障扩散。

代码理解题：

9. `SQLiteConnection::connect` 失败时如何暴露错误？提示：返回 false，并通过 getErrStr 查询。
10. `TransactionGuard` 析构为什么要 rollback？答：避免异常路径留下半写入。
11. `MigrationRunner::run` 为什么先 ensureTable？答：需要记录已执行版本。
12. `Router::handle` 如何得到 `{id}` 参数？提示：pattern segments 匹配后写入 Context route params。
13. `SecurityMiddleware` 如何把用户传给 controller？答：把 Principal 写入 Context typed/string attributes。
14. `BearerTokenAuthenticator` 如何处理过期 token？答：认证时检查 expires_at 并删除失效 token。
15. `MemoryAuditSink` 为什么有 limit？答：防止内存无限增长。
16. `MetricsRegistry::exportText` 为什么先复制 map？答：减少持锁时间。
17. `RpcServer::handleClient` 为什么设置 socket 超时？答：避免阻塞读导致停止卡住。
18. `OrderService::create` 为什么先算 total 再调 RiskService？答：风控规则需要金额和明细。

架构题：

19. controller、service、repository 三层如何分工？答：HTTP 入参/业务编排/SQL 和事务。
20. security 为什么做成 middleware？答：所有路由前统一认证授权。
21. admin 为什么依赖 audit 和 metrics？答：管理端需要展示最近审计和指标。
22. DB pool 为什么不能在执行用户 SQL 时持有池锁？答：避免长 SQL 阻塞其他 acquire/release。
23. 为什么高风险订单进入 `PENDING_REVIEW`？答：等待人工审核，避免自动履约。
24. 为什么订单状态机集中在模型/仓储？答：防止不同入口绕过规则。
25. 为什么当前 metrics 不叫 Prometheus 完整兼容？答：只实现项目自有文本格式。
26. 为什么 token 进程内存储是边界？答：重启失效，无法多实例共享。

测试题：

27. `test_db` 主要证明什么？答：SQLite 基础连接、SQL、statement 和错误路径。
28. `test_orm` 主要证明什么？答：表元数据、实体和 Mapper CRUD。
29. `test_db_pool` 主要证明什么？答：连接池、事务、migration、慢查询审计。
30. `test_security` 如何证明防重放？提示：相同 nonce/signature 第二次失败。
31. `test_enterprise_ops_app` 为什么不用启动端口？答：直接调用 HttpService 测完整链路。
32. 如何用测试找 API 对应 controller？答：搜索测试里的路径，再搜索 controller 注册。

排障题：

33. `sqlite3: command not found` 但动态库存在怎么办？答：可用户态解包 sqlite3 deb 或安装系统包。
34. `test_orm` 失败先查什么？答：SQLite 动态库、LD_LIBRARY_PATH、构建目标、失败 SQL。
35. CMake target 缺失怎么查？答：搜 CMakeLists 中 add_executable/add_library 和源文件列表。
36. RPC 测试卡住怎么查？答：看 socket 超时、readFrame、server stop、客户端 close。
37. 前端 401 怎么查？答：token 是否保存、Authorization 头、token 是否过期、后端策略。
38. health unhealthy 怎么查？答：看具体 check 的 name/status/message。

扩展题：

39. 如何把 token 存储换成 Redis？提示：抽象 Bearer token store，保留 IAuthenticator 接口。
40. 如何增加 MySQL？提示：实现 db.h 接口，再扩展 pool 和 SQL 方言。
41. 如何增加 Prometheus 兼容？提示：严格实现 exposition format、label、histogram。
42. 如何做分布式限流？提示：RateLimiter 状态从本地 map 改到共享存储。
43. 如何增加前端 E2E 测试？提示：用浏览器测试登录、创建订单、审批、发货。
44. 如何让 migration 支持回滚？提示：Migration 增加 down statements 和版本策略。

## 8. 排障手册

SQLite 缺失怎么办：

```bash
which sqlite3 || true
sqlite3 --version || true
ldconfig -p | grep sqlite || true
python3 -c 'import ctypes; ctypes.CDLL("libsqlite3.so.0"); print("ok")'
```

有 sudo 时：

```bash
sudo apt-get update
sudo apt-get install -y sqlite3 libsqlite3-0 libsqlite3-dev
```

无 sudo 时：

```bash
mkdir -p build/deps/sqlite-debs build/deps/root
cd build/deps/sqlite-debs
apt-get download sqlite3 libsqlite3-0 libsqlite3-dev
dpkg-deb -x sqlite3_*.deb ../root
dpkg-deb -x libsqlite3-0_*.deb ../root
dpkg-deb -x libsqlite3-dev_*.deb ../root
cd /path/to/sylar
export PATH="$PWD/build/deps/root/usr/bin:$PATH"
export LD_LIBRARY_PATH="$PWD/lib:$PWD/build/deps/root/usr/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
```

`test_orm` 失败怎么判断环境还是代码：

- 环境问题常见信号：`dlopen sqlite3 fail`、`sqlite3` 命令不存在、`ctypes.CDLL` 失败。
- 代码问题常见信号：SQL 生成不符合预期、bind 顺序错、断言数据值不对。
- 先跑 `test_db`，如果 DB 基础失败，优先修环境；如果 `test_db` 过而 `test_orm` 失败，再看 ORM。

CMake target 缺失怎么查：

```bash
rg -n "test_orm|test_db_pool|enterprise_ops_backend|add_executable|add_library" CMakeLists.txt
cmake -S . -B build/check -DSYLAR_BUILD_USER_EXAMPLES=ON
cmake --build build/check --target help
```

RPC 测试卡住怎么查：

- 看 `RpcServer::handleClient` 是否设置读写超时。
- 看客户端是否调用 `close`。
- 看 `TcpServer::stop` 是否关闭监听 socket。
- 用 `timeout 90s ./bin/test_rpc` 避免无限挂住。

前端调用 API 401 怎么查：

- localStorage 是否有 `enterprise_ops_token`。
- 请求头是否带 `Authorization: Bearer <token>`。
- token 是否过期或服务是否重启。
- 后端路径是否被 SecurityMiddleware 设置为 public 或 require。

admin health 返回 unhealthy 怎么查：

- 直接看返回 JSON 中 `checks` 数组。
- database unhealthy：检查 SQLite 文件路径和 migration。
- risk_rpc unhealthy：检查风控 RPC handler 注册。
- security unhealthy：检查安全中间件装配。

migration 重复执行怎么办：

- 正常情况下重复执行会跳过已记录版本。
- 如果失败，查 `schema_migrations` 表和 `MigrationRunner::recordApplied` 是否在同一事务内提交。

token 过期怎么办：

- 重新登录。
- 测试中可用 `BearerTokenAuthenticator::addToken` 设置过期时间验证行为。
- 生产环境应接入可持久化 token/session 存储。

## 9. 最后总结

新增代码解决了什么问题：

- 它让 sylar 从“网络库/协程库/HTTP 基础库”向“能承载应用的全栈框架”前进了一大步。
- 新增 DB、ORM、HTTP 应用服务、安全、审计、指标、管理端、治理和 RPC，使一个企业后台有了完整骨架。
- Enterprise Ops 用订单、库存、风控、权限、审计、健康检查证明这些能力不是孤立 demo。

它如何推进 sylar：

- 原底座负责高性能网络和调度。
- 新增框架层负责应用工程必需的横切能力。
- 企业应用负责把这些能力组合成真实业务闭环。

哪些能力是 MVP，不是生产最终形态：

- SQLite-only，不代表 MySQL/Redis 已实现。
- Bearer token 是进程内状态。
- 密码哈希和签名是简化实现。
- metrics 不是完整 Prometheus。
- governance 是单进程本地策略。
- 前端是静态 SPA，未接入现代前端构建和 E2E 测试。

下一步如果继续学习，建议回头读这些原 sylar 模块：

1. `sylar/iomanager.*`：理解 HTTP/RPC 为什么能异步运行。
2. `sylar/socket.*`、`sylar/socket_stream.*`：理解 RPC 和 HTTP 的底层读写。
3. `sylar/http/*`：理解 netservice 是如何站在 HTTP 之上。
4. `sylar/config.*`：理解配置如何驱动 RPC、DB、netservice。
5. `sylar/log.*`：理解新增模块的错误和审计信息如何被观察。

