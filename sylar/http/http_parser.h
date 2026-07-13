
#ifndef SYLAR_HTTP_PARSER_H
#define SYLAR_HTTP_PARSER_H

#include "./http.h"




namespace sylar
{
    namespace http
    {

        class HttpRequestParser
        {
        public:
            typedef std::shared_ptr<HttpRequestParser> ptr;

            HttpRequestParser();

            size_t execute(char *data, size_t len);

            int isFinished() const { return m_finished; }

            void setFinished(bool v) { m_finished = v; }

            int hasError() const { return !!m_error; }

            void setError(int v) { m_error = v; }

            HttpRequest::ptr getData() const { return m_data; }

            const http_parser &getParser() const { return m_parser; }

            const std::string &getField() const { return m_field; }

            void setField(const std::string &v) { m_field = v; }

        public:
            static uint64_t GetHttpRequestBufferSize();

            static uint64_t GetHttpRequestMaxBodySize();

        private:
            /// http_parser
            http_parser m_parser;
            /// HttpRequest
            HttpRequest::ptr m_data;
            /// 错误码，参考http_errno
            int m_error;
            /// 是否解析结束
            bool m_finished;
            /// 当前的HTTP头部field，http-parser解析HTTP头部是field和value分两次返回
            std::string m_field;
        };

        /**
         * @brief Http响应解析结构体
         */
        class HttpResponseParser
        {
        public:
            /// 智能指针类型
            typedef std::shared_ptr<HttpResponseParser> ptr;

            HttpResponseParser();

            size_t execute(char *data, size_t len);

            int isFinished() const { return m_finished; }

            void setFinished(bool v) { m_finished = v; }

            int hasError() const { return !!m_error; }

            void setError(int v) { m_error = v; }

            HttpResponse::ptr getData() const { return m_data; }

            const http_parser &getParser() const { return m_parser; }

            const std::string &getField() const { return m_field; }

            void setField(const std::string &v) { m_field = v; }

        public:
            static uint64_t GetHttpResponseBufferSize();

            static uint64_t GetHttpResponseMaxBodySize();

        private:
            /// HTTP响应解析器
            http_parser m_parser;
            /// HTTP响应对象
            HttpResponse::ptr m_data;
            /// 错误码
            int m_error;
            /// 是否解析结束
            bool m_finished;
            /// 当前的HTTP头部field
            std::string m_field;
        };

    } // namespace http
} // namespace sylar

#endif