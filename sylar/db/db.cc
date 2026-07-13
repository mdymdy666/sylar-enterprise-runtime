#include "db.h"

namespace sylar
{
namespace db
{

DBException::DBException(int code, const std::string &message)
    : std::runtime_error(message),
      m_code(code)
{
}

} // namespace db
} // namespace sylar
