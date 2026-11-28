// The server's listeners on one Boost.Asio event loop: the original TCP port, a WebSocket port (ws:// or wss://),
// either or both (config/verity.ini [network], docs/server/CONFIG.md).
#pragma once

#include "net/ClientAddress.h"
#include "net/Connection.h"

#include <boost/asio/io_context.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace verity::net {

struct ListenSettings {
    bool tcpEnabled = true;
    std::string tcpBind = "0.0.0.0"; // the original listened on every interface
    std::optional<int> tcpPort;      // unset: the port the game sets (server.ini's, as in the original); 0: any
    bool wsEnabled = true;
    std::string wsBind = "0.0.0.0";
    int wsPort = 8079; // 0: any free port
    std::string wsPath = "/";
    bool wssEnabled = false; // TLS on the WebSocket listener (VERITY_WITH_TLS builds)
    std::string certFile;    // PEM certificate chain
    std::string keyFile;     // PEM private key
    std::set<int> forbiddenPorts;
    // Peers whose word on the client's address is taken (ClientAddress.h); empty: none, every peer is the client.
    TrustedProxies trustedProxies;
    // A PROXY protocol header expected from trusted peers before anything else, per listener.
    ProxyProtocol tcpProxyProtocol = ProxyProtocol::Off;
    ProxyProtocol wsProxyProtocol = ProxyProtocol::Off;
};

// True when this build can serve wss:// (VERITY_WITH_TLS).
bool TlsAvailable();

class Endpoint {
public:
    using AcceptHandler = std::function<void(std::shared_ptr<Connection>)>;

    Endpoint(boost::asio::io_context& io, ListenSettings settings);
    Endpoint(const Endpoint&) = delete;
    Endpoint& operator=(const Endpoint&) = delete;
    Endpoint(Endpoint&&) = delete;
    Endpoint& operator=(Endpoint&&) = delete;
    ~Endpoint();

    // Opens the enabled listeners and calls onAccept for each new connection: TCP at once, WebSocket after its
    // handshake. `gamePort` is the port TServerSocket was given (server.ini's); [network] tcp_port overrides it.
    // Throws std::system_error naming the listener when one cannot be opened; then none is open.
    void listen(int gamePort, AcceptHandler onAccept);
    // Closes the listeners: no new connection; a WebSocket handshake still under way is closed when it completes.
    void stop();
    bool listening() const;
    // The connections whose socket is still open (a WebSocket until its peer answers the close frame or the close
    // times out); a shutdown waits, up to 5 s, for it to reach 0.
    std::size_t openConnections() const;
    // The ports actually bound (0 when that listener is off or closed).
    int tcpPort() const;
    int wsPort() const;
    // What is listening, e.g. "tcp 0.0.0.0:8078, ws 0.0.0.0:8079/" (console status, start-up log).
    std::string describe() const;
    // Why the last listen() failed ("" when it did not).
    const std::string& lastError() const;

    const ListenSettings& settings() const;

    // Where the address a connection was given behind a trusted proxy is reported ([server] log_level = debug).
    void setDebugLog(std::function<void(const std::string&)> log);

    // The close code and reason every WebSocket close from now on carries (default 1000, ""); a planned restart
    // sends 4001 "restarting" (docs/server/PROTOCOL-EXT.md).
    void setCloseReason(int code, std::string reason);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace verity::net
