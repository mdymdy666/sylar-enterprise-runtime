#include "../sylar/tcp_server.h"
#include "../sylar/iomanager.h"
#include "../sylar/log.h"

sylar::Logger::ptr g_logger = SYLAR_LOG_ROOT();

void run()
{
    auto addr = sylar::Address::LookupAny("0.0.0.0:8033");
    // auto tmp_unix_addr= sylar::UnixAddress::ptr (new sylar::UnixAddress("/tmp/test_unix"));


    std::vector<sylar::Address::ptr> addrs;
    addrs.push_back(addr);
    //addrs.push_back(tmp_unix_addr);

    sylar::TcpServer::ptr tcp_server(new sylar::TcpServer);
    std::vector<sylar::Address::ptr> fails;

    while(!tcp_server->bind(addrs,fails))
    {
        sleep(2);
        SYLAR_LOG_ERROR(g_logger) << "fuck error" ;
    }
    tcp_server->start();


}
int main(int argc, char **argv)
{
    sylar::IOManager  iom(2);
    iom.schedule(run);

    return 0;
}