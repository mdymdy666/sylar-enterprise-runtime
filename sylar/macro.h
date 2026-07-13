#ifndef SYLAR_MACOR_H
#define SYLAR_MACOR_H
#include <cstring>
#include <iostream>
#include <assert.h>
#include <execinfo.h>
#include "util.h"
#include "log.h"

#if defined __GNUC__ || defined __llvm__
/// LIKCLY 宏的封装, 告诉编译器优化,条件大概率成立
#   define SYLAR_LIKELY(x)       __builtin_expect(!!(x), 1)
/// LIKCLY 宏的封装, 告诉编译器优化,条件大概率不成立
#   define SYLAR_UNLIKELY(x)     __builtin_expect(!!(x), 0)
#else
#   define SYLAR_LIKELY(x)      (x)
#   define SYLAR_UNLIKELY(x)      (x)
#endif
#define SYLAR_ASSERT(x)                                                                 \
    if (!(x))                                                                           \
    {                                                                                   \
        SYLAR_LOG_ERROR(SYLAR_ERROR_LOGGER()) << "ASSERTION: " #x                          \
                                           << "\nbacktraece:\n"                         \
                                           << sylar::BackTraceToString(100, 2, "    "); \
        assert(x);                                                                      \
    }

#define SYLAR_ASSERT2(x, w)                                                             \
    if (!(x))                                                                           \
    {                                                                                   \
        SYLAR_LOG_ERROR(SYLAR_ERROR_LOGGER()) << "ASSERTION: " #x                          \
                                           << "\n"                                      \
                                           << w                                         \
                                           << "\nbacktraece:\n"                         \
                                           << sylar::BackTraceToString(100, 2, "    "); \
        assert(x);                                                                      \
    }

#endif