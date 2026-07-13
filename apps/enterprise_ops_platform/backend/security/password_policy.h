#ifndef ENTERPRISE_OPS_SECURITY_PASSWORD_POLICY_H
#define ENTERPRISE_OPS_SECURITY_PASSWORD_POLICY_H

#include <string>

namespace enterprise_ops
{
namespace app_security
{

class PasswordPolicy
{
public:
    explicit PasswordPolicy(size_t min_length = 6);
    bool validate(const std::string &password, std::string *reason = nullptr) const;

private:
    size_t m_minLength;
};

} // namespace app_security
} // namespace enterprise_ops

#endif
