// The native transport: a non-blocking Winsock TCP socket, the connection the original's TClientSocket made.
#if !defined(__EMSCRIPTEN__)

#include <verity/net/ConnectionGuard.h>
#include <verity/net/Transport.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

#include <cstring>

namespace verity::net {

namespace {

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

WinsockSession& Session()
{
    static WinsockSession session;
    return session;
}

class TcpTransport final : public Transport {
public:
    ~TcpTransport() override { Close(); }

    bool Connect(const std::string& host, int port) override
    {
        Close();
        if (CheckEndpoint(host, port) != EndpointVerdict::Allowed || !Session().ok())
            return Fail(kWsaAccessDenied, true);
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* found = nullptr;
        const std::string service = std::to_string(port);
        if (getaddrinfo(host.c_str(), service.c_str(), &hints, &found) != 0 || !found)
            return Fail(kWsaHostNotFound, true);
        socket_ = ::socket(found->ai_family, found->ai_socktype, found->ai_protocol);
        u_long non_blocking = 1;
        bool started = socket_ != INVALID_SOCKET && ioctlsocket(socket_, FIONBIO, &non_blocking) == 0;
        if (started) {
            const int result = ::connect(socket_, found->ai_addr, static_cast<int>(found->ai_addrlen));
            started = result == 0 || WSAGetLastError() == WSAEWOULDBLOCK;
        }
        freeaddrinfo(found);
        if (!started) {
            const int error = WSAGetLastError();
            Close();
            return Fail(error, true);
        }
        connecting_ = true;
        return true;
    }

    void Close() override
    {
        if (socket_ != INVALID_SOCKET)
            closesocket(socket_);
        socket_ = INVALID_SOCKET;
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
        if (socket_ == INVALID_SOCKET)
            return events;
        if (connecting_) {
            fd_set write_set;
            fd_set error_set;
            FD_ZERO(&write_set);
            FD_ZERO(&error_set);
            FD_SET(socket_, &write_set);
            FD_SET(socket_, &error_set);
            timeval zero{};
            if (select(0, nullptr, &write_set, &error_set, &zero) > 0) {
                if (FD_ISSET(socket_, &error_set)) {
                    int error = 0;
                    int length = sizeof(error);
                    getsockopt(socket_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length);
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
            const int received = recv(socket_, buffer, static_cast<int>(sizeof(buffer)), 0);
            if (received > 0) {
                TransportEvent data{TransportEvent::Type::kData};
                data.bytes.assign(buffer, static_cast<std::size_t>(received));
                events.push_back(std::move(data));
                continue;
            }
            if (received == 0) {
                Close();
                events.push_back(TransportEvent{TransportEvent::Type::kClosed});
            } else if (WSAGetLastError() != WSAEWOULDBLOCK) {
                const int error = WSAGetLastError();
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
        while (!outgoing_.empty() && socket_ != INVALID_SOCKET) {
            const int sent = ::send(socket_, outgoing_.data(), static_cast<int>(outgoing_.size()), 0);
            if (sent <= 0)
                break;
            outgoing_.erase(0, static_cast<std::size_t>(sent));
        }
    }

    SOCKET socket_ = INVALID_SOCKET;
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
