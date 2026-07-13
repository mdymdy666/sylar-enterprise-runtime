#ifndef SYLAR_NOCOPYABLE_H
#define SYLAR_NOCOPYABLE_H
namespace sylar
{
    class Noncopyable
    {
    public:
        Noncopyable() = default;
        ~Noncopyable() = default;
        Noncopyable(const Noncopyable &) = delete;
        Noncopyable &operator=(const Noncopyable &) = delete;
    };
}
#endif