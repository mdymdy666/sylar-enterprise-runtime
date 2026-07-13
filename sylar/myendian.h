#ifndef SYLAR_MYENDIAN_H
#define SYLAR_MYENDIAN_H

#define SYLAR_LITTLE_ENDIAN 1
#define SYLAR_BIG_ENDIAN 2
#include <stdint.h>
#include <byteswap.h>
#include <endian.h>
#include <type_traits>

namespace sylar
{
    template <class T>
    typename std::enable_if<sizeof(T) == sizeof(uint64_t), T>::type
    byteswap(T value)
    {
        return (T)bswap_64((uint64_t)value);
    }

    template <class T>
    typename std::enable_if<sizeof(T) == sizeof(uint32_t), T>::type
    byteswap(T value)
    {
        return (T)bswap_32((uint32_t)value);
    }

    template <class T>
    typename std::enable_if<sizeof(T) == sizeof(uint16_t), T>::type
    byteswap(T value)
    {
        return (T)bswap_16((uint16_t)value);
    }

    
#if BYTE_ORDER == BIG_ENDIAN

#define SYLAR_BYTE_ORDER SYLAR_BIG_ENDIAN

#elif BYTE_ORDER == LITTLE_ENDIAN

#define SYLAR_BYTE_ORDER SYLAR_LITTLE_ENDIAN

#endif

#if SYLAR_BYTE_ORDER == SYLAR_BIG_ENDIAN
    template <class T>
    T byteswapOnLittleEndian(T t)
    {
        return t;
    }

    template <class T>
    T byteswapOnBigEndian(T t)
    {
        return byteswap(t);
    }
#elif SYLAR_BYTE_ORDER == SYLAR_LITTLE_ENDIAN
    template <class T>
    T byteswapOnLittleEndian(T t)
    {
        return byteswap(t);
    }

    template <class T>
    T byteswapOnBigEndian(T t)
    {
        return t;
    }

#endif

}

#endif