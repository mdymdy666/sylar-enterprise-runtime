#ifndef SYLAR_SOCKET_STREAM_H
#define SYLAR_SOCKET_STREAM_H
#include "stream.h"
#include "./socket.h"
namespace sylar
{
    class SocketStream : public Stream
    {
    public:
        SocketStream(Socket::ptr sock, bool owner = true);

        ~SocketStream();

        typedef std::shared_ptr<SocketStream> ptr;

        virtual int read(void *buffer, size_t length);

        virtual int read(ByteArray::ptr ba, size_t length);

        virtual int write(const void *buffer, size_t length);

        virtual int write(ByteArray::ptr ba, size_t length);

        virtual void close();


        bool isConnected()const;
        Socket::ptr getSocket()const {return m_socket;}
        
    protected:
        Socket::ptr m_socket;
        bool m_owner;
    };

}

#endif