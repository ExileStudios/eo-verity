// The flows' sockets: a TCP connection to the server under test (127.0.0.1 in every flow), with a deadline on each
// read, on Winsock or POSIX sockets.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace verity::flows {

// The connection closed, failed, or refused what was asked of it.
class ConnectionError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Nothing came before the deadline.
class TimeoutError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

using Clock = std::chrono::steady_clock;
using Seconds = std::chrono::duration<double>;

class Socket {
public:
    // Connects to host:port (a numeric address or a name), within `timeout`; throws ConnectionError. A `source` (a
    // numeric IPv4 address, such as another loopback address than 127.0.0.1) is the local end's address.
    static Socket Connect(const std::string& host, int port, Seconds timeout = Seconds(10),
                          const std::string& source = {});

    Socket() = default;
    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    ~Socket();

    bool open() const;
    // Sends every byte; throws ConnectionError.
    void SendAll(std::string_view bytes);
    // Up to `most` bytes, waiting at most `timeout`: empty when nothing came in time. Throws ConnectionError when the
    // peer closed or the connection failed.
    std::string Receive(std::size_t most, Seconds timeout);
    void Close();

private:
    friend class Listener;
    explicit Socket(std::intptr_t handle) : handle_(handle) {}
    std::intptr_t handle_ = -1;
};

// A listening socket on 127.0.0.1, on a port the system picks: a stand-in peer for the flows' own tests.
class Listener {
public:
    // Throws ConnectionError.
    static Listener Loopback();

    Listener(Listener&& other) noexcept;
    Listener& operator=(Listener&&) = delete;
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;
    ~Listener();

    int port() const { return port_; }
    // The next connection, within `timeout`; throws TimeoutError.
    Socket Accept(Seconds timeout = Seconds(10));

private:
    Listener(std::intptr_t handle, int port) : handle_(handle), port_(port) {}
    std::intptr_t handle_ = -1;
    int port_ = 0;
};

// The port no flow ever binds or connects to: the servers under test get it as --forbid-port.
inline constexpr int kForbiddenPort = 8078;

// The ports a flow never takes for a server under test: kForbiddenPort and the machine's live play servers' ports.
inline constexpr std::array<int, 4> kRefusedPorts = {kForbiddenPort, 43401, 57385, 35552};

// A port FreePort may hand out: 20000 or above and not one of kRefusedPorts.
bool IsUsablePort(int port);

// A TCP port free on 127.0.0.1 now (the system's pick for port 0, released): IsUsablePort, and not one of `taken`, to
// which it is added. The next server under test binds it.
int FreePort(std::set<int>& taken);

} // namespace verity::flows
