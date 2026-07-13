#ifndef SYLAR_HTTP_HTTP_SERVER_H
#define SYLAR_HTTP_HTTP_SERVER_H

#include "../tcp_server.h"
#include "http_session.h"
#include "servlet.h"

namespace sylar
{
    namespace http
    {

        class HttpServer : public TcpServer
        {
        public:
            typedef std::shared_ptr<HttpServer> ptr;

            HttpServer(bool keepalive = false, sylar::IOManager *worker = sylar::IOManager::GetThis(), sylar::IOManager *io_worker = sylar::IOManager::GetThis(), sylar::IOManager *accept_worker = sylar::IOManager::GetThis());

            ServletDispatch::ptr getServletDispatch() const { return m_dispatch; }

            void setServletDispatch(ServletDispatch::ptr v) { m_dispatch = v; }

            virtual void setName(const std::string &v) override;

        protected:
            virtual void handleClient(Socket::ptr client) override;

        private:
            /// 是否支持长连接
            bool m_isKeepalive;
            /// Servlet分发器
            ServletDispatch::ptr m_dispatch;
        };

    }
}

#endif
