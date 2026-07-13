# Enterprise Ops Platform API 说明

基础地址：`http://127.0.0.1:8090`

认证方式：先调用 `POST /api/auth/login` 获取 token，随后在请求头中携带 `Authorization: Bearer <token>`。

本地验证默认账号：`admin`、`ops`、`reviewer`、`warehouse`、`finance`，默认密码均为 `password`。这些账号仅用于本地验证，生产环境必须替换。

## 通用响应

成功响应：

```json
{"success":true,"data":{}}
```

错误响应：

```json
{"success":false,"error":{"code":"FORBIDDEN","message":"missing permission order:pay","trace_id":"..."}}
```

常见错误码：

- `MISSING_CREDENTIAL`：缺少 token 或 API key。
- `INVALID_TOKEN` / `TOKEN_EXPIRED`：token 无效或过期。
- `FORBIDDEN`：认证成功但权限不足。
- `BAD_JSON`：请求体不是合法 JSON。
- `VALIDATION_FAILED`：业务字段校验失败。
- `CREATE_ORDER_FAILED`、`CREATE_USER_FAILED` 等：业务写入失败。

## 认证

### `POST /api/auth/login`

请求：

```json
{"username":"admin","password":"password"}
```

响应：

```json
{"success":true,"data":{"token":"...","principal":{"subject":"admin","tenant_id":1}}}
```

### `POST /api/auth/logout`

撤销当前 Bearer token。

### `GET /api/me`

返回当前用户、角色和权限。

## 租户、用户、角色和权限

### `GET /api/tenants`

返回初始化租户列表。

### `GET /api/users`

支持查询参数：`q`、`status`、`page`、`page_size`、`sort_by`、`sort_dir`。

### `POST /api/users`

需要 `user:write`。

```json
{"username":"new.ops","display_name":"新运营","email":"new.ops@example.com","password":"password","roles":["operator"]}
```

### `GET /api/roles`

返回角色列表和权限目录。

### `POST /api/roles`

需要 `role:write`。

```json
{"code":"planner","name":"计划员","permissions":["order:read","inventory:read"]}
```

### `GET /api/permissions`

返回当前租户权限目录。

### `GET /api/permissions/matrix`

返回角色和权限的矩阵，字段 `granted` 表示是否授权。

### `GET /api/users/{id}/roles`

返回用户当前和历史角色分配。

### `POST /api/users/{id}/roles/assign`

需要 `role:write`。

```json
{"role_code":"reviewer"}
```

### `POST /api/users/{id}/roles/revoke`

需要 `role:write`。

```json
{"role_code":"reviewer"}
```

### `GET /api/roles/{id}/permissions`

返回角色权限分配。

### `POST /api/roles/{id}/permissions/grant`

需要 `role:write`。

```json
{"permission_code":"audit:read"}
```

### `POST /api/roles/{id}/permissions/revoke`

需要 `role:write`。

```json
{"permission_code":"audit:read"}
```

## 商品和库存

### `GET /api/products`

支持 `q`、`status` 和分页参数。

### `POST /api/products`

需要 `product:write`。

```json
{"sku":"SKU-NEW","name":"新商品","category":"general","unit_price":12.5}
```

### `GET /api/inventory`

支持 `q`、`status=LOW` 和分页参数。

### `POST /api/inventory/adjust`

需要 `inventory:write`。

```json
{"sku":"SKU-SENSOR","warehouse_code":"SHA-01","delta":5,"reason":"cycle count"}
```

## 订单

### `GET /api/orders`

支持 `q`、`status` 和分页参数。

### `POST /api/orders`

需要 `order:write`。

```json
{
  "customer_name":"企业客户",
  "items":[{"sku":"SKU-ROUTER","warehouse_code":"SHA-01","quantity":1}]
}
```

低风险订单进入 `APPROVED` 并预占库存；高风险订单进入 `PENDING_REVIEW`。

### `POST /api/orders/preview`

需要 `order:write`。只做商品、库存和风控预检，不写入订单。

响应包含：`can_create`、`expected_status`、`risk`、`warnings` 和逐行检查结果。

### `GET /api/orders/{id}`

返回订单头和订单明细。

### `POST /api/orders/{id}/approve`

需要 `order:review`。仅允许 `PENDING_REVIEW -> APPROVED`，审批时预占库存。

### `POST /api/orders/{id}/reject`

需要 `order:review`。仅允许拒绝 `PENDING_REVIEW` 订单。

### `POST /api/orders/{id}/pay`

需要 `order:pay`。仅允许 `APPROVED -> PAID`。

### `POST /api/orders/{id}/ship`

需要 `order:ship`。仅允许 `PAID -> SHIPPED`，发货时扣减预占库存。

## 风控

### `GET /api/risk/rules`

返回风控规则。

### `POST /api/risk/rules`

需要 `risk:write`。

```json
{"code":"BULK_QTY","name":"大批量审核","field":"max_quantity","op":">=","threshold":50,"score":85}
```

## 审计、分析和报表

### `GET /api/audit/events`

支持 `action`、`result`、`user_id`、`page`、`page_size`、`sort_by`、`sort_dir`。

### `GET /api/dashboard/summary`

返回仪表盘计数、最近订单、低库存和延迟摘要。

### `GET /api/analytics/summary`

返回订单状态分布、高风险商品和库存覆盖摘要。

### `GET /api/analytics/orders/by-status`

按订单状态和支付状态聚合数量与金额。

### `GET /api/analytics/risk/top-products?limit=8`

返回风险权重较高的商品。

### `GET /api/analytics/inventory/coverage`

返回品类级库存覆盖和低库存数量。

### `GET /api/reports/orders.csv`

导出订单 CSV。

### `GET /api/reports/inventory.csv`

导出库存 CSV。

### `GET /api/reports/audit.csv`

导出审计 CSV。

## 管理接口

### `GET /admin/health`

返回 database、risk_rpc、security 等健康检查。

### `GET /admin/metrics`

返回 sylar text metrics format v1。该格式边界清晰，但不是完整 Prometheus 兼容格式。

### `GET /admin/audit/recent`

返回框架内存审计 sink 中的最近事件。
