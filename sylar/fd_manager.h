#ifndef SYLAR_FD_MANAGER
#define SYLAR_FD_MANAGER

#include <memory>
#include "iomanager.h"
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include "singleton.h"
#include <time.h>
#include <unistd.h>
// 通用系统调用/类型定义（如 ssize_t、fd_set 等）

// 部分系统（如 FreeBSD）可能需要此头文件补充 socket 常量
#include <netinet/in.h>

#include "thread.h"
namespace sylar
{
    class FdCtx : public std::enable_shared_from_this<FdCtx>
    {
    public:
        typedef std::shared_ptr<FdCtx> ptr;
        FdCtx(int fd);
        ~FdCtx();
        bool init();
        bool close();
        bool isInit() const { return m_isInit; }
        bool isSocket() const { return m_isSocket; }
        bool isClosed() const { return m_isClosed; }
       
        void setUserNonblock(bool v) { m_userNonblock = v; }
        bool getUserNonblock() const { return m_userNonblock; }
        void setTimeout(int type, uint64_t v);
        uint64_t getTimeout(int type);
        void setSystNonblock(bool v) { m_sysNonblock = v; }
        bool getSysNonblock() const { return m_sysNonblock; }
    private:
        bool m_isInit : 1;
        bool m_isSocket : 1;
        bool m_sysNonblock : 1;
        bool m_userNonblock : 1;
        bool m_isClosed : 1;

        int m_fd;
        uint64_t m_recvTimeout;
        uint64_t m_sendTimeout;
    };
    class FdManager
    {
    public:
        typedef RWMutex RWMutexType;
        FdManager();
        FdCtx::ptr get(int fd, bool auto_create = false);
        void del(int fd);

    private:
        RWMutexType m_mutex;
        std::vector<FdCtx::ptr> m_datas;
    };
    typedef Singleton<FdManager> FdMgr;

}

#endif