#include "Net.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <mutex>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace verity::flows {

namespace {

#ifdef _WIN32
using Native = SOCKET;
const Native kInvalid = INVALID_SOCKET;

void StartSockets()
{
    static std::once_flag once;
    std::call_once(once, [] {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
            throw ConnectionError("Winsock did not start");
        }
    });
}

int LastError()
{
    return WSAGetLastError();
}

std::string ErrorText(int code)
{
    char* text = nullptr;
    FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   static_cast<DWORD>(code), 0, reinterpret_cast<char*>(&text), 0, nullptr);
    std::string message = text != nullptr ? text : "error " + std::to_string(code);
    LocalFree(text);
    while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == '.')) {
        message.pop_back();
    }
    return message;
}

void CloseNative(Native s)
{
    closesocket(s);
}

void SetBlocking(Native s, bool blocking)
{
    u_long nonBlocking = blocking ? 0 : 1;
    ioctlsocket(s, static_cast<long>(FIONBIO), &nonBlocking); // FIONBIO is an unsigned constant; the parameter is long
}

bool ConnectPending(int code)
{
    return code == WSAEWOULDBLOCK;
}

int PollOne(Native s, short events, int milliseconds)
{
    WSAPOLLFD entry{s, events, 0};
    return WSAPoll(&entry, 1, milliseconds);
}

long long SendSome(Native s, const char* data, std::size_t size)
{
    return ::send(s, data, static_cast<int>(size), 0);
}

long long ReceiveSome(Native s, char* data, std::size_t size)
{
    return ::recv(s, data, static_cast<int>(size), 0);
}

int ConnectTo(Native s, const addrinfo& address)
{
    return ::connect(s, address.ai_addr, static_cast<int>(address.ai_addrlen));
}
#else
using Native = int;
const Native kInvalid = -1;

void StartSockets() {}

int LastError()
{
    return errno;
}

std::string ErrorText(int code)
{
    return std::strerror(code);
}

void CloseNative(Native s)
{
    ::close(s);
}

void SetBlocking(Native s, bool blocking)
{
    const int flags = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK);
}

bool ConnectPending(int code)
{
    return code == EINPROGRESS;
}

int PollOne(Native s, short events, int milliseconds)
{
    pollfd entry{s, events, 0};
    return ::poll(&entry, 1, milliseconds);
}

long long SendSome(Native s, const char* data, std::size_t size)
{
#ifdef __linux__
    return ::send(s, data, size, MSG_NOSIGNAL);
#else
    return ::send(s, data, size, 0);
#endif
}

long long ReceiveSome(Native s, char* data, std::size_t size)
{
    return ::recv(s, data, size, 0);
}

int ConnectTo(Native s, const addrinfo& address)
{
    return ::connect(s, address.ai_addr, address.ai_addrlen);
}
#endif

Native ToNative(std::intptr_t handle)
{
    return static_cast<Native>(handle);
}

int Milliseconds(Seconds timeout)
{
    const double ms = std::ceil(std::max(0.0, timeout.count()) * 1000.0);
    return ms > 2.0e9 ? 2000000000 : static_cast<int>(ms);
}

// One connection attempt to `address` within `timeout`: the socket, or kInvalid with `error` set.
Native TryConnect(const addrinfo& address, Seconds timeout, const std::string& source, int& error)
{
    const Native s = ::socket(address.ai_family, address.ai_socktype, address.ai_protocol);
    if (s == kInvalid) {
        error = LastError();
        return kInvalid;
    }
    if (!source.empty()) {
        sockaddr_in local{};
        local.sin_family = AF_INET;
        if (address.ai_family != AF_INET || inet_pton(AF_INET, source.c_str(), &local.sin_addr) != 1 ||
            ::bind(s, reinterpret_cast<const sockaddr*>(&local), sizeof local) != 0) {
            error = address.ai_family != AF_INET ? EAFNOSUPPORT : LastError();
            CloseNative(s);
            return kInvalid;
        }
    }
#if defined(__APPLE__)
    const int one = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    SetBlocking(s, false);
    if (ConnectTo(s, address) != 0) {
        error = LastError();
        if (!ConnectPending(error)) {
            CloseNative(s);
            return kInvalid;
        }
        const int ready = PollOne(s, POLLOUT, Milliseconds(timeout));
        int failure = 0;
        socklen_t size = sizeof failure;
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&failure), &size);
        if (ready <= 0 || failure != 0) {
            error = ready <= 0 ? -1 : failure;
            CloseNative(s);
            return kInvalid;
        }
    }
    SetBlocking(s, true);
    return s;
}

} // namespace

Socket Socket::Connect(const std::string& host, int port, Seconds timeout, const std::string& source)
{
    StartSockets();
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    const std::string service = std::to_string(port);
    if (getaddrinfo(host.c_str(), service.c_str(), &hints, &found) != 0 || found == nullptr) {
        throw ConnectionError("cannot resolve " + host);
    }
    int error = 0;
    Native s = kInvalid;
    for (const addrinfo* a = found; a != nullptr && s == kInvalid; a = a->ai_next) {
        s = TryConnect(*a, timeout, source, error);
    }
    freeaddrinfo(found);
    if (s == kInvalid) {
        throw ConnectionError("cannot connect to " + host + ":" + service + ": " +
                              (error == -1 ? std::string("timed out") : ErrorText(error)));
    }
    return Socket(static_cast<std::intptr_t>(s));
}

Socket::Socket(Socket&& other) noexcept : handle_(other.handle_)
{
    other.handle_ = -1;
}

Socket& Socket::operator=(Socket&& other) noexcept
{
    if (this != &other) {
        Close();
        handle_ = other.handle_;
        other.handle_ = -1;
    }
    return *this;
}

Socket::~Socket()
{
    Close();
}

bool Socket::open() const
{
    return handle_ != -1;
}

void Socket::SendAll(std::string_view bytes)
{
    if (!open()) {
        throw ConnectionError("the connection is closed");
    }
    while (!bytes.empty()) {
        const std::string_view chunk = bytes.substr(0, std::min<std::size_t>(bytes.size(), std::size_t{1} << 20U));
        const long long sent = SendSome(ToNative(handle_), chunk.data(), chunk.size());
        if (sent <= 0) {
            throw ConnectionError("send failed: " + ErrorText(LastError()));
        }
        bytes.remove_prefix(static_cast<std::size_t>(sent));
    }
}

std::string Socket::Receive(std::size_t most, Seconds timeout)
{
    if (!open()) {
        throw ConnectionError("the connection is closed");
    }
    const int ready = PollOne(ToNative(handle_), POLLIN, Milliseconds(timeout));
    if (ready < 0) {
        throw ConnectionError("poll failed: " + ErrorText(LastError()));
    }
    if (ready == 0) {
        return {};
    }
    std::string buffer(std::clamp<std::size_t>(most, 1, std::size_t{1} << 16U), '\0');
    const long long got = ReceiveSome(ToNative(handle_), buffer.data(), buffer.size());
    if (got == 0) {
        throw ConnectionError("closed by the server");
    }
    if (got < 0) {
        throw ConnectionError("receive failed: " + ErrorText(LastError()));
    }
    buffer.resize(static_cast<std::size_t>(got));
    return buffer;
}

void Socket::Close()
{
    if (open()) {
        CloseNative(ToNative(handle_));
        handle_ = -1;
    }
}

Listener Listener::Loopback()
{
    StartSockets();
    const Native s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kInvalid) {
        throw ConnectionError("cannot make a socket: " + ErrorText(LastError()));
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof address;
    if (::bind(s, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 || ::listen(s, 4) != 0 ||
        getsockname(s, reinterpret_cast<sockaddr*>(&address), &size) != 0) {
        const int error = LastError();
        CloseNative(s);
        throw ConnectionError("cannot listen on 127.0.0.1: " + ErrorText(error));
    }
    return Listener(static_cast<std::intptr_t>(s), ntohs(address.sin_port));
}

Listener::Listener(Listener&& other) noexcept : handle_(other.handle_), port_(other.port_)
{
    other.handle_ = -1;
}

Listener::~Listener()
{
    if (handle_ != -1) {
        CloseNative(ToNative(handle_));
    }
}

Socket Listener::Accept(Seconds timeout)
{
    if (PollOne(ToNative(handle_), POLLIN, Milliseconds(timeout)) <= 0) {
        throw TimeoutError("no connection came");
    }
    const Native s = ::accept(ToNative(handle_), nullptr, nullptr);
    if (s == kInvalid) {
        throw ConnectionError("accept failed: " + ErrorText(LastError()));
    }
    return Socket(static_cast<std::intptr_t>(s));
}

bool IsUsablePort(int port)
{
    return port >= 20000 && std::find(kRefusedPorts.begin(), kRefusedPorts.end(), port) == kRefusedPorts.end();
}

int FreePort(std::set<int>& taken)
{
    StartSockets();
    for (;;) {
        const Native s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == kInvalid) {
            throw ConnectionError("cannot make a socket: " + ErrorText(LastError()));
        }
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        socklen_t size = sizeof address;
        const bool bound = ::bind(s, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0 &&
                           getsockname(s, reinterpret_cast<sockaddr*>(&address), &size) == 0;
        CloseNative(s);
        if (!bound) {
            throw ConnectionError("cannot bind 127.0.0.1: " + ErrorText(LastError()));
        }
        const int port = ntohs(address.sin_port);
        if (IsUsablePort(port) && taken.insert(port).second) {
            return port;
        }
    }
}

} // namespace verity::flows
