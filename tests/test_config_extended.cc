#include "../sylar/config.h"
#include "../sylar/thread.h"

#include <assert.h>
#include <atomic>
#include <vector>
#include <yaml-cpp/yaml.h>

void test_scalar_container_and_listener()
{
    auto port = sylar::Config::Lookup("codex.config.port", 8080, "test port");
    auto vec = sylar::Config::Lookup("codex.config.values",
                                     std::vector<int>{1, 2}, "test values");
    auto kv = sylar::Config::Lookup("codex.config.kv",
                                    std::map<std::string, int>{{"old", 1}},
                                    "test map");

    std::atomic<int> listener_called{0};
    port->addListener([&](const int &old_value, const int &new_value) {
        assert(old_value == 8080);
        assert(new_value == 9090);
        ++listener_called;
    });

    YAML::Node node = YAML::Load(
        "codex:\n"
        "  config:\n"
        "    port: 9090\n"
        "    values: [3, 4, 5]\n"
        "    kv:\n"
        "      one: 1\n"
        "      two: 2\n");
    sylar::Config::LoadFromYaml(node);

    assert(port->getValue() == 9090);
    assert(listener_called == 1);
    assert(vec->getValue().size() == 3);
    assert(vec->getValue()[2] == 5);
    assert(kv->getValue().at("two") == 2);
}

void test_invalid_and_duplicate_type()
{
    auto port = sylar::Config::Lookup<int>("codex.config.port");
    assert(port);
    assert(!port->fromString("not-an-int"));
    assert(port->getValue() == 9090);

    auto wrong_type = sylar::Config::Lookup("codex.config.port",
                                            std::string("bad"),
                                            "wrong type");
    assert(!wrong_type);
}

void test_multithread_set_value()
{
    auto value = sylar::Config::Lookup("codex.config.thread_value", 0,
                                       "thread value");
    std::atomic<int> callback_count{0};
    value->addListener([&](const int &, const int &) {
        ++callback_count;
    });

    std::vector<sylar::Thread::ptr> threads;
    for (int i = 1; i <= 8; ++i)
    {
        threads.push_back(sylar::Thread::ptr(new sylar::Thread([value, i]() {
            value->setValue(i);
        }, "cfg_ext")));
    }
    for (auto &i : threads)
    {
        i->join();
    }
    assert(value->getValue() >= 1);
    assert(callback_count >= 1);
}

int main()
{
    test_scalar_container_and_listener();
    test_invalid_and_duplicate_type();
    test_multithread_set_value();
    return 0;
}
