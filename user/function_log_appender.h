#ifndef SYLAR_USER_FUNCTION_LOG_APPENDER_H
#define SYLAR_USER_FUNCTION_LOG_APPENDER_H

#include "../sylar/log.h"

#include <functional>

namespace sylar_user
{

class FunctionLogAppender : public sylar::LogAppender
{
public:
    typedef std::shared_ptr<FunctionLogAppender> ptr;
    typedef std::function<void(const std::string &line,
                               sylar::LogEvent::ptr event)> Callback;

    explicit FunctionLogAppender(Callback cb)
        : m_cb(cb)
    {
        m_formatter.reset(new sylar::LogFormatter("%d{%Y-%m-%d %H:%M:%S}%T[%p]%T%m%n"));
        m_defaultFormatter = m_formatter;
    }

    void log(sylar::LogEvent::ptr event) override
    {
        MutexType::Lock lock(m_mutex);
        if (!m_cb || event->getLevel() < m_level)
        {
            return;
        }
        m_cb(m_formatter->format(event), event);
    }

    std::string toYamlString() override
    {
        return "type: FunctionLogAppender";
    }

private:
    Callback m_cb;
};

} // namespace sylar_user

#endif
