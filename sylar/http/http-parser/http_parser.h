/*
 * 版权所有 (C) Joyent 公司及其他 Node.js 贡献者。保留所有权利。
 *
 * 特此授予免费使用许可，允许任何人获取本软件及相关文档文件（以下简称"软件"）的副本，
 * 不受限制地处理该软件，包括但不限于使用、复制、修改、合并、发布、分发、再许可
 * 和/或销售软件副本的权利，并且允许向其提供该软件的人做出同样的行为，但须满足以下条件：
 *
 * 上述版权声明和本许可声明应包含在软件的所有副本或实质性部分中。
 *
 * 本软件按"原样"提供，不附带任何形式的明示或暗示担保，包括但不限于适销性、
 * 针对特定用途的适用性和非侵权性的担保。在任何情况下，作者或版权持有人均不对
 * 任何索赔、损害赔偿或其他责任承担责任，无论是在合同诉讼、侵权诉讼或其他诉讼中，
 * 该责任源于、产生于本软件或使用本软件或其他与本软件相关的交易中。
 */
#ifndef http_parser_h
#define http_parser_h
#ifdef __cplusplus
extern "C" { // 保证 C++ 编译器可以正确编译该 C 语言代码
#endif

/* 每次修改以下版本号时，也需要同步更新 Makefile 中的 SONAME 版本 */
#define HTTP_PARSER_VERSION_MAJOR 2  // 主版本号
#define HTTP_PARSER_VERSION_MINOR 9  // 次版本号
#define HTTP_PARSER_VERSION_PATCH 2  // 补丁版本号

#include <stddef.h>
// Windows 平台兼容性处理：针对低版本 MSVC 编译器，手动定义固定宽度整数类型
#if defined(_WIN32) && !defined(__MINGW32__) && \
  (!defined(_MSC_VER) || _MSC_VER<1600) && !defined(__WINE__)
#include <BaseTsd.h>
typedef __int8 int8_t;
typedef unsigned __int8 uint8_t;
typedef __int16 int16_t;
typedef unsigned __int16 uint16_t;
typedef __int32 int32_t;
typedef unsigned __int32 uint32_t;
typedef __int64 int64_t;
typedef unsigned __int64 uint64_t;
#else
// 非 Windows 平台或高版本编译器，直接使用标准 stdint.h 中的固定宽度整数类型
#include <stdint.h>
#endif

/*
 * 编译时可定义 -DHTTP_PARSER_STRICT=0 关闭严格校验，以提升解析速度
 * 严格校验模式下会检查更多 HTTP 规范中的语法细节，默认开启（值为 1）
 */
#ifndef HTTP_PARSER_STRICT
# define HTTP_PARSER_STRICT 1
#endif

/*
 * HTTP 最大请求头大小限制。如果在包含此头文件前未定义该宏，则使用默认值。
 * 如需修改最大头大小，可在编译环境中定义（例如：-DHTTP_MAX_HEADER_SIZE=<自定义值>）。
 * 如需移除头大小限制，可将其定义为一个极大值（例如：-DHTTP_MAX_HEADER_SIZE=0x7fffffff）
 */
#ifndef HTTP_MAX_HEADER_SIZE
# define HTTP_MAX_HEADER_SIZE (80*1024)  // 默认最大头大小：80KB
#endif

// 前向声明：HTTP 解析器结构体和解析器配置结构体
typedef struct http_parser http_parser;
typedef struct http_parser_settings http_parser_settings;


/*
 * 解析回调函数说明：
 * 1. 所有回调函数返回非 0 值表示解析出错，解析器会立即停止执行。
 * 2. 唯一例外：on_headers_complete 回调（HTTP 响应解析场景）
 *    - 返回 1：告知解析器无需期望后续的响应体（适用于 HEAD 请求，此类请求虽可能包含
 *      Content-Length 或 Transfer-Encoding: chunked 头，但实际无响应体）
 *    - 返回 2：告知解析器既无需期望响应体，也无需期望该连接上的任何后续响应（适用于 CONNECT 请求）
 * 3. 数据回调函数（http_data_cb）不返回完整数据块，对于同一个字符串（如 URL、响应状态），
 *    可能会被多次调用，每次仅提供部分字符数据，需要上层业务自行拼接完整数据。
 */
// 数据类型回调函数：用于接收解析过程中的分段数据（URL、头字段、响应体等）
typedef int (*http_data_cb) (http_parser*, const char *at, size_t length);
// 无数据回调函数：用于接收解析过程中的关键事件（消息开始、头解析完成、消息完成等）
typedef int (*http_cb) (http_parser*);


/*
 * HTTP 响应状态码定义
 * 采用宏映射方式定义，覆盖 HTTP 1.1 规范中的所有标准状态码，分为 5 大类：
 * 1xx：信息性状态码（请求已接收，继续处理）
 * 2xx：成功状态码（请求已被成功接收、理解并处理）
 * 3xx：重定向状态码（需要客户端进一步操作以完成请求）
 * 4xx：客户端错误状态码（请求包含语法错误或无法被服务器处理）
 * 5xx：服务器错误状态码（服务器在处理合法请求时发生内部错误）
 */
#define HTTP_STATUS_MAP(XX)                                                 \
  XX(100, CONTINUE,                        Continue)                        \
  XX(101, SWITCHING_PROTOCOLS,             Switching Protocols)             \
  XX(102, PROCESSING,                      Processing)                      \
  XX(200, OK,                              OK)                              \
  XX(201, CREATED,                         Created)                         \
  XX(202, ACCEPTED,                        Accepted)                        \
  XX(203, NON_AUTHORITATIVE_INFORMATION,   Non-Authoritative Information)   \
  XX(204, NO_CONTENT,                      No Content)                      \
  XX(205, RESET_CONTENT,                   Reset Content)                   \
  XX(206, PARTIAL_CONTENT,                 Partial Content)                 \
  XX(207, MULTI_STATUS,                    Multi-Status)                    \
  XX(208, ALREADY_REPORTED,                Already Reported)                \
  XX(226, IM_USED,                         IM Used)                         \
  XX(300, MULTIPLE_CHOICES,                Multiple Choices)                \
  XX(301, MOVED_PERMANENTLY,               Moved Permanently)               \
  XX(302, FOUND,                           Found)                           \
  XX(303, SEE_OTHER,                       See Other)                       \
  XX(304, NOT_MODIFIED,                    Not Modified)                    \
  XX(305, USE_PROXY,                       Use Proxy)                       \
  XX(307, TEMPORARY_REDIRECT,              Temporary Redirect)              \
  XX(308, PERMANENT_REDIRECT,              Permanent Redirect)              \
  XX(400, BAD_REQUEST,                     Bad Request)                     \
  XX(401, UNAUTHORIZED,                    Unauthorized)                    \
  XX(402, PAYMENT_REQUIRED,                Payment Required)                \
  XX(403, FORBIDDEN,                       Forbidden)                       \
  XX(404, NOT_FOUND,                       Not Found)                       \
  XX(405, METHOD_NOT_ALLOWED,              Method Not Allowed)              \
  XX(406, NOT_ACCEPTABLE,                  Not Acceptable)                  \
  XX(407, PROXY_AUTHENTICATION_REQUIRED,   Proxy Authentication Required)   \
  XX(408, REQUEST_TIMEOUT,                 Request Timeout)                 \
  XX(409, CONFLICT,                        Conflict)                        \
  XX(410, GONE,                            Gone)                            \
  XX(411, LENGTH_REQUIRED,                 Length Required)                 \
  XX(412, PRECONDITION_FAILED,             Precondition Failed)             \
  XX(413, PAYLOAD_TOO_LARGE,               Payload Too Large)               \
  XX(414, URI_TOO_LONG,                    URI Too Long)                    \
  XX(415, UNSUPPORTED_MEDIA_TYPE,          Unsupported Media Type)          \
  XX(416, RANGE_NOT_SATISFIABLE,           Range Not Satisfiable)           \
  XX(417, EXPECTATION_FAILED,              Expectation Failed)              \
  XX(421, MISDIRECTED_REQUEST,             Misdirected Request)             \
  XX(422, UNPROCESSABLE_ENTITY,            Unprocessable Entity)            \
  XX(423, LOCKED,                          Locked)                          \
  XX(424, FAILED_DEPENDENCY,               Failed Dependency)               \
  XX(426, UPGRADE_REQUIRED,                Upgrade Required)                \
  XX(428, PRECONDITION_REQUIRED,           Precondition Required)           \
  XX(429, TOO_MANY_REQUESTS,               Too Many Requests)               \
  XX(431, REQUEST_HEADER_FIELDS_TOO_LARGE, Request Header Fields Too Large) \
  XX(451, UNAVAILABLE_FOR_LEGAL_REASONS,   Unavailable For Legal Reasons)   \
  XX(500, INTERNAL_SERVER_ERROR,           Internal Server Error)           \
  XX(501, NOT_IMPLEMENTED,                 Not Implemented)                 \
  XX(502, BAD_GATEWAY,                     Bad Gateway)                     \
  XX(503, SERVICE_UNAVAILABLE,             Service Unavailable)             \
  XX(504, GATEWAY_TIMEOUT,                 Gateway Timeout)                 \
  XX(505, HTTP_VERSION_NOT_SUPPORTED,      HTTP Version Not Supported)      \
  XX(506, VARIANT_ALSO_NEGOTIATES,         Variant Also Negotiates)         \
  XX(507, INSUFFICIENT_STORAGE,            Insufficient Storage)            \
  XX(508, LOOP_DETECTED,                   Loop Detected)                   \
  XX(510, NOT_EXTENDED,                    Not Extended)                    \
  XX(511, NETWORK_AUTHENTICATION_REQUIRED, Network Authentication Required) \

// 枚举 HTTP 状态码，通过宏展开生成对应的枚举常量（如 HTTP_STATUS_OK = 200）
enum http_status
  {
#define XX(num, name, string) HTTP_STATUS_##name = num,
  HTTP_STATUS_MAP(XX)
#undef XX
  };


/*
 * HTTP 请求方法定义
 * 采用宏映射方式定义，覆盖标准 HTTP 方法和部分扩展方法（WebDAV、CalDAV 等）
 * 核心方法：GET、POST、PUT、DELETE（RESTful API 常用）
 * 其他方法：HEAD、OPTIONS、CONNECT 等（满足特殊场景需求）
 */
#define HTTP_METHOD_MAP(XX)         \
  XX(0,  DELETE,      DELETE)       \
  XX(1,  GET,         GET)          \
  XX(2,  HEAD,        HEAD)         \
  XX(3,  POST,        POST)         \
  XX(4,  PUT,         PUT)          \
  /* 特殊场景方法 */                \
  XX(5,  CONNECT,     CONNECT)      \
  XX(6,  OPTIONS,     OPTIONS)      \
  XX(7,  TRACE,       TRACE)        \
  /* WebDAV 相关方法 */            \
  XX(8,  COPY,        COPY)         \
  XX(9,  LOCK,        LOCK)         \
  XX(10, MKCOL,       MKCOL)        \
  XX(11, MOVE,        MOVE)         \
  XX(12, PROPFIND,    PROPFIND)     \
  XX(13, PROPPATCH,   PROPPATCH)    \
  XX(14, SEARCH,      SEARCH)       \
  XX(15, UNLOCK,      UNLOCK)       \
  XX(16, BIND,        BIND)         \
  XX(17, REBIND,      REBIND)       \
  XX(18, UNBIND,      UNBIND)       \
  XX(19, ACL,         ACL)          \
  /* SVN 相关方法 */               \
  XX(20, REPORT,      REPORT)       \
  XX(21, MKACTIVITY,  MKACTIVITY)   \
  XX(22, CHECKOUT,    CHECKOUT)     \
  XX(23, MERGE,       MERGE)        \
  /* UPnP 相关方法 */              \
  XX(24, MSEARCH,     M-SEARCH)     \
  XX(25, NOTIFY,      NOTIFY)       \
  XX(26, SUBSCRIBE,   SUBSCRIBE)    \
  XX(27, UNSUBSCRIBE, UNSUBSCRIBE)  \
  /* RFC-5789 规范方法 */          \
  XX(28, PATCH,       PATCH)        \
  XX(29, PURGE,       PURGE)        \
  /* CalDAV 相关方法 */            \
  XX(30, MKCALENDAR,  MKCALENDAR)   \
  /* RFC-2068 规范方法 */          \
  XX(31, LINK,        LINK)         \
  XX(32, UNLINK,      UNLINK)       \
  /* icecast 相关方法 */           \
  XX(33, SOURCE,      SOURCE)       \

// 枚举 HTTP 请求方法，通过宏展开生成对应的枚举常量（如 HTTP_GET = 1）
enum http_method
  {
#define XX(num, name, string) HTTP_##name = num,
  HTTP_METHOD_MAP(XX)
#undef XX
  };


/*
 * HTTP 解析器类型枚举
 * 用于指定解析器的工作模式，决定解析逻辑的侧重点
 */
enum http_parser_type {
  HTTP_REQUEST,  // 仅解析 HTTP 请求（服务器端场景）
  HTTP_RESPONSE, // 仅解析 HTTP 响应（客户端场景）
  HTTP_BOTH      // 支持同时解析 HTTP 请求和响应（通用场景，如代理服务器）
};


/*
 * http_parser 结构体中 flags 字段的标志位定义
 * 用于记录解析过程中的关键状态（连接类型、编码方式、是否升级等）
 * 采用位运算存储，节省内存空间，可通过 | 赋值、& 判断
 */
enum flags
  { F_CHUNKED               = 1 << 0  // 响应体采用分块编码传输
  , F_CONNECTION_KEEP_ALIVE = 1 << 1  // 连接采用长连接模式（Keep-Alive）
  , F_CONNECTION_CLOSE      = 1 << 2  // 连接采用短连接模式（Close），请求完成后关闭连接
  , F_CONNECTION_UPGRADE    = 1 << 3  // 连接需要升级（如 HTTP 升级为 WebSocket）
  , F_TRAILING              = 1 << 4  // 正在解析分块编码的尾部数据
  , F_UPGRADE               = 1 << 5  // 已检测到 Upgrade 头，连接需要升级
  , F_SKIPBODY              = 1 << 6  // 跳过响应体解析（如 HEAD 请求）
  , F_CONTENTLENGTH         = 1 << 7  // 已检测到 Content-Length 头，知晓响应体长度
  };


/*
 * 解析错误码映射表
 * 分为两类错误：
 * 1. 回调相关错误：回调函数返回非 0 导致的解析终止
 * 2. 解析相关错误：HTTP 数据不符合规范导致的解析失败
 * 每个错误码对应一个错误名称和描述信息
 */
#define HTTP_ERRNO_MAP(XX)                                           \
  /* 无错误 */                                                     \
  XX(OK, "success")                                                  \
                                                                     \
  /* 回调相关错误 */                                              \
  XX(CB_message_begin, "the on_message_begin callback failed")       \
  XX(CB_url, "the on_url callback failed")                           \
  XX(CB_header_field, "the on_header_field callback failed")         \
  XX(CB_header_value, "the on_header_value callback failed")         \
  XX(CB_headers_complete, "the on_headers_complete callback failed") \
  XX(CB_body, "the on_body callback failed")                         \
  XX(CB_message_complete, "the on_message_complete callback failed") \
  XX(CB_status, "the on_status callback failed")                     \
  XX(CB_chunk_header, "the on_chunk_header callback failed")         \
  XX(CB_chunk_complete, "the on_chunk_complete callback failed")     \
                                                                     \
  /* 解析相关错误 */                                              \
  XX(INVALID_EOF_STATE, "stream ended at an unexpected time")        \
  XX(HEADER_OVERFLOW,                                                \
     "too many header bytes seen; overflow detected")                \
  XX(CLOSED_CONNECTION,                                              \
     "data received after completed connection: close message")      \
  XX(INVALID_VERSION, "invalid HTTP version")                        \
  XX(INVALID_STATUS, "invalid HTTP status code")                     \
  XX(INVALID_METHOD, "invalid HTTP method")                          \
  XX(INVALID_URL, "invalid URL")                                     \
  XX(INVALID_HOST, "invalid host")                                   \
  XX(INVALID_PORT, "invalid port")                                   \
  XX(INVALID_PATH, "invalid path")                                   \
  XX(INVALID_QUERY_STRING, "invalid query string")                   \
  XX(INVALID_FRAGMENT, "invalid fragment")                           \
  XX(LF_EXPECTED, "LF character expected")                           \
  XX(INVALID_HEADER_TOKEN, "invalid character in header")            \
  XX(INVALID_CONTENT_LENGTH,                                         \
     "invalid character in content-length header")                   \
  XX(UNEXPECTED_CONTENT_LENGTH,                                      \
     "unexpected content-length header")                             \
  XX(INVALID_CHUNK_SIZE,                                             \
     "invalid character in chunk size header")                       \
  XX(INVALID_CONSTANT, "invalid constant string")                    \
  XX(INVALID_INTERNAL_STATE, "encountered unexpected internal state")\
  XX(STRICT, "strict mode assertion failed")                         \
  XX(PAUSED, "parser is paused")                                     \
  XX(UNKNOWN, "an unknown error occurred")

// 枚举 HTTP 解析错误码，通过宏展开生成对应的枚举常量（如 HPE_OK = 0）
#define HTTP_ERRNO_GEN(n, s) HPE_##n,
enum http_errno {
  HTTP_ERRNO_MAP(HTTP_ERRNO_GEN)
};
#undef HTTP_ERRNO_GEN

// 宏：从 http_parser 结构体中获取解析错误码（类型转换封装）
#define HTTP_PARSER_ERRNO(p)            ((enum http_errno) (p)->http_errno)

/*
 * HTTP 解析器核心结构体
 * 存储解析过程中的状态、配置和结果数据，分为三类字段：
 * 1. 私有字段（PRIVATE）：仅解析器内部使用，上层业务不应修改
 * 2. 只读字段（READ-ONLY）：解析过程中由解析器填充，上层业务可读取但不应修改
 * 3. 公有字段（PUBLIC）：上层业务可自由读写，用于传递自定义数据（如连接句柄、上下文信息）
 */
struct http_parser {
  /** 私有字段（仅解析器内部使用，禁止上层修改） **/
  unsigned int type : 2;         // 解析器类型（enum http_parser_type），位域存储（占用 2 位）
  unsigned int flags : 8;        // 解析状态标志位（enum flags），位域存储（占用 8 位），半公有（可读取判断）
  unsigned int state : 7;        // 解析器当前主状态（来自 http_parser.c 中的 enum state），位域存储（占用 7 位）
  unsigned int header_state : 7; // 解析器当前头字段状态（来自 http_parser.c 中的 enum header_state），位域存储（占用 7 位）
  unsigned int index : 7;        // 当前匹配器的索引（用于语法匹配），位域存储（占用 7 位）
  unsigned int lenient_http_headers : 1; // 是否宽松解析 HTTP 头（0：严格，1：宽松），位域存储（占用 1 位）

  uint32_t nread;          // 各种场景下已读取的字节数
  uint64_t content_length; // 响应体/请求体的字节长度（若未包含 Content-Length 头，则值为 0）

  /** 只读字段（解析过程中填充，上层可读取，禁止修改） **/
  unsigned short http_major; // HTTP 主版本号（如 HTTP/1.1 中的 1）
  unsigned short http_minor; // HTTP 次版本号（如 HTTP/1.1 中的 1）
  unsigned int status_code : 16; // HTTP 响应状态码（仅响应解析场景有效），位域存储（占用 16 位）
  unsigned int method : 8;       // HTTP 请求方法（仅请求解析场景有效，对应 enum http_method），位域存储（占用 8 位）
  unsigned int http_errno : 7;   // 解析错误码（对应 enum http_errno），位域存储（占用 7 位）

  /*
   * 升级标志位：
   * 1 = 检测到 Upgrade 头，解析器已因此退出（如 HTTP 升级为 WebSocket）
   * 0 = 未检测到 Upgrade 头
   * 注意：调用 http_parser_execute() 返回后，除了检查错误码，还应检查该标志位
   */
  unsigned int upgrade : 1;

  /** 公有字段（上层业务可自由使用） **/
  void *data; // 自定义数据指针，用于挂钩"连接"或"套接字"对象，传递上下文信息（如用户数据、连接句柄）
};

/*
 * HTTP 解析器回调配置结构体
 * 用于注册解析过程中的各类回调函数，上层业务通过填充该结构体，
 * 接收解析器的各类事件和数据，实现自定义的业务逻辑（如数据存储、请求路由）
 * 未使用的回调函数可设为 NULL，解析器会忽略该回调
 */
struct http_parser_settings {
  http_cb      on_message_begin;    // 消息开始回调（解析到 HTTP 消息起始位置时触发）
  http_data_cb on_url;              // URL 数据回调（仅请求解析场景，分段返回 URL 数据）
  http_data_cb on_status;           // 响应状态回调（仅响应解析场景，分段返回状态描述数据，如 "OK"）
  http_data_cb on_header_field;     // 头字段名回调（分段返回头字段名，如 "Content-Type"）
  http_data_cb on_header_value;     // 头字段值回调（分段返回头字段值，如 "application/json"）
  http_cb      on_headers_complete; // 头解析完成回调（所有头字段解析完毕时触发）
  http_data_cb on_body;             // 消息体回调（分段返回请求体/响应体数据）
  http_cb      on_message_complete; // 消息完成回调（整个 HTTP 消息解析完毕时触发）
  /*
   * 分块头部回调（仅分块编码场景有效）：
   * 当解析到分块头部时触发，当前分块的长度会存储在 parser->content_length 中
   */
  http_cb      on_chunk_header;
  http_cb      on_chunk_complete;   // 分块完成回调（仅分块编码场景有效，当前分块解析完毕时触发）
};
/*
 * URL 字段枚举（用于 http_parser_url 结构体，标识 URL 的各个组成部分）
 * 覆盖标准 URL 的所有核心字段，用于解析 URL 后快速提取对应部分
 */
enum http_parser_url_fields
  { UF_SCHEMA           = 0  // 协议方案（如 http、https）
  , UF_HOST             = 1  // 主机名（如 www.example.com）
  , UF_PORT             = 2  // 端口号（如 80、443）
  , UF_PATH             = 3  // 路径（如 /api/user）
  , UF_QUERY            = 4  // 查询字符串（如 ?id=1&name=test）
  , UF_FRAGMENT         = 5  // 片段标识符（如 #section1）
  , UF_USERINFO         = 6  // 用户信息（如 username:password）
  , UF_MAX              = 7  // URL 字段数量上限（用于数组边界判断）
  };

/*
 * URL 解析结果结构体（http_parser_parse_url() 的输出参数）
 * 存储 URL 各字段的解析结果，使用说明：
 * 1. 仅当 field_set 中对应的位被置 1 时，field_data 中对应的字段数据才有效
 * 2. port 字段已转换为 uint16_t 类型（无需手动转换字符串）
 * 3. field_data 中存储的是各字段在原始 URL 缓冲区中的偏移量和长度（而非完整字符串）
 */
struct http_parser_url {
  uint16_t field_set;           // 字段有效标志位（1 << UF_* 组合，标识哪些 URL 字段已成功解析）
  uint16_t port;                // 转换后的端口号（仅当 UF_PORT 有效时有效）

  struct {
    uint16_t off;               // 字段在原始 URL 缓冲区中的起始偏移量
    uint16_t len;               // 字段在原始 URL 缓冲区中的长度
  } field_data[UF_MAX];         // 各 URL 字段的位置信息数组（索引对应 enum http_parser_url_fields）
};

/*
 * 获取库版本号（返回值为 32 位无符号长整数）
 * 版本号格式：高 8 位=主版本，中 8 位=次版本，低 8 位=补丁版本
 * 使用示例：
 *   unsigned long version = http_parser_version();
 *   unsigned major = (version >> 16) & 255;
 *   unsigned minor = (version >> 8) & 255;
 *   unsigned patch = version & 255;
 *   printf("http_parser v%u.%u.%u\n", major, minor, patch);
 */
unsigned long http_parser_version(void);

/*
 * 初始化 HTTP 解析器
 * 参数：
 *   parser - 待初始化的 http_parser 结构体指针（非 NULL）
 *   type   - 解析器类型（HTTP_REQUEST/HTTP_RESPONSE/HTTP_BOTH）
 * 功能：将解析器结构体的所有字段重置为默认值，设置指定的工作模式
 */
void http_parser_init(http_parser *parser, enum http_parser_type type);

/*
 * 初始化 HTTP 解析器配置结构体
 * 参数：
 *   settings - 待初始化的 http_parser_settings 结构体指针（非 NULL）
 * 功能：将配置结构体的所有回调函数指针置为 NULL，避免野指针问题
 */
void http_parser_settings_init(http_parser_settings *settings);
/*
 * 执行 HTTP 解析（核心解析函数）
 * 参数：
 *   parser   - 已初始化的 http_parser 结构体指针（非 NULL）
 *   settings - 已配置的 http_parser_settings 结构体指针（非 NULL）
 *   data     - 待解析的 HTTP 数据缓冲区指针（非 NULL，UTF-8 编码）
 *   len      - 待解析的 HTTP 数据长度（字节数）
 * 返回值：
 *   成功：已解析的字节数（可能小于 len，剩余数据需后续再次调用解析）
 *   失败：0（同时设置 parser->http_errno 为具体错误码）
 * 功能：逐字节解析 HTTP 数据，触发对应的回调函数，记录解析状态和错误
 */
size_t http_parser_execute(http_parser *parser,
                           const http_parser_settings *settings,
                           const char *data,
                           size_t len);

/*
 * 判断是否应保持长连接
 * 参数：
 *   parser - 已完成部分/全部解析的 http_parser 结构体指针（非 NULL）
 * 返回值：
 *   1 - 应保持长连接（可继续在该连接上传输后续 HTTP 消息）
 *   0 - 应关闭连接（本次消息完成后断开连接）
 * 适用场景：在 on_headers_complete 或 on_message_complete 回调中调用，
 *  服务器端：返回 0 时应响应 "Connection: close" 头
 *  客户端：返回 0 时应主动关闭连接
 */
int http_should_keep_alive(const http_parser *parser);

/*
 * 将 HTTP 方法枚举值转换为字符串
 * 参数：
 *   m - HTTP 方法枚举值（enum http_method）
 * 返回值：
 *   非 NULL 字符串指针（如 HTTP_GET 对应 "GET"）
 * 功能：用于日志打印、数据格式化等场景，避免手动映射枚举值和字符串
 */
const char *http_method_str(enum http_method m);

/*
 * 将 HTTP 状态码枚举值转换为字符串
 * 参数：
 *   s - HTTP 状态码枚举值（enum http_status）
 * 返回值：
 *   非 NULL 字符串指针（如 HTTP_STATUS_OK 对应 "OK"）
 * 功能：用于日志打印、数据格式化等场景，避免手动映射状态码和字符串
 */
const char *http_status_str(enum http_status s);

/*
 * 获取解析错误码的名称（英文）
 * 参数：
 *   err - 解析错误码（enum http_errno）
 * 返回值：
 *   非 NULL 字符串指针（如 HPE_BAD_REQUEST 对应 "BAD_REQUEST"）
 * 功能：用于日志打印、错误排查，快速识别错误类型
 */
const char *http_errno_name(enum http_errno err);

/*
 * 获取解析错误码的描述信息（英文）
 * 参数：
 *   err - 解析错误码（enum http_errno）
 * 返回值：
 *   非 NULL 字符串指针（如 HPE_BAD_REQUEST 对应 "invalid HTTP request" 相关描述）
 * 功能：用于错误提示、日志详情，了解错误的具体原因
 */
const char *http_errno_description(enum http_errno err);

/*
 * 初始化 URL 解析结果结构体
 * 参数：
 *   u - 待初始化的 http_parser_url 结构体指针（非 NULL）
 * 功能：将结构体的所有字段重置为 0，为后续 URL 解析做准备
 */
void http_parser_url_init(struct http_parser_url *u);

/*
 * 解析 URL 字符串
 * 参数：
 *   buf        - 待解析的 URL 缓冲区指针（非 NULL）
 *   buflen     - URL 缓冲区的长度（字节数）
 *   is_connect - 是否为 CONNECT 请求的 URL（1：是，0：否，CONNECT 请求 URL 格式特殊）
 *   u          - 已初始化的 URL 解析结果结构体指针（非 NULL，用于存储解析结果）
 * 返回值：
 *   0 - 解析成功
 *   非 0 - 解析失败（具体错误可通过返回值判断，对应 HPE_* 错误码）
 * 功能：解析标准 URL 格式字符串，提取各字段的位置和数据
 */
int http_parser_parse_url(const char *buf, size_t buflen,
                          int is_connect,
                          struct http_parser_url *u);

/*
 * 暂停/恢复解析器
 * 参数：
 *   parser - 已初始化的 http_parser 结构体指针（非 NULL）
 *   paused - 暂停标志（非 0：暂停解析，0：恢复解析）
 * 功能：暂停解析后，再次调用 http_parser_execute() 会直接返回 0，且错误码为 HPE_PAUSED；
 *  恢复解析后，可继续正常解析后续数据，适用于需要异步处理数据的场景（如磁盘 IO 等待）
 */
void http_parser_pause(http_parser *parser, int paused);

/*
 * 判断当前是否为消息体的最后一个数据块
 * 参数：
 *   parser - 已完成部分/全部解析的 http_parser 结构体指针（非 NULL）
 * 返回值：
 *   1 - 是最后一个数据块（消息体已解析完毕）
 *   0 - 不是最后一个数据块（还有后续体数据需要解析）
 * 功能：适用于 on_body 回调中，判断是否已接收完整的消息体，方便后续数据拼接和处理
 */
int http_body_is_final(const http_parser *parser);

/*
 * 修改编译时指定的最大 HTTP 头大小限制
 * 参数：
 *   size - 新的最大头大小（字节数）
 * 功能：运行时动态调整最大头大小，覆盖编译时的 HTTP_MAX_HEADER_SIZE 定义，
 *  适用于需要灵活适配不同场景头大小需求的场景（如接收大体积自定义头）
 */
void http_parser_set_max_header_size(uint32_t size);

#ifdef __cplusplus
}
#endif
#endif