#pragma once
//------------------------------------------------------------------------------
//  omnipvdsocketstream.h
//  Copy of client/OmniPvdSocketStream.h from opvd-viewer, keep the two in sync.
//
//  Game side of the opvd-viewer live transport: an OmniPvdWriteStream that
//  sends the OmniPVD byte stream over TCP instead of writing an .ovd file.
//  Header only, no dependencies besides the PhysX/pvdruntime headers and the
//  platform socket library (ws2_32 on Windows).
//
//  Usage, in place of the file stream:
//
//      OmniPvdSocketStream pvdStream("127.0.0.1");     // port 5426 by default
//      PxOmniPvd* omniPvd = PxCreateOmniPvd(*foundation);
//      omniPvd->getWriter()->setWriteStream(pvdStream);
//      PxPhysics* physics = PxCreatePhysics(PX_PHYSICS_VERSION, *foundation, scale, false, nullptr, omniPvd);
//      omniPvd->startSampling();
//      ...
//      // once per game frame, after fetchResults():
//      pvdStream.flush();
//
//  The connection is made when OmniPVD writes its first bytes. Start the
//  viewer first: OmniPVD has no late join, a stream joined midway cannot be
//  parsed. If the viewer is not reachable, or the connection drops, the data
//  is discarded and the game keeps running. Sending blocks when the viewer
//  falls behind, which slows the game down instead of losing data.
//------------------------------------------------------------------------------
#include "OmniPvdWriteStream.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32")
#else
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

class OmniPvdSocketStream : public OmniPvdWriteStream
{
public:
    static constexpr uint16_t defaultPort = 5426;

    explicit OmniPvdSocketStream(const char* host = "127.0.0.1", uint16_t port = defaultPort, size_t bufferSize = 256 * 1024)
        : host(host), port(port)
    {
        this->buffer.reserve(bufferSize);
    }
    ~OmniPvdSocketStream() override { this->closeStream(); }

    OmniPvdSocketStream(const OmniPvdSocketStream&) = delete;
    OmniPvdSocketStream& operator=(const OmniPvdSocketStream&) = delete;

    /// true while connected to the viewer
    bool isConnected() const { return this->sock != invalidSocket; }

    /// don't report a missing viewer, for games that always try to connect
    void setQuiet(bool enable) { this->quiet = enable; }

    bool OMNI_PVD_CALL openStream() override
    {
        if (this->sock != invalidSocket)
        {
            return true;
        }
        if (this->failed)
        {
            return false;
        }
#if defined(_WIN32)
        WSADATA data;
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
        {
            this->failed = true;
            return false;
        }
        this->wsaStarted = true;
#endif
        addrinfo hints = {};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        addrinfo* result = nullptr;
        const std::string service = std::to_string(this->port);
        if (getaddrinfo(this->host.c_str(), service.c_str(), &hints, &result) != 0)
        {
            fprintf(stderr, "OmniPvdSocketStream: cannot resolve %s\n", this->host.c_str());
            this->failed = true;
            return false;
        }
        for (addrinfo* ai = result; ai && this->sock == invalidSocket; ai = ai->ai_next)
        {
            Socket s = Socket(socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol));
            if (s == invalidSocket)
            {
                continue;
            }
            if (connect(s, ai->ai_addr, int(ai->ai_addrlen)) == 0)
            {
                int yes = 1;
                setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
                this->sock = s;
            }
            else
            {
                closeSocket(s);
            }
        }
        freeaddrinfo(result);
        if (this->sock == invalidSocket)
        {
            if (!this->quiet)
            {
                fprintf(stderr, "OmniPvdSocketStream: no viewer listening on %s:%u\n", this->host.c_str(), unsigned(this->port));
            }
            this->failed = true;
            return false;
        }
        return true;
    }

    uint64_t OMNI_PVD_CALL writeBytes(const uint8_t* bytes, uint64_t nbrBytes) override
    {
        if (this->sock == invalidSocket)
        {
            // not connected: report success so OmniPVD keeps going
            return nbrBytes;
        }
        if (this->buffer.size() + nbrBytes > this->buffer.capacity())
        {
            this->sendBuffer();
            if (nbrBytes > this->buffer.capacity())
            {
                this->sendAll(bytes, nbrBytes);
                return nbrBytes;
            }
        }
        this->buffer.insert(this->buffer.end(), bytes, bytes + nbrBytes);
        return nbrBytes;
    }

    /// sends everything written so far: call once per frame, OmniPVD never does
    bool OMNI_PVD_CALL flush() override
    {
        this->sendBuffer();
        return this->sock != invalidSocket;
    }

    bool OMNI_PVD_CALL closeStream() override
    {
        this->sendBuffer();
        closeSocket(this->sock);
        this->sock = invalidSocket;
#if defined(_WIN32)
        if (this->wsaStarted)
        {
            WSACleanup();
            this->wsaStarted = false;
        }
#endif
        return true;
    }

private:
#if defined(_WIN32)
    using Socket = SOCKET;
    static constexpr Socket invalidSocket = INVALID_SOCKET;
    static void closeSocket(Socket s)
    {
        if (s != invalidSocket)
        {
            closesocket(s);
        }
    }
#else
    using Socket = int;
    static constexpr Socket invalidSocket = -1;
    static void closeSocket(Socket s)
    {
        if (s != invalidSocket)
        {
            close(s);
        }
    }
#endif

    void sendBuffer()
    {
        if (!this->buffer.empty())
        {
            this->sendAll(this->buffer.data(), this->buffer.size());
            this->buffer.clear();
        }
    }

    void sendAll(const uint8_t* bytes, uint64_t size)
    {
        while (size > 0 && this->sock != invalidSocket)
        {
            const int chunk = int(size > (1u << 30) ? (1u << 30) : size);
#if defined(_WIN32)
            const int sent = send(this->sock, reinterpret_cast<const char*>(bytes), chunk, 0);
#elif defined(MSG_NOSIGNAL)
            const ssize_t sent = send(this->sock, bytes, size_t(chunk), MSG_NOSIGNAL);
#else
            const ssize_t sent = send(this->sock, bytes, size_t(chunk), 0);
#endif
            if (sent <= 0)
            {
#if !defined(_WIN32)
                if (sent < 0 && errno == EINTR)
                {
                    continue;
                }
#endif
                // the viewer went away: stop sending, keep the game running
                fprintf(stderr, "OmniPvdSocketStream: connection to the viewer lost\n");
                closeSocket(this->sock);
                this->sock = invalidSocket;
                this->failed = true;
                return;
            }
            bytes += sent;
            size -= uint64_t(sent);
        }
    }

    std::string host;
    uint16_t port;
    Socket sock = invalidSocket;
    bool failed = false;
    bool quiet = false;
#if defined(_WIN32)
    bool wsaStarted = false;
#endif
    std::vector<uint8_t> buffer;
};
