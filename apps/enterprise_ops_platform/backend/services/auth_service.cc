#include "auth_service.h"

namespace enterprise_ops
{
namespace services
{

AuthService::AuthService(repositories::EnterpriseRepository::ptr repo,
                         sylar::security::BearerTokenAuthenticator::ptr token_auth)
    : m_repo(repo),
      m_tokenAuth(token_auth ? token_auth : sylar::security::BearerTokenAuthenticator::ptr(new sylar::security::BearerTokenAuthenticator))
{
}

LoginResult AuthService::login(const std::string &username,
                               const std::string &password)
{
    LoginResult result;
    models::User user = m_repo->findUserByUsername(username);
    if (!user.id)
    {
        result.message = "invalid username or password";
        return result;
    }
    if (!sylar::security::VerifyPassword(password, user.password_salt,
                                         user.password_hash))
    {
        result.message = "invalid username or password";
        return result;
    }
    result.ok = true;
    result.message = "ok";
    result.principal = principalFromUser(user);
    result.token = sylar::security::GenerateToken(user.username, user.id);
    m_tokenAuth->addToken(result.token, result.principal,
                          sylar::GetCurrentMS() + 8 * 3600 * 1000);
    return result;
}

void AuthService::logout(const std::string &token)
{
    if (!token.empty())
    {
        m_tokenAuth->revokeToken(token);
    }
}

sylar::security::Principal AuthService::principalFromUser(const models::User &user) const
{
    sylar::security::Principal principal;
    principal.authenticated = true;
    principal.subject = user.username;
    principal.tenant_id = user.tenant_id;
    principal.user_id = user.id;
    principal.display_name = user.display_name;
    principal.roles.insert(user.roles.begin(), user.roles.end());
    principal.permissions.insert(user.permissions.begin(), user.permissions.end());
    principal.attributes["email"] = user.email;
    return principal;
}

} // namespace services
} // namespace enterprise_ops
