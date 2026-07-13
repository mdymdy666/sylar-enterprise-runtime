#ifndef SYLAR_HOOK_H
#define SYLAR_HOOK_H
#include <unistd.h>
#include "log.h"

#include "fiber.h"
#include "iomanager.h"
#include <dlfcn.h>
#include <time.h>
#include <sys/socket.h>
#include "config.h"

#include <sys/types.h>
#include <functional>
#include <sys/uio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include "fd_manager.h"

namespace sylar
{
    bool is_hook_enable();
    void set_hook_enable(bool flag);
}
extern "C"
{
    // sleep
    typedef unsigned int (*sleep_func)(unsigned int seconds);
    extern sleep_func sleep_f;
    typedef int (*usleep_func)(useconds_t usec);
    extern usleep_func usleep_f;
    typedef int (*nanosleep_func)(const struct timespec *req, struct timespec *rem);
    extern nanosleep_func nanosleep_f;

    // socket_about_rw
    typedef int (*socket_func)(int domain, int type, int protocol);
    extern socket_func socket_f;

    typedef int (*connect_func)(int sockfd, const struct sockaddr *addr, socklen_t addrlen);
    extern connect_func connect_f;

    typedef int (*accept_func)(int sockfd, struct sockaddr *addr, socklen_t *addrlen);
    extern accept_func accept_f;

    // about read
    typedef ssize_t (*read_func)(int fd, void *buf, size_t count);
    extern read_func read_f;

    typedef ssize_t (*readv_func)(int fd, const struct iovec *iov, int iovcnt);
    extern readv_func readv_f;

    typedef ssize_t (*recv_func)(int sockfd, void *buf, size_t len, int flags);
    extern recv_func recv_f;


    typedef ssize_t (*recvfrom_func)(int sockfd, void *buf, size_t len, int flags,struct sockaddr * src_addr,socklen_t * addrlen);
    extern recvfrom_func recvfrom_f;

    typedef ssize_t (*recvmsg_func)(int sockfd, struct msghdr *msg, int flags);
    extern recvmsg_func recvmsg_f;

    // about write
    typedef ssize_t (*write_func)(int fd, const void *buf, size_t count);
    extern write_func write_f;

    typedef ssize_t (*writev_func)(int fd, const struct iovec *iov, int iovcnt);
    extern writev_func writev_f;

    typedef ssize_t (*send_func)(int sockfd, const void *buf, size_t len, int flags);
    extern send_func send_f;

    typedef ssize_t (*sendto_func)(int sockfd, const void *buf, size_t len, int flags, const struct sockaddr *dest_addr, socklen_t addrlen);
    extern sendto_func sendto_f;

    typedef ssize_t (*sendmsg_func)(int sockfd, const struct msghdr *msg, int flags);
    extern sendmsg_func sendmsg_f;

    // close
    typedef int (*close_func)(int fd);
    extern close_func close_f;

    // operate socket io
    typedef int (*fcntl_func)(int fd, int cmd, ... /* arg */);
    extern fcntl_func fcntl_f;

    typedef int (*ioctl_func)(int fd, unsigned long request, ...);
    extern ioctl_func ioctl_f;

    typedef int (*getsockopt_func)(int sockfd, int level, int optname, void *optval, socklen_t *optlen);
    extern getsockopt_func getsockopt_f;

    typedef int (*setsockopt_func)(int sockfd, int level, int optname, const void *optval, socklen_t optlen);
    extern setsockopt_func setsockopt_f;

    extern  int connect_with_timeout(int sockfd, const struct sockaddr *addr, socklen_t addrlen, uint64_t timeout_ms);
}
// ssize_t read(int fd, void buf[.count], size_t count);
// int accept(int sockfd, struct sockaddr *_Nullable restrict addr,socklen_t *_Nullable restrict addrlen);
// int connect(int sockfd, const struct sockaddr *addr,
//                    socklen_t addrlen);
//  int nanosleep(const struct timespec *req,
//                      struct timespec *_Nullable rem);

//  unsigned int sleep(unsigned int seconds);
//   int usleep(useconds_t usec);
#endif