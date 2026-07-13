#ifndef SYLAR_TCP_SERVER_H
#define SYLAR_TCP_SERVER_H
#include <functional>
#include <memory>
#include <vector>
#include <string>
#include "iomanager.h"
#include "socket.h"
#include "nocopyable.h"

namespace sylar
{

    class TcpServer:public std::enable_shared_from_this<TcpServer>,public Noncopyable
    {
        public:
        typedef std::shared_ptr<TcpServer> ptr;

           TcpServer(IOManager *worker = sylar::IOManager::GetThis(),
                         IOManager *acceptWorker = sylar::IOManager::GetThis()) ;

        virtual ~TcpServer();
        virtual bool bind(sylar::Address::ptr addr);
        virtual bool bind(const std::vector<Address::ptr> & addrs,std::vector<Address::ptr>& fails);
        virtual bool start();
        virtual bool stop();
        uint64_t getRecvTimeout()const {return m_recvTimeout;}
        std::string getName()const {return m_name;}
        void setRecvTimeout(uint64_t v) {m_recvTimeout=v;}
        virtual void setName(const std::string&v){m_name = v;}
        bool isStop()const {return m_isStop;}
         

        protected:
        virtual void handleClient(Socket::ptr client);
        virtual void startAccept(Socket::ptr sock);
        std::string m_type;


        private:
        std::vector<Socket::ptr>m_socks;
        IOManager* m_worker;
        IOManager* m_acceptWorker;
        uint64_t m_recvTimeout;
        std::string m_name;
        bool m_isStop;
    };
}

#endif
