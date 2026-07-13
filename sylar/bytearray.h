#ifndef SYLAR_BYTEARRAY_H
#define SYLAR_BYTEARRAY_H

#include <memory>
#include <string>
#include <stdint.h>
#include <sys/types.h>
#include <sys/socket.h> // 用于iovec结构体
#include <vector>

namespace sylar
{

    /**
     * @brief 字节数组类
     * @details 用于网络通信、数据序列化/反序列化的高效字节操作容器，核心特性：
     * 1. 基于链表节点的动态内存管理，避免单次大内存分配
     * 2. 支持大小端字节序切换（默认小端）
     * 3. 支持固定长度(Fixed)和变长(Varint)整数/浮点数读写
     * 4. 支持多种长度编码的字符串读写（F16/F32/F64/Vint）
     * 5. 提供分散/聚合IO（iovec）的缓冲区接口，适配socket读写
     */
    class ByteArray
    {
    public:
        /// 智能指针类型定义
        typedef std::shared_ptr<ByteArray> ptr;

        /**
         * @brief 字节数组的内存节点结构体
         * @details 采用链表式内存管理，每个节点管理一段连续内存，避免单次大内存分配
         */
        struct Node
        {
            /**
             * @brief 构造指定大小的内存节点
             * @param s 节点内存大小（字节）
             */
            Node(size_t s);

            /// 默认构造函数
            Node();

            /// 析构函数（释放节点内存）
            ~Node();

            char *ptr;   ///< 节点内存起始地址
            Node *next;  ///< 下一个节点的指针（链表结构）
            size_t size; ///< 节点内存大小（字节）
        };

        /**
         * @brief 构造函数
         * @param base_size 单个内存节点的基础大小（默认4096字节）
         * @details 初始化链表根节点，设置默认字节序（小端）
         */
        ByteArray(size_t base_size = 4096);

        /// 析构函数（释放所有链表节点内存）
        ~ByteArray();

        // ====================== 写操作 - 固定长度整数（Fixed Length） ======================
        /**
         * @brief 写入固定长度int8_t（1字节）
         * @param value 要写入的int8_t值
         * @details 直接写入1字节，不做字节序转换（单字节无字节序）
         */
        void writeFint8(int8_t value);

        /**
         * @brief 写入固定长度uint8_t（1字节）
         * @param value 要写入的uint8_t值
         */
        void writeFuint8(uint8_t value);

        /**
         * @brief 写入固定长度int16_t（2字节）
         * @param value 要写入的int16_t值
         * @details 按当前字节序（大/小端）写入2字节
         */
        void writeFint16(int16_t value);

        /**
         * @brief 写入固定长度uint16_t（2字节）
         * @param value 要写入的uint16_t值
         * @details 按当前字节序（大/小端）写入2字节
         */
        void writeFuint16(uint16_t value);

        /**
         * @brief 写入固定长度int32_t（4字节）
         * @param value 要写入的int32_t值
         * @details 按当前字节序（大/小端）写入4字节
         */
        void writeFint32(int32_t value);

        /**
         * @brief 写入固定长度uint32_t（4字节）
         * @param value 要写入的uint32_t值
         * @details 按当前字节序（大/小端）写入4字节
         */
        void writeFuint32(uint32_t value);

        /**
         * @brief 写入固定长度int64_t（8字节）
         * @param value 要写入的int64_t值
         * @details 按当前字节序（大/小端）写入8字节
         */
        void writeFint64(int64_t value);

        /**
         * @brief 写入固定长度uint64_t（8字节）
         * @param value 要写入的uint64_t值
         * @details 按当前字节序（大/小端）写入8字节
         */
        void writeFuint64(uint64_t value);

        // ====================== 写操作 - 变长整数（Varint，Protobuf风格） ======================
        /**
         * @brief 写入变长int32_t（1~5字节）
         * @param value 要写入的int32_t值
         * @details 先ZigZag编码转换为无符号数，再按Varint规则写入（小端）
         */
        void writeInt32(int32_t value);

        /**
         * @brief 写入变长uint32_t（1~5字节）
         * @param value 要写入的uint32_t值
         * @details 按Protobuf Varint规则写入（小端，最高位为延续位）
         */
        void writeUint32(uint32_t value);

        /**
         * @brief 写入变长int64_t（1~10字节）
         * @param value 要写入的int64_t值
         * @details 先ZigZag编码转换为无符号数，再按Varint规则写入（小端）
         */
        void writeInt64(int64_t value);

        /**
         * @brief 写入变长uint64_t（1~10字节）
         * @param value 要写入的uint64_t值
         * @details 按Protobuf Varint规则写入（小端，最高位为延续位）
         */
        void writeUint64(uint64_t value);

        // ====================== 写操作 - 浮点数 ======================
        /**
         * @brief 写入float（4字节）
         * @param value 要写入的float值
         * @details 先转换为4字节二进制表示，再按当前字节序写入
         */
        void writeFloat(float value);

        /**
         * @brief 写入double（8字节）
         * @param value 要写入的double值
         * @details 先转换为8字节二进制表示，再按当前字节序写入
         */
        void writeDouble(double value);

        // ====================== 写操作 - 字符串 ======================
        /**
         * @brief 写入字符串（前缀为uint16_t固定长度）
         * @param value 要写入的字符串（UTF-8）
         * @details 先写入uint16_t长度（2字节，固定），再写入字符串字节内容
         */
        void writeStringF16(const std::string &value);

        /**
         * @brief 写入字符串（前缀为uint32_t固定长度）
         * @param value 要写入的字符串（UTF-8）
         * @details 先写入uint32_t长度（4字节，固定），再写入字符串字节内容
         */
        void writeStringF32(const std::string &value);

        /**
         * @brief 写入字符串（前缀为uint64_t固定长度）
         * @param value 要写入的字符串（UTF-8）
         * @details 先写入uint64_t长度（8字节，固定），再写入字符串字节内容
         */
        void writeStringF64(const std::string &value);

        /**
         * @brief 写入字符串（前缀为Varint变长长度）
         * @param value 要写入的字符串（UTF-8）
         * @details 先写入uint64_t Varint长度，再写入字符串字节内容（Protobuf风格）
         */
        void writeStringVint(const std::string &value);

        /**
         * @brief 写入字符串（无前缀长度）
         * @param value 要写入的字符串（UTF-8）
         * @details 直接写入字符串字节内容，无长度标识（需手动约定结束规则）
         */
        void writeStringWithoutLength(const std::string &value);

        // ====================== 读操作 - 固定长度整数 ======================
        /**
         * @brief 读取固定长度int8_t（1字节）
         * @return 读取的int8_t值
         * @exception 若剩余可读字节不足1，抛出异常
         */
        int8_t readFint8();

        /**
         * @brief 读取固定长度uint8_t（1字节）
         * @return 读取的uint8_t值
         * @exception 若剩余可读字节不足1，抛出异常
         */
        uint8_t readFuint8();

        /**
         * @brief 读取固定长度int16_t（2字节）
         * @return 读取的int16_t值（已转换为当前字节序）
         * @exception 若剩余可读字节不足2，抛出异常
         */
        int16_t readFint16();

        /**
         * @brief 读取固定长度uint16_t（2字节）
         * @return 读取的uint16_t值（已转换为当前字节序）
         * @exception 若剩余可读字节不足2，抛出异常
         */
        uint16_t readFuint16();

        /**
         * @brief 读取固定长度int32_t（4字节）
         * @return 读取的int32_t值（已转换为当前字节序）
         * @exception 若剩余可读字节不足4，抛出异常
         */
        int32_t readFint32();

        /**
         * @brief 读取固定长度uint32_t（4字节）
         * @return 读取的uint32_t值（已转换为当前字节序）
         * @exception 若剩余可读字节不足4，抛出异常
         */
        uint32_t readFuint32();

        /**
         * @brief 读取固定长度int64_t（8字节）
         * @return 读取的int64_t值（已转换为当前字节序）
         * @exception 若剩余可读字节不足8，抛出异常
         */
        int64_t readFint64();

        /**
         * @brief 读取固定长度uint64_t（8字节）
         * @return 读取的uint64_t值（已转换为当前字节序）
         * @exception 若剩余可读字节不足8，抛出异常
         */
        uint64_t readFuint64();

        // ====================== 读操作 - 变长整数 ======================
        /**
         * @brief 读取变长int32_t（1~5字节）
         * @return 读取的int32_t值（已ZigZag解码）
         * @exception 若剩余可读字节不足/Varint格式错误，抛出异常
         */
        int32_t readInt32();

        /**
         * @brief 读取变长uint32_t（1~5字节）
         * @return 读取的uint32_t值
         * @exception 若剩余可读字节不足/Varint格式错误，抛出异常
         */
        uint32_t readUint32();

        /**
         * @brief 读取变长int64_t（1~10字节）
         * @return 读取的int64_t值（已ZigZag解码）
         * @exception 若剩余可读字节不足/Varint格式错误，抛出异常
         */
        int64_t readInt64();

        /**
         * @brief 读取变长uint64_t（1~10字节）
         * @return 读取的uint64_t值
         * @exception 若剩余可读字节不足/Varint格式错误，抛出异常
         */
        uint64_t readUint64();

        // ====================== 读操作 - 浮点数 ======================
        /**
         * @brief 读取float（4字节）
         * @return 读取的float值（已转换为当前字节序）
         * @exception 若剩余可读字节不足4，抛出异常
         */
        float readFloat();

        /**
         * @brief 读取double（8字节）
         * @return 读取的double值（已转换为当前字节序）
         * @exception 若剩余可读字节不足8，抛出异常
         */
        double readDouble();

        // ====================== 读操作 - 字符串 ======================
        /**
         * @brief 读取字符串（前缀为uint16_t固定长度）
         * @return 读取的UTF-8字符串
         * @exception 若剩余可读字节不足（2+长度），抛出异常
         */
        std::string readStringF16();

        /**
         * @brief 读取字符串（前缀为uint32_t固定长度）
         * @return 读取的UTF-8字符串
         * @exception 若剩余可读字节不足（4+长度），抛出异常
         */
        std::string readStringF32();

        /**
         * @brief 读取字符串（前缀为uint64_t固定长度）
         * @return 读取的UTF-8字符串
         * @exception 若剩余可读字节不足（8+长度），抛出异常
         */
        std::string readStringF64();

        /**
         * @brief 读取字符串（前缀为Varint变长长度）
         * @return 读取的UTF-8字符串
         * @exception 若剩余可读字节不足（Varint长度+字符串长度），抛出异常
         */
        std::string readStringVint();

        // ====================== 通用操作 ======================
        /**
         * @brief 清空字节数组
         * @details 释放所有节点内存，重置位置、容量、大小等状态
         */
        void clear();

        /**
         * @brief 写入任意字节数据
         * @param buf 数据缓冲区指针（非空）
         * @param size 要写入的字节数（>0）
         * @details 自动扩展内存节点以容纳数据
         */
        void write(const void *buf, size_t size);

        /**
         * @brief 读取任意字节数据
         * @param buf 数据缓冲区指针（非空，需提前分配足够空间）
         * @param size 要读取的字节数（>0）
         * @exception 若剩余可读字节不足size，抛出异常
         */
        void read(void *buf, size_t size);

        /**
         * @brief 从指定位置读取任意字节数据（不修改当前读取位置）
         * @param buf 数据缓冲区指针（非空）
         * @param size 要读取的字节数（>0）
         * @param position 读取起始位置（相对于字节数组开头）
         * @exception 若position+size超出总大小，抛出异常
         */
        void read(void *buf, size_t size, size_t position) const;

        /**
         * @brief 获取当前读取位置
         * @return 当前读取位置（字节数，相对于数组开头）
         */
        size_t getPosition() const { return m_position; }

        /**
         * @brief 设置当前读取位置
         * @param v 新的读取位置（字节数）
         * @exception 若v超出总大小，抛出异常
         */
        void setPosition(size_t v);

        /**
         * @brief 将字节数组内容写入文件
         * @param name 文件名（全路径/相对路径）
         * @return 成功返回true，失败返回false
         */
        bool writeToFile(const std::string &name) const;

        /**
         * @brief 从文件读取内容到字节数组（覆盖原有内容）
         * @param name 文件名（全路径/相对路径）
         * @return 成功返回true，失败返回false
         */
        bool readFromFile(const std::string &name);

        /**
         * @brief 获取单个内存节点的基础大小
         * @return 基础大小（字节）
         */
        size_t getBaseSize() const { return m_baseSize; }

        /**
         * @brief 获取剩余可读字节数
         * @return 剩余可读字节数 = 总大小 - 当前读取位置
         */
        size_t getReadSize() const { return m_size - m_position; }

        /**
         * @brief 判断当前字节序是否为小端
         * @return 小端返回true，大端返回false
         */
        bool isLittleEndian() const;

        /**
         * @brief 设置字节序（大/小端）
         * @param val true=小端，false=大端
         */
        void setIsLittleEndian(bool val);

        /**
         * @brief 转换为字符串（按ASCII字符解析）
         * @return 转换后的字符串
         */
        std::string toString() const;

        /**
         * @brief 转换为十六进制字符串（每个字节占2位）
         * @return 十六进制字符串（大写）
         */
        std::string toHexString() const;

        /**
         * @brief 获取可读缓冲区（分散IO）
         * @param buffers 输出参数：iovec数组（包含内存节点的地址和长度）
         * @param len 要获取的最大字节数（默认~0ull=全部）
         * @return 实际可读取的字节数
         * @details 用于readv等分散读接口，避免内存拷贝
         */
        uint64_t getReadBuffers(std::vector<iovec> &buffers, uint64_t len = ~0ull) const;

        /**
         * @brief 从指定位置获取可读缓冲区（分散IO）
         * @param buffers 输出参数：iovec数组
         * @param len 要获取的最大字节数
         * @param position 起始位置
         * @return 实际可读取的字节数
         * @details 不修改当前读取位置，用于随机读取
         */
        uint64_t getReadBuffers(std::vector<iovec> &buffers, uint64_t len, uint64_t position) const;

        /**
         * @brief 获取可写缓冲区（聚合IO）
         * @param buffers 输出参数：iovec数组
         * @param len 要获取的最大字节数
         * @return 实际可写入的字节数
         * @details 用于writev等聚合写接口，自动扩展内存节点
         */
        uint64_t getWriteBuffers(std::vector<iovec> &buffers, uint64_t len);

        /**
         * @brief 获取字节数组总大小
         * @return 总字节数
         */
        size_t getSize() const { return m_size; }

    private:
        /**
         * @brief 扩展内存容量以容纳指定大小的写入数据
         * @param size 需要新增的最小容量（字节）
         * @details 自动创建新的内存节点并链接到链表
         */
        void addCapacity(size_t size);

        /**
         * @brief 获取当前可写入的剩余容量
         * @return 剩余容量 = 总容量 - 当前读取位置
         */
        size_t getCapacity() const { return m_capacity - m_position; }

    private:
        size_t m_baseSize; ///< 单个内存节点的基础大小（字节）
        size_t m_position; ///< 当前读取位置（字节数，相对于数组开头）
        size_t m_capacity; ///< 总容量（所有节点的内存大小之和）
        size_t m_size;     ///< 实际已写入的字节数（有效数据大小）
        int8_t m_endian;   ///< 字节序标识：1=小端（默认），0=大端
        Node *m_root;      ///< 链表根节点（第一个节点）
        Node *m_cur;       ///< 当前操作的节点（读写位置所在节点）
    };

}

#endif