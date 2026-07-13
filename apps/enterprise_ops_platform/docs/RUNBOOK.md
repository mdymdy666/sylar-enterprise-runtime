# Enterprise Ops Platform 运行手册

## 适用环境

推荐在 Linux/WSL GCC 工具链中构建。当前 sylar 代码使用 `unistd`、`pthread`、`dlfcn`、epoll 风格 IO 和 GCC 编译参数，Windows/MSVC 不是本项目验证环境。

## 构建

```bash
cd /path/to/sylar
cmake -S . -B build/review_verify -DSYLAR_BUILD_USER_EXAMPLES=ON
cmake --build build/review_verify -j2
```

只构建企业应用和集成测试：

```bash
cmake --build build/review_verify --target enterprise_ops_backend test_enterprise_ops_app -j2
```

## 启动后端

```bash
cd /path/to/sylar
LD_LIBRARY_PATH=lib:build/deps/root/usr/lib/x86_64-linux-gnu \
  ./bin/enterprise_ops_backend apps/enterprise_ops_platform/config/enterprise_ops.yml
```

默认监听：`0.0.0.0:8090`。

## 打开前端

前端是静态 SPA，不接入 C++ 编译。可以直接打开：

```text
apps/enterprise_ops_platform/frontend/index.html
```

也可以在本地启动静态服务：

```bash
cd apps/enterprise_ops_platform/frontend
python3 -m http.server 8091 --bind 0.0.0.0
```

浏览器访问：`http://127.0.0.1:8091/`，登录页 API 地址填写 `http://127.0.0.1:8090`。

## 本地账号

默认账号：`admin`、`ops`、`reviewer`、`warehouse`、`finance`。

默认密码：`password`。

这些账号和密码只用于本地验证。生产环境必须替换默认密码、签名 secret、API key、token/session 策略和数据库/审计路径。当前密码哈希和请求签名是框架内简化实现，不等同生产级密码学方案。

## 冒烟流程

1. 使用 `ops/password` 登录。
2. 创建 `SKU-ROUTER` 数量 `1` 的订单，应进入 `APPROVED`。
3. 使用 `finance/password` 登录，对该订单执行支付，应进入 `PAID`。
4. 使用 `warehouse/password` 登录，对该订单执行发货，应进入 `SHIPPED`。
5. 使用 `ops/password` 创建 `SKU-LAPTOP` 数量 `2` 的订单，应进入 `PENDING_REVIEW`。
6. 使用 `reviewer/password` 登录并审批风险订单，应进入 `APPROVED`。
7. 打开审计和健康页面，确认审计事件、指标和健康检查可见。

## 测试

```bash
cd /path/to/sylar
for t in test_security test_audit test_metrics test_admin test_governance test_db_pool test_enterprise_ops_app test_config_extended test_hook test_socket_with_iomanager test_netservice test_db test_orm test_rpc; do
  LD_LIBRARY_PATH=lib:build/deps/root/usr/lib/x86_64-linux-gnu ./bin/$t
done
```

前端语法检查如 WSL 安装了 Node.js，可执行：

```bash
node --check apps/enterprise_ops_platform/frontend/app.js
```

如果 WSL 没有 Node.js，可在 Windows 源目录执行同等命令验证同一份前端脚本。

## 排障

- 启动时报端口占用：检查 `8090` 是否已有旧进程，或修改 `apps/enterprise_ops_platform/config/enterprise_ops.yml` 中的 `port`。
- `/admin/health` 返回 `401`：这是预期行为，管理接口受 Bearer token 保护。先登录获取 token，再带 `Authorization` 访问。
- 登录后无权限：检查用户角色和角色权限矩阵；写接口还会在 controller 内做细粒度权限校验。
- SQLite 文件异常：删除本地测试数据库后重启，migration 和 seed 会幂等执行。
- 构建找不到 `yaml-cpp`：确认系统安装 `yaml-cpp`，或检查 `build/deps/root/usr` 本地依赖目录。

## 已知边界

- 当前只实现 SQLite，未实现 MySQL/Redis。
- Bearer token 存在进程内，服务重启后全部失效。
- metrics exporter 是 sylar text metrics format v1，不是完整 Prometheus 兼容格式。
- 静态前端未引入前端构建工具链。

