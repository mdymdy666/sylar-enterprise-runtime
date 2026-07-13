/*
 * Enterprise Ops 前端 SPA 主脚本。
 *
 * 阅读重点：
 * - state 保存 token、API 地址、当前视图和各页面缓存；token 存 localStorage，刷新页面后仍可访问。
 * - api() 是所有 fetch 的统一入口：自动拼接 apiBase、带 Bearer token、解析 JSON、处理 401。
 * - 各 render/load/create/approve/pay/ship 函数都调用真实后端 API，不使用假数据作为主流程。
 * - 这份前端故意不引入构建工具，便于学习者直接从 HTML/CSS/JS 看懂前后端分离闭环。
 */
const state = {
  token: localStorage.getItem("enterprise_ops_token") || "",
  apiBase: localStorage.getItem("enterprise_ops_api") || "http://127.0.0.1:8090",
  principal: null,
  view: "dashboard",
  cache: {
    orders: [],
    inventory: [],
    users: [],
    roles: [],
    permissions: [],
    permissionMatrix: [],
    analytics: {},
    risk: [],
    audit: []
  }
};

const titles = {
  dashboard: ["仪表盘", "订单、库存、风险和系统健康概览"],
  orders: ["订单中心", "创建订单、查看详情、审批、支付与发货"],
  inventory: ["库存中心", "库存查询、低库存筛选和库存调整"],
  users: ["用户权限", "用户、角色和权限维护"],
  risk: ["风控规则", "订单风控规则查看与维护"],
  audit: ["审计日志", "关键操作审计筛选与追踪"],
  health: ["健康指标", "后端健康检查、指标和最近审计事件"]
};

const $ = (id) => document.getElementById(id);

function showToast(message, type = "info") {
  const toast = $("toast");
  toast.textContent = message;
  toast.className = `toast show ${type}`;
  clearTimeout(showToast.timer);
  showToast.timer = setTimeout(() => {
    toast.className = "toast";
  }, 3600);
}

function apiUrl(path) {
  if (path.startsWith("http")) return path;
  return state.apiBase.replace(/\/$/, "") + path;
}

async function api(path, options = {}) {
  const headers = Object.assign({
    "Content-Type": "application/json",
    "X-Client-Id": "enterprise-frontend"
  }, options.headers || {});
  if (state.token) {
    headers.Authorization = `Bearer ${state.token}`;
  }
  const started = performance.now();
  const response = await fetch(apiUrl(path), Object.assign({}, options, { headers }));
  const text = await response.text();
  let body = text;
  if (text && text.trim().startsWith("{")) {
    body = JSON.parse(text);
  }
  const elapsed = Math.round(performance.now() - started);
  if (!response.ok) {
    const message = body?.error?.message || body?.message || response.statusText;
    if (response.status === 401) {
      clearSession();
    }
    throw new Error(`${message} (${response.status}, ${elapsed}ms)`);
  }
  return { body, text, elapsed, status: response.status };
}

function clearSession() {
  state.token = "";
  state.principal = null;
  localStorage.removeItem("enterprise_ops_token");
  $("loginView").classList.remove("hidden");
  $("appView").classList.add("hidden");
}

function setSession(token, principal) {
  state.token = token;
  state.principal = principal;
  localStorage.setItem("enterprise_ops_token", token);
  localStorage.setItem("enterprise_ops_api", state.apiBase);
  $("loginView").classList.add("hidden");
  $("appView").classList.remove("hidden");
  $("sessionUser").textContent = principal.display_name || principal.subject;
  $("sessionRoles").textContent = (principal.roles || []).join(", ");
  $("tenantLabel").textContent = `tenant ${principal.tenant_id || 1}`;
}

function switchView(view) {
  state.view = view;
  document.querySelectorAll(".nav-list button").forEach((btn) => {
    btn.classList.toggle("active", btn.dataset.view === view);
  });
  document.querySelectorAll(".view").forEach((el) => el.classList.remove("active"));
  $(`${view}View`).classList.add("active");
  $("viewTitle").textContent = titles[view][0];
  $("viewSubtitle").textContent = titles[view][1];
  refreshCurrent();
}

function statusBadge(value) {
  return `<span class="status ${escapeHtml(value)}">${escapeHtml(value || "-")}</span>`;
}

function escapeHtml(value) {
  return String(value ?? "")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#039;");
}

function table(columns, rows, emptyText = "暂无数据") {
  if (!rows || rows.length === 0) {
    return `<div class="empty">${emptyText}</div>`;
  }
  const head = columns.map((c) => `<th>${escapeHtml(c.title)}</th>`).join("");
  const body = rows.map((row) => {
    const cells = columns.map((c) => {
      const raw = typeof c.render === "function" ? c.render(row) : row[c.key];
      return `<td class="${c.className || ""}">${raw ?? ""}</td>`;
    }).join("");
    return `<tr>${cells}</tr>`;
  }).join("");
  return `<table><thead><tr>${head}</tr></thead><tbody>${body}</tbody></table>`;
}

function formData(form) {
  return Object.fromEntries(new FormData(form).entries());
}

async function loadMe() {
  const res = await api("/api/me");
  state.principal = res.body.data;
  setSession(state.token, state.principal);
}

async function loadDashboard() {
  const [summary, health, metrics, analytics] = await Promise.all([
    api("/api/dashboard/summary"),
    api("/admin/health"),
    api("/admin/metrics"),
    api("/api/analytics/summary")
  ]);
  const data = summary.body.data;
  state.cache.analytics = analytics.body.data || {};
  state.cache.orders = data.recent_orders || [];
  $("kpiOrders").textContent = data.stats.orders_total;
  $("kpiRisk").textContent = data.stats.risk_orders;
  $("kpiLowStock").textContent = data.stats.low_stock;
  $("kpiLatency").textContent = `${Math.round(data.stats.avg_latency_ms || summary.elapsed)}ms`;
  $("recentOrders").innerHTML = renderOrdersTable(state.cache.orders, false);
  renderAnalyticsSummary();
  $("healthSummary").textContent = JSON.stringify(health.body, null, 2);
  metricValue(metrics.text, "enterprise_orders_created");
}

function renderAnalyticsSummary() {
  const analytics = state.cache.analytics || {};
  if ($("analyticsOrders")) {
    $("analyticsOrders").innerHTML = table([
      { title: "Status", render: (r) => statusBadge(r.status) },
      { title: "Payment", render: (r) => statusBadge(r.payment_status) },
      { title: "Count", render: (r) => r.count },
      { title: "Amount", render: (r) => Number(r.amount || 0).toFixed(2) }
    ], analytics.orders || []);
  }
  if ($("analyticsRiskProducts")) {
    $("analyticsRiskProducts").innerHTML = table([
      { title: "SKU", render: (r) => escapeHtml(r.sku) },
      { title: "Product", render: (r) => escapeHtml(r.product_name) },
      { title: "Orders", render: (r) => r.order_count },
      { title: "Risk", render: (r) => r.max_risk_score },
      { title: "Amount", render: (r) => Number(r.amount || 0).toFixed(2) }
    ], analytics.risk_products || []);
  }
  if ($("analyticsCoverage")) {
    $("analyticsCoverage").innerHTML = table([
      { title: "Category", render: (r) => escapeHtml(r.category) },
      { title: "SKUs", render: (r) => r.sku_count },
      { title: "Available", render: (r) => r.available_qty },
      { title: "Reserved", render: (r) => r.reserved_qty },
      { title: "Low", render: (r) => r.low_stock_count }
    ], analytics.inventory_coverage || []);
  }
}

function metricValue(text, name) {
  const line = String(text || "").split("\n").find((item) => item.includes(name));
  if (!line) return "";
  const parts = line.trim().split(/\s+/);
  return parts[2] || "";
}

async function loadOrders() {
  const q = encodeURIComponent($("orderSearch").value.trim());
  const status = encodeURIComponent($("orderStatus").value);
  const res = await api(`/api/orders?q=${q}&status=${status}&sort_by=id&sort_dir=DESC`);
  state.cache.orders = res.body.data.items || [];
  $("ordersTable").innerHTML = renderOrdersTable(state.cache.orders, true);
}

function renderOrdersTable(rows, actions) {
  return table([
    { title: "订单号", render: (r) => `<button class="link-button" data-order-detail="${r.id}">${escapeHtml(r.order_no)}</button>` },
    { title: "客户", render: (r) => escapeHtml(r.customer_name) },
    { title: "金额", render: (r) => Number(r.total_amount).toFixed(2) },
    { title: "风险", render: (r) => `${r.risk_score || 0} ${escapeHtml(r.risk_reason || "")}` },
    { title: "状态", render: (r) => statusBadge(r.status) },
    { title: "支付", render: (r) => statusBadge(r.payment_status) },
    {
      title: "操作",
      className: "actions",
      render: (r) => actions ? orderActions(r) : ""
    }
  ], rows);
}

function orderActions(order) {
  const id = order.id;
  const parts = [`<button data-order-detail="${id}">详情</button>`];
  if (order.status === "PENDING_REVIEW") {
    parts.push(`<button data-order-action="approve" data-id="${id}">审批</button>`);
    parts.push(`<button data-order-action="reject" data-id="${id}">拒绝</button>`);
  }
  if (order.status === "APPROVED") {
    parts.push(`<button data-order-action="pay" data-id="${id}">支付</button>`);
  }
  if (order.status === "PAID") {
    parts.push(`<button data-order-action="ship" data-id="${id}">发货</button>`);
  }
  return parts.join("");
}

async function loadOrderDetail(id) {
  const res = await api(`/api/orders/${id}`);
  const order = res.body.data;
  $("orderDetail").innerHTML = `
    <h4>${escapeHtml(order.order_no)}</h4>
    <p>${statusBadge(order.status)} ${statusBadge(order.payment_status)}</p>
    <p>风险：${order.risk_score} ${escapeHtml(order.risk_reason || "")}</p>
    ${table([
      { title: "SKU", render: (r) => escapeHtml(r.sku) },
      { title: "商品", render: (r) => escapeHtml(r.product_name) },
      { title: "数量", render: (r) => r.quantity },
      { title: "单价", render: (r) => Number(r.unit_price).toFixed(2) },
      { title: "金额", render: (r) => Number(r.line_amount).toFixed(2) }
    ], order.items || [])}
  `;
}

async function orderAction(action, id) {
  const body = action === "reject" ? JSON.stringify({ reason: "manual reject" }) : "{}";
  await api(`/api/orders/${id}/${action}`, { method: "POST", body });
  showToast("订单状态已更新");
  await loadOrders();
  await loadOrderDetail(id);
}

async function loadInventory() {
  const q = encodeURIComponent($("inventorySearch").value.trim());
  const status = encodeURIComponent($("inventoryStatus").value);
  const res = await api(`/api/inventory?q=${q}&status=${status}&sort_by=id&sort_dir=ASC`);
  state.cache.inventory = res.body.data.items || [];
  $("inventoryTable").innerHTML = table([
    { title: "SKU", render: (r) => escapeHtml(r.sku) },
    { title: "商品", render: (r) => escapeHtml(r.product_name) },
    { title: "仓库", render: (r) => escapeHtml(r.warehouse_code) },
    { title: "可用", render: (r) => r.available_qty },
    { title: "预占", render: (r) => r.reserved_qty },
    { title: "安全库存", render: (r) => r.safety_stock },
    { title: "状态", render: (r) => statusBadge(r.low_stock ? "LOW" : r.status) }
  ], state.cache.inventory);
}

async function loadUsers() {
  const [users, roles, matrix] = await Promise.all([
    api("/api/users"),
    api("/api/roles"),
    api("/api/permissions/matrix")
  ]);
  state.cache.users = users.body.data.items || [];
  state.cache.roles = roles.body.data.items || [];
  state.cache.permissions = roles.body.data.permissions || [];
  state.cache.permissionMatrix = matrix.body.data.items || [];
  $("usersTable").innerHTML = table([
    { title: "用户名", render: (r) => escapeHtml(r.username) },
    { title: "显示名", render: (r) => escapeHtml(r.display_name) },
    { title: "角色", render: (r) => escapeHtml((r.roles || []).join(", ")) },
    { title: "权限数", render: (r) => (r.permissions || []).length },
    { title: "状态", render: (r) => statusBadge(r.status) }
  ], state.cache.users);
  $("rolesTable").innerHTML = table([
    { title: "角色", render: (r) => escapeHtml(r.code) },
    { title: "名称", render: (r) => escapeHtml(r.name) },
    { title: "权限", render: (r) => escapeHtml((r.permissions || []).join(", ")) }
  ], state.cache.roles);
  renderPermissionMatrix();
  populatePermissionForms();
}

function renderPermissionMatrix() {
  const rows = state.cache.permissionMatrix || [];
  if ($("permissionMatrixTable")) {
    $("permissionMatrixTable").innerHTML = table([
      { title: "Role", render: (r) => escapeHtml(r.role_code) },
      { title: "Permission", render: (r) => escapeHtml(r.permission_code) },
      { title: "Resource", render: (r) => escapeHtml(r.resource) },
      { title: "Action", render: (r) => escapeHtml(r.action) },
      { title: "Granted", render: (r) => statusBadge(r.granted ? "YES" : "NO") }
    ], rows);
  }
}

function populatePermissionForms() {
  fillSelect($("roleUserSelect"), state.cache.users, "id", "username");
  fillSelect($("roleCodeSelect"), state.cache.roles, "code", "code");
  fillSelect($("revokeRoleUserSelect"), state.cache.users, "id", "username");
  fillSelect($("revokeRoleCodeSelect"), state.cache.roles, "code", "code");
  fillSelect($("grantRoleSelect"), state.cache.roles, "id", "code");
  fillSelect($("permissionCodeSelect"), state.cache.permissions, "code", "code");
  fillSelect($("revokePermissionRoleSelect"), state.cache.roles, "id", "code");
  fillSelect($("revokePermissionCodeSelect"), state.cache.permissions, "code", "code");
}

function fillSelect(select, rows, valueKey, labelKey) {
  if (!select) return;
  const previous = select.value;
  select.innerHTML = (rows || []).map((row) => {
    const value = escapeHtml(row[valueKey]);
    const label = escapeHtml(row[labelKey]);
    return `<option value="${value}">${label}</option>`;
  }).join("");
  if ([...select.options].some((option) => option.value === previous)) {
    select.value = previous;
  }
}

async function loadRisk() {
  const res = await api("/api/risk/rules");
  state.cache.risk = res.body.data.items || [];
  $("riskTable").innerHTML = table([
    { title: "编码", render: (r) => escapeHtml(r.code) },
    { title: "名称", render: (r) => escapeHtml(r.name) },
    { title: "规则", render: (r) => `${escapeHtml(r.field)} ${escapeHtml(r.op)} ${r.threshold}` },
    { title: "分值", render: (r) => r.score },
    { title: "状态", render: (r) => statusBadge(r.status) }
  ], state.cache.risk);
}

async function loadAudit() {
  const action = encodeURIComponent($("auditAction").value.trim());
  const result = encodeURIComponent($("auditResult").value);
  const user = encodeURIComponent($("auditUser").value.trim());
  const res = await api(`/api/audit/events?action=${action}&result=${result}&user_id=${user}&sort_by=created_at&sort_dir=DESC`);
  state.cache.audit = res.body.data.items || [];
  $("auditTable").innerHTML = renderAuditTable(state.cache.audit);
}

function renderAuditTable(rows) {
  return table([
    { title: "时间", render: (r) => new Date(Number(r.created_at)).toLocaleString() },
    { title: "Trace", render: (r) => escapeHtml(r.trace_id) },
    { title: "用户", render: (r) => `${r.user_id || ""} ${escapeHtml(r.actor || "")}` },
    { title: "动作", render: (r) => escapeHtml(r.action) },
    { title: "目标", render: (r) => `${escapeHtml(r.target_type)}:${escapeHtml(r.target_id || "")}` },
    { title: "结果", render: (r) => statusBadge(r.result) },
    { title: "耗时", render: (r) => `${r.duration_ms || 0}ms` }
  ], rows);
}

async function loadHealth() {
  const [health, metrics, audit] = await Promise.all([
    api("/admin/health"),
    api("/admin/metrics"),
    api("/admin/audit/recent")
  ]);
  $("healthBox").textContent = JSON.stringify(health.body, null, 2);
  $("metricsBox").textContent = metrics.text;
  $("adminAuditTable").innerHTML = renderAdminAudit(audit.body.events || []);
}

function renderAdminAudit(rows) {
  return table([
    { title: "Trace", render: (r) => escapeHtml(r.trace_id) },
    { title: "动作", render: (r) => escapeHtml(r.action) },
    { title: "结果", render: (r) => statusBadge(r.result) },
    { title: "详情", render: (r) => escapeHtml(r.detail) }
  ], rows);
}

async function refreshCurrent() {
  try {
    if (!state.token) return;
    if (state.view === "dashboard") await loadDashboard();
    if (state.view === "orders") await loadOrders();
    if (state.view === "inventory") await loadInventory();
    if (state.view === "users") await loadUsers();
    if (state.view === "risk") await loadRisk();
    if (state.view === "audit") await loadAudit();
    if (state.view === "health") await loadHealth();
  } catch (err) {
    showToast(err.message, "error");
  }
}

function bindEvents() {
  $("apiBase").value = state.apiBase;
  $("loginForm").addEventListener("submit", async (event) => {
    event.preventDefault();
    state.apiBase = $("apiBase").value.trim() || "http://127.0.0.1:8090";
    try {
      const body = JSON.stringify({
        username: $("loginUsername").value.trim(),
        password: $("loginPassword").value
      });
      const res = await api("/api/auth/login", { method: "POST", body });
      setSession(res.body.data.token, res.body.data.principal);
      showToast("登录成功");
      switchView("dashboard");
    } catch (err) {
      showToast(err.message, "error");
    }
  });
  $("logoutBtn").addEventListener("click", async () => {
    try {
      if (state.token) await api("/api/auth/logout", { method: "POST", body: "{}" });
    } catch (err) {
      showToast(err.message, "error");
    }
    clearSession();
  });
  $("refreshBtn").addEventListener("click", refreshCurrent);
  document.querySelectorAll("[data-report]").forEach((btn) => {
    btn.addEventListener("click", () => downloadReport(btn.dataset.report));
  });
  document.querySelectorAll("#nav button").forEach((btn) => {
    btn.addEventListener("click", () => switchView(btn.dataset.view));
  });
  document.querySelectorAll("[data-view-jump]").forEach((btn) => {
    btn.addEventListener("click", () => switchView(btn.dataset.viewJump));
  });
  $("filterOrders").addEventListener("click", loadOrders);
  $("filterInventory").addEventListener("click", loadInventory);
  $("filterAudit").addEventListener("click", loadAudit);
  if ($("previewOrderBtn")) $("previewOrderBtn").addEventListener("click", previewOrder);
  $("orderForm").addEventListener("submit", submitOrder);
  $("inventoryForm").addEventListener("submit", submitInventoryAdjust);
  $("userForm").addEventListener("submit", submitUser);
  if ($("assignRoleForm")) $("assignRoleForm").addEventListener("submit", submitAssignRole);
  if ($("revokeRoleForm")) $("revokeRoleForm").addEventListener("submit", submitRevokeRole);
  if ($("grantPermissionForm")) $("grantPermissionForm").addEventListener("submit", submitGrantPermission);
  if ($("revokePermissionForm")) $("revokePermissionForm").addEventListener("submit", submitRevokePermission);
  $("riskForm").addEventListener("submit", submitRiskRule);
  document.body.addEventListener("click", async (event) => {
    const detail = event.target.closest("[data-order-detail]");
    if (detail) {
      await loadOrderDetail(detail.dataset.orderDetail);
    }
    const action = event.target.closest("[data-order-action]");
    if (action) {
      await orderAction(action.dataset.orderAction, action.dataset.id);
    }
  });
}

async function downloadReport(name) {
  const path = `/api/reports/${name}.csv`;
  try {
    const res = await api(path, { headers: { Accept: "text/csv" } });
    const blob = new Blob([res.text], { type: "text/csv" });
    const url = URL.createObjectURL(blob);
    const link = document.createElement("a");
    link.href = url;
    link.download = `${name}.csv`;
    document.body.appendChild(link);
    link.click();
    link.remove();
    URL.revokeObjectURL(url);
    showToast("报表已生成");
  } catch (err) {
    showToast(err.message, "error");
  }
}

function orderPayloadFromForm(form) {
  const data = formData(form);
  return {
    customer_name: data.customer_name,
    items: [{
      sku: data.sku,
      warehouse_code: data.warehouse_code,
      quantity: Number(data.quantity)
    }]
  };
}

async function previewOrder() {
  const form = $("orderForm");
  const payload = orderPayloadFromForm(form);
  try {
    const res = await api("/api/orders/preview", {
      method: "POST",
      body: JSON.stringify(payload)
    });
    renderOrderPreview(res.body.data);
    showToast("order preview refreshed");
  } catch (err) {
    showToast(err.message, "error");
  }
}

function renderOrderPreview(data) {
  if (!$("orderPreview")) return;
  const warnings = (data.warnings || []).map((item) => `<li>${escapeHtml(item)}</li>`).join("");
  $("orderPreview").innerHTML = `
    <h4>Preview</h4>
    <p>${statusBadge(data.can_create ? "OK" : "ERROR")} ${statusBadge(data.expected_status || "-")}</p>
    <p>Total: ${Number(data.total_amount || 0).toFixed(2)} Risk: ${data.risk?.score || 0} ${escapeHtml(data.risk?.reason || "")}</p>
    ${warnings ? `<ul class="warning-list">${warnings}</ul>` : ""}
    ${table([
      { title: "SKU", render: (r) => escapeHtml(r.sku) },
      { title: "Warehouse", render: (r) => escapeHtml(r.warehouse_code) },
      { title: "Qty", render: (r) => r.quantity },
      { title: "Available", render: (r) => r.available_qty },
      { title: "Line", render: (r) => Number(r.line_amount || 0).toFixed(2) },
      { title: "Check", render: (r) => statusBadge(r.enough_inventory ? "OK" : "ERROR") }
    ], data.lines || [])}
  `;
}

async function submitOrder(event) {
  event.preventDefault();
  const payload = orderPayloadFromForm(event.currentTarget);
  try {
    const res = await api("/api/orders", { method: "POST", body: JSON.stringify(payload) });
    showToast(`订单已创建：${res.body.data.order_no}`);
    await loadOrders();
    await loadOrderDetail(res.body.data.id);
  } catch (err) {
    showToast(err.message, "error");
  }
}

async function submitInventoryAdjust(event) {
  event.preventDefault();
  const data = formData(event.currentTarget);
  const payload = {
    sku: data.sku,
    warehouse_code: data.warehouse_code,
    delta: Number(data.delta),
    reason: data.reason
  };
  try {
    await api("/api/inventory/adjust", { method: "POST", body: JSON.stringify(payload) });
    showToast("库存已调整");
    await loadInventory();
  } catch (err) {
    showToast(err.message, "error");
  }
}

async function submitUser(event) {
  event.preventDefault();
  const data = formData(event.currentTarget);
  const payload = {
    username: data.username,
    display_name: data.display_name || data.username,
    email: data.email,
    password: "password",
    roles: String(data.roles || "operator").split(",").map((item) => item.trim()).filter(Boolean)
  };
  try {
    await api("/api/users", { method: "POST", body: JSON.stringify(payload) });
    showToast("用户已创建");
    await loadUsers();
  } catch (err) {
    showToast(err.message, "error");
  }
}

async function submitAssignRole(event) {
  event.preventDefault();
  const data = formData(event.currentTarget);
  try {
    await api(`/api/users/${data.user_id}/roles/assign`, {
      method: "POST",
      body: JSON.stringify({ role_code: data.role_code })
    });
    showToast("role assigned");
    await loadUsers();
  } catch (err) {
    showToast(err.message, "error");
  }
}

async function submitRevokeRole(event) {
  event.preventDefault();
  const data = formData(event.currentTarget);
  try {
    await api(`/api/users/${data.user_id}/roles/revoke`, {
      method: "POST",
      body: JSON.stringify({ role_code: data.role_code })
    });
    showToast("role revoked");
    await loadUsers();
  } catch (err) {
    showToast(err.message, "error");
  }
}

async function submitGrantPermission(event) {
  event.preventDefault();
  const data = formData(event.currentTarget);
  try {
    await api(`/api/roles/${data.role_id}/permissions/grant`, {
      method: "POST",
      body: JSON.stringify({ permission_code: data.permission_code })
    });
    showToast("permission granted");
    await loadUsers();
  } catch (err) {
    showToast(err.message, "error");
  }
}

async function submitRevokePermission(event) {
  event.preventDefault();
  const data = formData(event.currentTarget);
  try {
    await api(`/api/roles/${data.role_id}/permissions/revoke`, {
      method: "POST",
      body: JSON.stringify({ permission_code: data.permission_code })
    });
    showToast("permission revoked");
    await loadUsers();
  } catch (err) {
    showToast(err.message, "error");
  }
}

async function submitRiskRule(event) {
  event.preventDefault();
  const data = formData(event.currentTarget);
  const payload = {
    code: data.code,
    name: data.name,
    field: data.field,
    op: ">=",
    threshold: Number(data.threshold),
    score: Number(data.score)
  };
  try {
    await api("/api/risk/rules", { method: "POST", body: JSON.stringify(payload) });
    showToast("风控规则已创建");
    await loadRisk();
  } catch (err) {
    showToast(err.message, "error");
  }
}

async function boot() {
  bindEvents();
  if (state.token) {
    try {
      await loadMe();
      switchView("dashboard");
      return;
    } catch (err) {
      clearSession();
    }
  }
  $("loginView").classList.remove("hidden");
  $("appView").classList.add("hidden");
}

boot();
