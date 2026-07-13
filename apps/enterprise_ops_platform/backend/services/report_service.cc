#include "report_service.h"

#include <sstream>

namespace enterprise_ops
{
namespace services
{

ReportService::ReportService(repositories::EnterpriseRepository::ptr repo)
    : m_repo(repo)
{
}

std::string ReportService::ordersCsv(int64_t tenant_id)
{
    repositories::ListOptions options;
    options.page.page_size = 200;
    options.page.sort_by = "id";
    options.page.sort_dir = "DESC";
    auto orders = m_repo->listOrders(tenant_id, options);
    std::stringstream ss;
    ss << "id,order_no,customer,status,payment_status,total_amount,risk_score,risk_reason\n";
    for (auto &order : orders)
    {
        ss << order.id << ","
           << csvEscape(order.order_no) << ","
           << csvEscape(order.customer_name) << ","
           << csvEscape(order.status) << ","
           << csvEscape(order.payment_status) << ","
           << order.total_amount << ","
           << order.risk_score << ","
           << csvEscape(order.risk_reason) << "\n";
    }
    return ss.str();
}

std::string ReportService::inventoryCsv(int64_t tenant_id)
{
    repositories::ListOptions options;
    options.page.page_size = 200;
    auto rows = m_repo->listInventory(tenant_id, options);
    std::stringstream ss;
    ss << "sku,product_name,warehouse,available,reserved,safety_stock,status,low_stock\n";
    for (auto &row : rows)
    {
        ss << csvEscape(row.sku) << ","
           << csvEscape(row.product_name) << ","
           << csvEscape(row.warehouse_code) << ","
           << row.available_qty << ","
           << row.reserved_qty << ","
           << row.safety_stock << ","
           << csvEscape(row.status) << ","
           << (row.available_qty <= row.safety_stock ? "true" : "false")
           << "\n";
    }
    return ss.str();
}

std::string ReportService::auditCsv(int64_t tenant_id)
{
    repositories::ListOptions options;
    options.page.page_size = 200;
    options.page.sort_by = "created_at";
    options.page.sort_dir = "DESC";
    auto rows = m_repo->listAudit(tenant_id, options);
    std::stringstream ss;
    ss << "id,created_at,trace_id,user_id,actor,action,target,result,duration_ms,detail\n";
    for (auto &row : rows)
    {
        ss << row.id << ","
           << row.created_at << ","
           << csvEscape(row.trace_id) << ","
           << row.user_id << ","
           << csvEscape(row.actor) << ","
           << csvEscape(row.action) << ","
           << csvEscape(row.target_type + ":" + row.target_id) << ","
           << csvEscape(row.result) << ","
           << row.duration_ms << ","
           << csvEscape(row.detail) << "\n";
    }
    return ss.str();
}

std::string ReportService::csvEscape(const std::string &value) const
{
    bool quote = false;
    std::string out;
    for (char c : value)
    {
        if (c == '"' || c == ',' || c == '\n' || c == '\r')
        {
            quote = true;
        }
        if (c == '"')
        {
            out += "\"\"";
        }
        else
        {
            out.push_back(c);
        }
    }
    return quote ? "\"" + out + "\"" : out;
}

} // namespace services
} // namespace enterprise_ops
