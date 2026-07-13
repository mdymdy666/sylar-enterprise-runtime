#include "../sylar/log.h"
#include "../sylar/thread.h"

#include <assert.h>
#include <atomic>
#include <vector>

class MemoryLogAppender : public sylar::LogAppender
{
public:
    MemoryLogAppender()
    {
        m_formatter.reset(new sylar::LogFormatter("%p:%m%n"));
        m_defaultFormatter = m_formatter;
    }

    void log(sylar::LogEvent::ptr event) override
    {
        MutexType::Lock lock(m_mutex);
        if (event->getLevel() >= m_level)
        {
            m_lines.push_back(m_formatter->format(event));
        }
    }

    std::string toYamlString() override
    {
        return "type: MemoryLogAppender";
    }

    size_t size()
    {
        MutexType::Lock lock(m_mutex);
        return m_lines.size();
    }

    bool contains(const std::string &text)
    {
        MutexType::Lock lock(m_mutex);
        for (auto &i : m_lines)
        {
            if (i.find(text) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

private:
    std::vector<std::string> m_lines;
};

void test_level_formatter_and_yaml()
{
    sylar::Logger::ptr logger(new sylar::Logger("log_extended"));
    logger->clearAppenders();
    logger->setLevel(sylar::LogLevel::DEBUG);

    std::shared_ptr<MemoryLogAppender> appender(new MemoryLogAppender);
    appender->setLevel(sylar::LogLevel::WARN);
    logger->addAppender(appender);

    SYLAR_LOG_DEBUG(logger) << "debug filtered";
    SYLAR_LOG_WARN(logger) << "warn visible";
    SYLAR_LOG_ERROR(logger) << "error visible";

    assert(appender->size() == 2);
    assert(!appender->contains("debug filtered"));
    assert(appender->contains("WARN:warn visible"));
    assert(appender->contains("ERROR:error visible"));

    std::string yaml = logger->toYamlString();
    assert(yaml.find("log_extended") != std::string::npos);
    assert(yaml.find("MemoryLogAppender") != std::string::npos);
}

void test_multithread_logging()
{
    sylar::Logger::ptr logger(new sylar::Logger("log_threads"));
    logger->clearAppenders();
    logger->setLevel(sylar::LogLevel::DEBUG);
    std::shared_ptr<MemoryLogAppender> appender(new MemoryLogAppender);
    appender->setLevel(sylar::LogLevel::DEBUG);
    logger->addAppender(appender);

    std::atomic<int> done{0};
    std::vector<sylar::Thread::ptr> threads;
    for (int i = 0; i < 4; ++i)
    {
        threads.push_back(sylar::Thread::ptr(new sylar::Thread([&, i]() {
            for (int j = 0; j < 50; ++j)
            {
                SYLAR_LOG_INFO(logger) << "thread=" << i << " item=" << j;
            }
            ++done;
        }, "log_ext")));
    }
    for (auto &i : threads)
    {
        i->join();
    }
    assert(done == 4);
    assert(appender->size() == 200);
}

int main()
{
    sylar::InitUtil();
    test_level_formatter_and_yaml();
    test_multithread_logging();
    return 0;
}
