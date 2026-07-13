#include "../sylar/sylar.h"



sylar::Logger::ptr g_logger =SYLAR_LOG_NAME("root");


int main (int argc,char ** argv)
{

    sylar::Scheduler sc;
    sc.start();
    SYLAR_LOG_INFO(g_logger)<<"after start()    before stop()\n";
    sc.stop();
    SS()<<"all down";
    return 0;
}


