#ifndef ENTERPRISE_OPS_SERVICES_AUTH_SERVICE_H
#define ENTERPRISE_OPS_SERVICES_AUTH_SERVICE_H

#include "../repositories/enterprise_repository.h"
#include "security/security.h"

namespace enterprise_ops
{
namespace services
{

struct LoginResult
{
    bool ok = false;
    std::string message;
    std::string token;
    sylar::security::Principal principal;
};

class AuthService
{
public:
    typedef std::shared_ptr<AuthService> ptr;

    AuthService(repositories::EnterpriseRepository::ptr repo,
                sylar::security::BearerTokenAuthenticator::ptr token_auth);

    LoginResult login(const std::string &username,
                      const std::string &password);
    void logout(const std::string &token);
    sylar::security::Principal principalFromUser(const models::User &user) const;
    sylar::security::BearerTokenAuthenticator::ptr tokenAuthenticator() const
    {
        return m_tokenAuth;
    }

private:
    repositories::EnterpriseRepository::ptr m_repo;
    sylar::security::BearerTokenAuthenticator::ptr m_tokenAuth;
};

} // namespace services
} // namespace enterprise_ops

#endif
