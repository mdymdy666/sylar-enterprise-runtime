#include "tcp_server.h"
#include "config.h"
#include "log.h"

namespace sylar
{
    static sylar::ConfigVar<uint64_t>::ptr g_tcp_server_read_timeout =
        sylar::Config::Lookup("tcp_server.read_timeout",
                              (uint64_t)(60 * 1000 * 2),
                              "tcp server read timeout");

                              static sylar::Logger::ptr g_logger= SYLAR_LOG_NAME("system"); 
    TcpServer::TcpServer(IOManager *worker,
                         IOManager *accept_worker) : m_worker(worker),

                                                     m_acceptWorker(accept_worker),
                                                     m_recvTimeout(g_tcp_server_read_timeout->getValue()),
                                                     m_name("sylar:/1.0.0"),
                                                     m_isStop(true)
    {
        m_type = "tcp";
    }
    TcpServer::~TcpServer()
    {
        for (auto i : m_socks)
        {
            i->close();
        }
        m_socks.clear();
    }
    bool TcpServer::bind(sylar::Address::ptr addr)
    {
        std::vector<Address::ptr> addrs;
        addrs.push_back(addr);
        std::vector<Address::ptr> fails;
        return bind(addrs, fails);
    }
    bool TcpServer::bind(const std::vector<Address::ptr> &addrs, std::vector<Address::ptr> &fails)
    {
        bool rt = true;
        for (auto i : addrs)
        {
            Socket::ptr sock = Socket::CreateTCP(i);
            if (!sock->bind(i))
            {
                SYLAR_LOG_ERROR(g_logger) << "bind fail errno ="
                                          << errno << " errstr " << strerror(errno)
                                          << " addr =[ " << i->toString()
                                          << "]";
                rt = false;
                fails.push_back(i);
                continue;
            }
            if (!sock->listen())
            {
                SYLAR_LOG_ERROR(g_logger) << "listen fail errno = "
                                          << errno << "errstr = " << strerror(errno)
                                          << "addr = [" << i->toString() << "]";
                rt = false;
                fails.push_back(i);
                continue;
            }
            m_socks.push_back(sock);
        }
        if (!fails.empty())
        {
            m_socks.clear();
            return rt;
        }
        for (auto &i : m_socks)
        {
            SYLAR_LOG_INFO(g_logger) << "server bind  success" << *i;
        }
        return rt;
    }
    void TcpServer::startAccept(Socket::ptr sock)
    {

        while (!m_isStop)
        {
            Socket::ptr client = sock->accept();
            if (client)
            {
                client->setRecvTimeout(m_recvTimeout);
                m_worker->schedule(std::bind(&TcpServer::handleClient, shared_from_this(), client));
            }
            else
            {
                SYLAR_LOG_ERROR(g_logger) << " accept errno = " << errno << "errstr = " << strerror(errno);
            }
        }
    }
    bool TcpServer::start()
    {
        if (!m_isStop)
        {
            return true;
        }
        m_isStop = false;
        for (auto &sock : m_socks)
        {
            m_acceptWorker->schedule(std::bind(&TcpServer::startAccept, shared_from_this(), sock));
        }

        return true;
    }
    bool TcpServer::stop()
    {
        if (m_isStop)
        {
            return true;
        }
        m_isStop = true;

        auto self = shared_from_this();
        if (!m_acceptWorker)
        {
            for(auto &sock:m_socks)
            {
                sock->cancelAll();
                sock->close();
            }
            m_socks.clear();
            return true;
        }
        m_acceptWorker->schedule([this, self]()
                                 {
            for(auto &sock:m_socks)
            {
                sock->cancelAll();
                sock->close();
            }
            m_socks.clear(); });

        return true;
    }

    void TcpServer::handleClient(Socket::ptr client)
    {
        SYLAR_LOG_INFO(g_logger) << "handle client " << *client;
    }

}
