// The native transport: a non-blocking TCP socket, the connection the original's TClientSocket made. Winsock on
// Windows; BSD sockets elsewhere (macOS, Linux), reporting their errors as the Winsock codes the game was written
// to see (Transport.h).
#if !defined(__EMSCRIPTEN__)

#include <verity/net/ConnectionGuard.h>
#include <verity/net/Transport.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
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

using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;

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

bool SocketsReady()
{
    static WinsockSession session;
    return session.ok();
}

int LastError()
{
    return WSAGetLastError();
}

bool InProgress(int error)
{
    return error == WSAEWOULDBLOCK;
}

bool SetNonBlocking(Socket socket)
{
    u_long non_blocking = 1;
    return ioctlsocket(socket, FIONBIO, &non_blocking) == 0;
}

void CloseSocket(Socket socket)
{
    closesocket(socket);
}

int SendFlags()
{
    return 0;
}

#else

using Socket = int;
constexpr Socket kNoSocket = -1;

bool SocketsReady()
{
    return true;
}

// errno as the Winsock code of the same condition (WSAE* = 10000 + the BSD number of the error; the BSD numbers are
// macOS's, not Linux's, so each is named).
int WinsockCode(int error)
{
    switch (error) {
    case EWOULDBLOCK:
        return 10035;
    case EINPROGRESS:
        return 10036;
    case EALREADY:
        return 10037;
    case ENOTSOCK:
        return 10038;
    case EADDRINUSE:
        return 10048;
    case EADDRNOTAVAIL:
        return 10049;
    case ENETDOWN:
        return 10050;
    case ENETUNREACH:
        return 10051;
    case ENETRESET:
        return 10052;
    case ECONNABORTED:
        return 10053;
    case ECONNRESET:
        return kWsaConnectionReset;
    case ENOBUFS:
        return 10055;
    case ENOTCONN:
        return 10057;
    case ETIMEDOUT:
        return 10060;
    case ECONNREFUSED:
        return kWsaConnectionRefused;
    case EHOSTDOWN:
        return 10064;
    case EHOSTUNREACH:
        return 10065;
    case EACCES:
        return kWsaAccessDenied;
    case EPIPE:
        return kWsaConnectionReset;
    default:
        return kWsaConnectionReset;
    }
}

int LastError()
{
    return WinsockCode(errno);
}

bool InProgress(int error)
{
    return error == WinsockCode(EWOULDBLOCK) || error == WinsockCode(EINPROGRESS);
}

bool SetNonBlocking(Socket socket)
{
    const int flags = fcntl(socket, F_GETFL, 0);
    if (flags < 0 || fcntl(socket, F_SETFL, flags | O_NONBLOCK) != 0)
        return false;
#if defined(SO_NOSIGPIPE)
    // A send on a connection the server closed reports EPIPE instead of ending the process.
    const int on = 1;
    setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
    return true;
}

void CloseSocket(Socket socket)
{
    close(socket);
}

int SendFlags()
{
#if defined(MSG_NOSIGNAL)
    return MSG_NOSIGNAL;
#else
    return 0;
#endif
}

#endif

class TcpTransport final : public Transport {
public:
    ~TcpTransport() override { Close(); }

    bool Connect(const std::string& host, int port) override
    {
        Close();
        if (CheckEndpoint(host, port) != EndpointVerdict::Allowed || !SocketsReady())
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
            const int result = ::connect(socket_, found->ai_addr, static_cast<socklen_t>(found->ai_addrlen));
            started = result == 0 || InProgress(LastError());
        }
        const int error = started ? 0 : LastError();
        freeaddrinfo(found);
        if (!started) {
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
            if (select(static_cast<int>(socket_) + 1, nullptr, &write_set, &error_set, &zero) > 0) {
                int error = 0;
                socklen_t length = sizeof(error);
#if defined(_WIN32)
                // A failed connect is in the error set.
                const bool failed = FD_ISSET(socket_, &error_set);
                if (failed)
                    getsockopt(socket_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length);
#else
                // A failed connect is writable, with its error in SO_ERROR.
                getsockopt(socket_, SOL_SOCKET, SO_ERROR, &error, &length);
                const bool failed = FD_ISSET(socket_, &error_set) || error != 0;
                if (error != 0)
                    error = WinsockCode(error);
#endif
                if (failed) {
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
            const auto received = recv(socket_, buffer, static_cast<int>(sizeof(buffer)), 0);
            if (received > 0) {
                TransportEvent data{TransportEvent::Type::kData};
                data.bytes.assign(buffer, static_cast<std::size_t>(received));
                events.push_back(std::move(data));
                continue;
            }
            if (received == 0) {
                Close();
                events.push_back(TransportEvent{TransportEvent::Type::kClosed});
            } else if (const int error = LastError(); !InProgress(error)) {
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
            const auto sent = ::send(socket_, outgoing_.data(), static_cast<int>(outgoing_.size()), SendFlags());
            if (sent <= 0)
                break;
            outgoing_.erase(0, static_cast<std::size_t>(sent));
        }
    }

    Socket socket_ = kNoSocket;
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
