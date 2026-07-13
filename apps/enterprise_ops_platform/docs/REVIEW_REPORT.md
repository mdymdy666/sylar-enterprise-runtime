# 2026-07-08 代码审查报告

## 审查范围

已审查目录：

- `sylar/`：核心框架、security、audit、metrics、admin、governance、db pool、netservice、rpc。
- `tests/`：新增框架测试和关键回归测试。
- `apps/enterprise_ops_platform/`：后端、前端、配置和应用文档。
- `config/`、`example/`、`user/`：配置、示例和用户扩展示例。
- `docs/`、`apps/enterprise_ops_platform/docs/`：面向评审、运行和学习的项目文档。

未作为交付源码重点审查：`build/`、`bin/`、`lib/` 等构建产物。第三方 `sylar/http/http-parser/LICENSE-MIT` 和 `AUTHORS` 保持原文未改。

## 主要发现

### P0

未发现阻断性交付问题。CMake configure/build 成功，指定新增测试和关键回归测试通过；企业应用可启动并完成登录、订单、库存、风控、审计、健康和指标闭环。

### P1

1. `CMakeLists.txt` 中 `LIB_SRC` 重复列出 `sylar/nocopyable.cc`。
   - 影响：构建可通过，但维护性差，可能导致后续静态/共享库源清单误判。
   - 涉及文件：`CMakeLists.txt`。
   - 修复状态：已修复。
   - 验证方式：脚本检查 `LIB_SRC` 重复项，重新 CMake 构建。

2. 测试对 Bearer token 过期路径覆盖不足。
   - 影响：认证模块虽然实现了过期清理，但回归测试未锁定行为。
   - 涉及文件：`tests/test_security.cc`。
   - 修复状态：已修复，新增 `TOKEN_EXPIRED` 和过期 token 清理断言。
   - 验证方式：`./bin/test_security`。

3. 企业应用写接口的细粒度权限测试不足。
   - 影响：虽然 controller 内有 `RequirePermission`，但测试没有覆盖只具备运营权限的用户访问商品/角色/风控写接口的拒绝行为。
   - 涉及文件：`apps/enterprise_ops_platform/backend/tests/test_enterprise_ops_app.cc`。
   - 修复状态：已修复，新增 `ops` 用户写商品、写角色、写风控规则均返回 403 的断言。
   - 验证方式：`./bin/test_enterprise_ops_app`。

4. 默认配置缺少显式生产替换提醒。
   - 影响：读者可能误把默认账号、密码、密钥和本地路径当作生产配置。
   - 涉及文件：`apps/enterprise_ops_platform/config/enterprise_ops.yml`、`apps/enterprise_ops_platform/docs/RUNBOOK.md`。
   - 修复状态：已修复，增加中文安全默认说明。
   - 验证方式：人工审查文档和配置。

5. 项目自有文档语言不统一，企业应用文档和评审材料可读性不足。
   - 影响：交付阅读成本高，历史记录与当前状态容易混淆。
   - 涉及文件：`apps/enterprise_ops_platform/docs/*.md`、`docs/*.md`、`sylar/a.txt`。
   - 修复状态：已修复，核心文档中文化，演示文档补充架构、测试和边界说明。
   - 验证方式：文档语言扫描和人工抽查。

6. `test_rpc` 在完整复测中可能长时间不退出。
   - 影响：RPC server 端阻塞读帧沿用 TcpServer 默认 120 秒读超时，服务停止时可能拖慢或卡住测试退出。
   - 涉及文件：`sylar/rpc/rpc.cc`。
   - 修复状态：已修复，server 端每次读帧前按 `RpcOptions::call_timeout_ms` 设置 socket 收发超时。
   - 验证方式：`timeout 90s ./bin/test_rpc` 和完整 14 项测试循环。

### P2

1. SQLite 以外数据库未实现。
   - 状态：保留为已知边界。
2. Bearer token 仍是进程内存储。
   - 状态：保留为已知边界。
3. 密码哈希和签名算法是框架本地简化实现。
   - 状态：保留为已知边界，文档已明确。
4. 前端是静态 SPA，未引入构建工具链和端到端浏览器测试。
   - 状态：保留为后续优化方向。

## 修复内容

框架修复：

- 清理 CMake 重复源文件。
- 增强 security 测试覆盖 token 过期。
- 修复 RPC server 读超时未应用 RPC options 导致停止阶段可能等待过久的问题。

企业应用修复：

- 增加写接口权限不足测试。
- 配置文件增加生产替换提示。

测试修复：

- 扩展 `test_security` 和 `test_enterprise_ops_app`。

文档修复：

- `API.md`、`RUNBOOK.md`、`DELIVERY_REPORT.md` 改为中文。
- 演示文档补充为中文架构说明。
- `docs/90_测试与正确性证明.md` 补充当前审查验证结果。
- 散落 `.txt` 历史说明改为可读中文。

## 文档中文化结果

已中文化或整理：

- `apps/enterprise_ops_platform/docs/API.md`
- `apps/enterprise_ops_platform/docs/RUNBOOK.md`
- `apps/enterprise_ops_platform/docs/DELIVERY_REPORT.md`
- `apps/enterprise_ops_platform/docs/REVIEW_REPORT.md`
- `docs/*.md`
- `docs/90_测试与正确性证明.md`
- `sylar/a.txt`
- `others/a.txt`
- 面向评审的 Markdown 文档补充测试和边界说明

未翻译文件及原因：

- `sylar/http/http-parser/LICENSE-MIT`：第三方许可证，必须保留原文。
- `sylar/http/http-parser/AUTHORS`：第三方 AUTHORS，必须保留原文。
- 源码中的 API path、配置 key、类名、函数名、命令保持原文。

## 测试结果

已执行：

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

最终验证通过。14 项指定测试均返回 0，核心测试矩阵见根目录 `docs/90_测试与正确性证明.md`。

## 剩余风险

- 生产安全仍需引入真实密码哈希、密钥管理、token 持久化或集中式会话存储。
- 数据库层当前只验证 SQLite；多数据库抽象需要独立设计和测试。
- 前端缺少自动化浏览器端到端测试。
- 当前公开仓库保留源码、测试、配置、应用和演示文档；个人过程记录不作为评审材料。

## 后续建议

1. 引入生产级密码哈希、签名算法和密钥轮换方案。
2. 为企业应用增加浏览器端到端测试和 API 契约测试。
3. 为 DB 层增加更系统的连接池压力测试和异常注入测试。
4. 把 token/session 存储从进程内存抽象为可替换接口。
5. 建立发布分支保护、PR 模板和自动化 CI，降低后续审查成本。

