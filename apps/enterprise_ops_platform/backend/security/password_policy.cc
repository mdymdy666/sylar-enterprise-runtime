#include "password_policy.h"

namespace enterprise_ops
{
namespace app_security
{

PasswordPolicy::PasswordPolicy(size_t min_length)
    : m_minLength(min_length)
{
}

bool PasswordPolicy::validate(const std::string &password,
                              std::string *reason) const
{
    if (password.size() < m_minLength)
    {
        if (reason)
        {
            *reason = "password is shorter than policy minimum";
        }
        return false;
    }
    return true;
}

} // namespace app_security
} // namespace enterprise_ops
