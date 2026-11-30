// The native transport: a non-blocking TCP socket, the connection the original's TClientSocket made. Winsock on
// Windows; BSD sockets elsewhere, with each errno reported as the Winsock error the original would have seen
// (docs/client/ADAPTATIONS.md, "Winsock on Linux").
#if !defined(__EMSCRIPTEN__)

#include <verity/net/ConnectionGuard.h>
#include <verity/net/Transport.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cstring>

namespace verity::net {

namespace {

#if defined(_WIN32)
using SocketHandle = SOCKET;
constexpr SocketHandle kNoSocket = INVALID_SOCKET;
constexpr int kWouldBlock = WSAEWOULDBLOCK;

class WinsockSession {
public:
    WinsockSession()
    {
        WSADATA data{};
        constexpr WORD kVersion = MAKEWORD(2, 2);
        ok_ = WSAStartup(kVersion, &data) == 0;
    }
    ~WinsockSession()
    {
        if (ok_)
            WSACleanup();
    }
    WinsockSession(const WinsockSession&) = delete;
    WinsockSession& operator=(const WinsockSession&) = delete;
    bool ok() const { return ok_; }

private:
    bool ok_ = false;
};

bool SessionOk()
{
    static WinsockSession session;
    return session.ok();
}

int LastError()
{
    return WSAGetLastError();
}

bool SetNonBlocking(SocketHandle socket)
{
    u_long non_blocking = 1;
    return ioctlsocket(socket, FIONBIO, &non_blocking) == 0;
}

void CloseSocket(SocketHandle socket)
{
    closesocket(socket);
}

int SelectWidth(SocketHandle)
{
    return 0; // Winsock ignores it
}

int SendBytes(SocketHandle socket, const char* bytes, int length)
{
    return ::send(socket, bytes, length, 0);
}
#else
using SocketHandle = int;
constexpr SocketHandle kNoSocket = -1;
constexpr int kWouldBlock = 10035; // WSAEWOULDBLOCK

bool SessionOk()
{
    return true; // BSD sockets need no start-up
}

// The Winsock number of an errno: the codes the game can be told about (its OnError handler and the
// "Windows socket error: (N)" text), by meaning. Winsock's numbers are 10000 plus 4.2BSD's errno, which Linux does not
// share, so each is named; anything else keeps that rule with the local errno.
int WinsockError(int error)
{
    switch (error) {
    case EWOULDBLOCK:
#if EAGAIN != EWOULDBLOCK
    case EAGAIN:
#endif
    case EINPROGRESS:
        return kWouldBlock;
    case EACCES:
        return kWsaAccessDenied;
    case EADDRNOTAVAIL:
        return 10049; // WSAEADDRNOTAVAIL
    case ENETDOWN:
        return 10050; // WSAENETDOWN
    case ENETUNREACH:
        return 10051; // WSAENETUNREACH
    case ECONNABORTED:
        return 10053; // WSAECONNABORTED
    case ECONNRESET:
    case EPIPE:
        return kWsaConnectionReset;
    case ENOTCONN:
        return 10057; // WSAENOTCONN
    case ETIMEDOUT:
        return 10060; // WSAETIMEDOUT
    case ECONNREFUSED:
        return kWsaConnectionRefused;
    case EHOSTUNREACH:
        return 10065; // WSAEHOSTUNREACH
    default:
        return 10000 + error;
    }
}

int LastError()
{
    return WinsockError(errno);
}

bool SetNonBlocking(SocketHandle socket)
{
    const int flags = fcntl(socket, F_GETFL, 0);
    if (flags < 0 || fcntl(socket, F_SETFL, flags | O_NONBLOCK) != 0)
        return false;
#if defined(SO_NOSIGPIPE)
    // macOS has no MSG_NOSIGNAL: the socket itself reports EPIPE instead of raising SIGPIPE.
    const int on = 1;
    setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
    return true;
}

void CloseSocket(SocketHandle socket)
{
    ::close(socket);
}

int SelectWidth(SocketHandle socket)
{
    return socket + 1;
}

int SendBytes(SocketHandle socket, const char* bytes, int length)
{
    // A send to a socket the server has closed reports EPIPE instead of raising SIGPIPE, as Winsock reports an error
    // (on macOS through SO_NOSIGPIPE, set in SetNonBlocking).
#if defined(MSG_NOSIGNAL)
    constexpr int kSendFlags = MSG_NOSIGNAL;
#else
    constexpr int kSendFlags = 0;
#endif
    return static_cast<int>(::send(socket, bytes, static_cast<std::size_t>(length), kSendFlags));
}
#endif

class TcpTransport final : public Transport {
public:
    ~TcpTransport() override { Close(); }

    bool Connect(const std::string& host, int port) override
    {
        Close();
        if (CheckEndpoint(host, port) != EndpointVerdict::Allowed || !SessionOk())
            return Fail(kWsaAccessDenied, true);
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* found = nullptr;
        const std::string service = std::to_string(port);
        if (getaddrinfo(host.c_str(), service.c_str(), &hints, &found) != 0 || !found)
            return Fail(kWsaHostNotFound, true);
        socket_ = ::socket(found->ai_family, found->ai_socktype, found->ai_protocol);
        bool started = socket_ != kNoSocket && SetNonBlocking(socket_);
        if (started) {
            const int result = ::connect(socket_, found->ai_addr, static_cast<int>(found->ai_addrlen));
            started = result == 0 || LastError() == kWouldBlock;
        }
        freeaddrinfo(found);
        if (!started) {
            const int error = LastError();
            Close();
            return Fail(error, true);
        }
        connecting_ = true;
        return true;
    }

    void Close() override
    {
        if (socket_ != kNoSocket)
            CloseSocket(socket_);
        socket_ = kNoSocket;
        connecting_ = false;
        connected_ = false;
        outgoing_.clear();
    }

    int Send(const std::string& bytes) override
    {
        if (!connected_)
            return 0;
        outgoing_ += bytes;
        Flush();
        return static_cast<int>(bytes.size());
    }

    std::vector<TransportEvent> Poll() override
    {
        std::vector<TransportEvent> events;
        events.swap(pending_);
        if (socket_ == kNoSocket)
            return events;
        if (connecting_) {
            fd_set write_set;
            fd_set error_set;
            FD_ZERO(&write_set);
            FD_ZERO(&error_set);
            FD_SET(socket_, &write_set);
            FD_SET(socket_, &error_set);
            timeval zero{};
            if (select(SelectWidth(socket_), nullptr, &write_set, &error_set, &zero) > 0) {
                // Winsock reports a failed connect in the error set; BSD sockets report it as writable with
                // SO_ERROR set.
                int error = 0;
                socklen_t length = sizeof(error);
                const bool failed =
                    FD_ISSET(socket_, &error_set) ||
                    (getsockopt(socket_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) == 0 &&
                     error != 0);
                if (failed) {
                    if (FD_ISSET(socket_, &error_set) && error == 0) {
                        length = sizeof(error);
                        getsockopt(socket_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length);
                    }
#if !defined(_WIN32)
                    error = error ? WinsockError(error) : 0;
#endif
                    Close();
                    events.push_back(Error(error ? error : kWsaConnectionRefused, true));
                    return events;
                }
                connecting_ = false;
                connected_ = true;
                events.push_back(TransportEvent{TransportEvent::Type::kConnected});
            }
            return events;
        }
        Flush();
        char buffer[4096];
        for (;;) {
            const int received = static_cast<int>(recv(socket_, buffer, sizeof(buffer), 0));
            if (received > 0) {
                TransportEvent data{TransportEvent::Type::kData};
                data.bytes.assign(buffer, static_cast<std::size_t>(received));
                events.push_back(std::move(data));
                continue;
            }
            if (received == 0) {
                Close();
                events.push_back(TransportEvent{TransportEvent::Type::kClosed});
            } else if (LastError() != kWouldBlock) {
                const int error = LastError();
                Close();
                events.push_back(Error(error, false));
            }
            break;
        }
        return events;
    }

    bool Connected() const override { return connected_; }

private:
    static TransportEvent Error(int code, bool during_connect)
    {
        TransportEvent event{TransportEvent::Type::kError};
        event.error_code = code;
        event.during_connect = during_connect;
        return event;
    }

    bool Fail(int code, bool during_connect)
    {
        pending_.push_back(Error(code, during_connect));
        return false;
    }

    void Flush()
    {
        while (!outgoing_.empty() && socket_ != kNoSocket) {
            const int sent = SendBytes(socket_, outgoing_.data(), static_cast<int>(outgoing_.size()));
            if (sent <= 0)
                break;
            outgoing_.erase(0, static_cast<std::size_t>(sent));
        }
    }

    SocketHandle socket_ = kNoSocket;
    bool connecting_ = false;
    bool connected_ = false;
    std::string outgoing_;
    std::vector<TransportEvent> pending_;
};

} // namespace

std::unique_ptr<Transport> Transport::Create()
{
    return std::make_unique<TcpTransport>();
}

} // namespace verity::net

#endif
