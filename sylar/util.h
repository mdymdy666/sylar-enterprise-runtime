#ifndef UTIL_H
#define UTIL_H
#include <stdint.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/syscall.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <string>
// 添加在 util.h 的头部，与其他头文件放在一起
#include <cxxabi.h>
#include <sstream>
#include <sys/time.h>
// 1. 目录操作相关（DIR/dirent/opendir/readdir/closedir/DT_DIR/DT_REG）
#include <dirent.h>
// 2. 文件状态相关（stat/lstat/S_IFDIR/S_IRWXU/S_IRWXG/S_IROTH/S_IXOTH）
#include <sys/stat.h>
// 3. 文件系统操作（mkdir）
#include <sys/stat.h>
#include <unistd.h>
// 4. 进程操作（kill）
#include <signal.h>
// 5. 基础系统调用（close 等，可选但建议加）
#include <unistd.h>
#include "comment.h"
namespace sylar
{
    pid_t GetThreadId();
    uint64_t GetFiberId();
    uint64_t GetElapse(); // 程序启动后流逝的毫秒数
    uint64_t GetTime();   // 当前时间戳（秒）
    void InitUtil();      // 初始化工具类（设置启动时间）

    void BackTrace(std::vector<std::string> &bt, int size = 64, int skip = 1);
    std::string BackTraceToString(int size = 64, int skip = 2, const std::string &prefix = "");
    uint64_t GetCurrentMS();
    uint64_t GetCurrentUS();

    std::string ToUpper(const std::string &name);

    std::string ToLower(const std::string &name);

    std::string Time2Str(time_t ts = time(0), const std::string &format = "%Y-%m-%d %H:%M:%S");
    time_t Str2Time(const char *str, const char *format = "%Y-%m-%d %H:%M:%S");

    template <class T>
    const char *TypeToName()
    {
        static const char *s_name = abi::__cxa_demangle(typeid(T).name(), nullptr, nullptr, nullptr);
        return s_name;
    }
class FSUtil {
public:
    static void ListAllFile(std::vector<std::string>& files
                            ,const std::string& path
                            ,const std::string& subfix);
    static bool Mkdir(const std::string& dirname);
    static bool IsRunningPidfile(const std::string& pidfile);
    static bool Rm(const std::string& path);
    static bool Mv(const std::string& from, const std::string& to);
    static bool Realpath(const std::string& path, std::string& rpath);
    static bool Symlink(const std::string& frm, const std::string& to);
    static bool Unlink(const std::string& filename, bool exist = false);
    static std::string Dirname(const std::string& filename);
    static std::string Basename(const std::string& filename);
    static bool OpenForRead(std::ifstream& ifs, const std::string& filename
                    ,std::ios_base::openmode mode);
    static bool OpenForWrite(std::ofstream& ofs, const std::string& filename
                    ,std::ios_base::openmode mode);
};
    class StringUtil
    {
    public:
        static std::string Format(const char *fmt, ...);
        static std::string Formatv(const char *fmt, va_list ap);

        static std::string UrlEncode(const std::string &str, bool space_as_plus = true);
        static std::string UrlDecode(const std::string &str, bool space_as_plus = true);

        static std::string Trim(const std::string &str, const std::string &delimit = " \t\r\n");
        static std::string TrimLeft(const std::string &str, const std::string &delimit = " \t\r\n");
        static std::string TrimRight(const std::string &str, const std::string &delimit = " \t\r\n");

        static std::string WStringToString(const std::wstring &ws);
        static std::wstring StringToWString(const std::string &s);
    };


    //        #include <sys/time.h>

    //    int gettimeofday(struct timeval *restrict tv,
    //                     struct timezone *_Nullable restrict tz);
    //    int settimeofday(const struct timeval *tv,
    //                     const struct timezone *_Nullable tz);

}

#endif