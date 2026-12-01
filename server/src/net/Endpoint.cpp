#include "net/Endpoint.h"

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core/buffers_to_string.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/http/field.hpp>
#include <boost/beast/http/read.hpp>
#include <boost/beast/http/string_body.hpp>
#include <boost/beast/http/write.hpp>
#include <boost/beast/websocket.hpp>

#if defined(VERITY_WITH_TLS)
#include <boost/asio/ssl/context.hpp>
#include <boost/beast/ssl/ssl_stream.hpp>
#include <boost/beast/websocket/ssl.hpp>
#endif

#include <array>
#include <chrono>
#include <deque>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace verity::net {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using asio::ip::tcp;
using boost::system::error_code;

bool TlsAvailable()
{
#if defined(VERITY_WITH_TLS)
    return true;
#else
    return false;
#endif
}

namespace {

// How long a new WebSocket connection has for its TLS and HTTP upgrade handshake (and a connection from a proxy for
// its PROXY header).
constexpr auto kHandshakeTimeout = std::chrono::seconds(30);

using DebugLog = std::function<void(const std::string&)>;

// How the server closes its WebSockets (Endpoint::setCloseReason): 1000 by default.
struct CloseReason {
    websocket::close_code code = websocket::close_code::normal;
    std::string reason;
};

std::string addressOf(const tcp::socket& socket)
{
    error_code ec;
    const auto ep = socket.remote_endpoint(ec);
    if (ec) {
        return "";
    }
    auto address = ep.address();
    if (address.is_v6() && address.to_v6().is_v4_mapped()) {
        address = asio::ip::make_address_v4(asio::ip::v4_mapped, address.to_v6());
    }
    return address.to_string();
}

// The request target without its query string.
std::string pathOf(beast::string_view target)
{
    const std::string t(target);
    const std::size_t q = t.find('?');
    return q == std::string::npos ? t : t.substr(0, q);
}

class TcpConnection final : public Connection {
public:
    TcpConnection(tcp::socket socket, std::string address) : socket_(std::move(socket)), address_(std::move(address))
    {
        error_code ec;
        ec = socket_.set_option(tcp::no_delay(true), ec); // Winsock's default Nagle is irrelevant to correctness;
                                                          // packets are small and latency-bound
    }

    void start(Handlers handlers) override
    {
        handlers_ = std::move(handlers);
        read();
    }

    void send(std::string bytes) override
    {
        if (closing_ || failed_ || bytes.empty()) {
            return;
        }
        queue_.push_back(std::move(bytes));
        if (!writing_) {
            write();
        }
    }

    void close() override
    {
        if (closing_) {
            return;
        }
        closing_ = true;
        if (!writing_) {
            finish();
        }
    }

    bool socketClosed() const override { return !socket_.is_open(); }
    std::string remoteAddress() const override { return address_; }
    bool isWebSocket() const override { return false; }

private:
    void read()
    {
        socket_.async_read_some(asio::buffer(buffer_), [self = shared_from_this(), this](error_code ec, std::size_t n) {
            if (closing_) {
                return;
            }
            if (!ec) {
                if (handlers_.onData) {
                    handlers_.onData(std::string(buffer_.data(), n));
                }
                if (!closing_) {
                    read();
                }
                return;
            }
            if (ec == asio::error::eof) {
                if (handlers_.onPeerClosed) {
                    handlers_.onPeerClosed();
                }
                return;
            }
            failed_ = true;
            if (handlers_.onError) {
                handlers_.onError(ec.value());
            }
        });
    }

    void write()
    {
        writing_ = true;
        asio::async_write(socket_, asio::buffer(queue_.front()),
                          [self = shared_from_this(), this](error_code ec, std::size_t /*n*/) {
                              queue_.pop_front();
                              if (ec) {
                                  queue_.clear();
                                  writing_ = false;
                                  failed_ = true;
                                  if (closing_) {
                                      finish();
                                  } else if (handlers_.onError) {
                                      handlers_.onError(ec.value());
                                  }
                                  return;
                              }
                              if (!queue_.empty()) {
                                  write();
                                  return;
                              }
                              writing_ = false;
                              if (closing_) {
                                  finish();
                              }
                          });
    }

    void finish()
    {
        error_code ec;
        ec = socket_.shutdown(tcp::socket::shutdown_both, ec);
        ec = socket_.close(ec);
    }

    tcp::socket socket_;
    std::string address_;
    Handlers handlers_;
    std::array<char, 8192> buffer_{};
    std::deque<std::string> queue_;
    bool writing_ = false;
    bool closing_ = false;
    bool failed_ = false;
};

// Reads a PROXY protocol header from a trusted peer, exactly (no byte of the stream after it is consumed, so TLS and
// HTTP start clean), then hands the socket on with the client address. A header that is missing, malformed or late
// (kHandshakeTimeout) closes the connection: a trusted proxy configured for it always sends one.
class ProxyPreface : public std::enable_shared_from_this<ProxyPreface> {
public:
    using Done = std::function<void(tcp::socket, std::string address)>;

    ProxyPreface(tcp::socket socket, ProxyProtocol protocol, std::string peer, const char* listener,
                 const DebugLog& debug)
        : socket_(std::move(socket)), timer_(socket_.get_executor()), protocol_(protocol), peer_(std::move(peer)),
          listener_(listener), debug_(debug)
    {
    }

    void start(Done done)
    {
        done_ = std::move(done);
        timer_.expires_after(kHandshakeTimeout);
        timer_.async_wait([self = shared_from_this()](error_code ec) {
            if (!ec) {
                error_code ignored;
                ignored = self->socket_.close(ignored);
            }
        });
        // v1 ends at CRLF: read it a byte at a time. v2 says its length in the first 16 bytes.
        readUpTo(protocol_ == ProxyProtocol::V1 ? 1 : 16);
    }

private:
    void readUpTo(std::size_t total)
    {
        const std::size_t have = bytes_.size();
        bytes_.resize(total);
        asio::async_read(
            socket_, asio::buffer(bytes_.data() + have, total - have),
            [self = shared_from_this(), this](error_code ec, std::size_t) {
                if (ec) {
                    fail();
                    return;
                }
                const ProxyHeader h = protocol_ == ProxyProtocol::V1 ? ParseProxyV1(bytes_) : ParseProxyV2(bytes_);
                if (h.state == ProxyHeader::State::NeedMore) {
                    readUpTo(protocol_ == ProxyProtocol::V1 ? bytes_.size() + 1 : h.needed);
                    return;
                }
                if (h.state == ProxyHeader::State::Invalid) {
                    fail();
                    return;
                }
                timer_.cancel();
                const std::string address = h.source.value_or(peer_);
                if (debug_) {
                    debug_(std::string(listener_) + " client " + address + " (PROXY header from " + peer_ + ")");
                }
                done_(std::move(socket_), address);
            });
    }

    void fail()
    {
        timer_.cancel();
        if (debug_) {
            debug_(std::string(listener_) + " connection from proxy " + peer_ + " closed: no valid PROXY header");
        }
        error_code ignored;
        ignored = socket_.close(ignored);
    }

    tcp::socket socket_;
    asio::steady_timer timer_;
    ProxyProtocol protocol_;
    std::string peer_;
    const char* listener_;
    const DebugLog& debug_;
    std::string bytes_;
    Done done_;
};

// A WebSocket connection over `Next`: beast::tcp_stream (ws://) or beast::ssl_stream<beast::tcp_stream> (wss://).
template <class Next> class WsConnection final : public Connection {
public:
    using Ready = std::function<void(std::shared_ptr<Connection>)>;

    template <class... Args>
    WsConnection(tcp::socket socket, std::string address, const ListenSettings& settings, const DebugLog& debug,
                 std::shared_ptr<const CloseReason> closeReason, Args&&... next)
        : address_(std::move(address)), path_(settings.wsPath), trusted_(settings.trustedProxies), debug_(debug),
          closeReason_(std::move(closeReason)), ws_(std::move(socket), std::forward<Args>(next)...)
    {
    }

    // The TLS handshake (wss), the HTTP upgrade request on the configured path, the WebSocket handshake; onReady
    // runs once the connection is a WebSocket. A request for another path gets 404 and is closed.
    void handshake(Ready onReady)
    {
        beast::get_lowest_layer(ws_).expires_after(kHandshakeTimeout);
        if constexpr (std::is_same_v<Next, beast::tcp_stream>) {
            readRequest(std::move(onReady));
        } else {
#if defined(VERITY_WITH_TLS)
            ws_.next_layer().async_handshake(
                asio::ssl::stream_base::server,
                [self = shared_from_this(), this, ready = std::move(onReady)](error_code ec) mutable {
                    if (ec) {
                        drop();
                        return;
                    }
                    readRequest(std::move(ready));
                });
#endif
        }
    }

    void start(Handlers handlers) override
    {
        handlers_ = std::move(handlers);
        read();
    }

    void send(std::string bytes) override { queue(std::move(bytes), false); }

    void sendText(std::string text) override { queue(std::move(text), true); }

    void close() override
    {
        if (closing_) {
            return;
        }
        closing_ = true;
        if (!writing_) {
            finish();
        }
    }

    bool socketClosed() const override { return !beast::get_lowest_layer(ws_).socket().is_open(); }
    std::string remoteAddress() const override { return address_; }
    bool isWebSocket() const override { return true; }

private:
    void readRequest(Ready onReady)
    {
        http::async_read(
            ws_.next_layer(), buffer_, request_,
            [self = shared_from_this(), this, ready = std::move(onReady)](error_code ec, std::size_t) mutable {
                if (ec) {
                    drop();
                    return;
                }
                if (!websocket::is_upgrade(request_) || pathOf(request_.target()) != path_) {
                    reject();
                    return;
                }
                takeForwardedAddress();
                accept(std::move(ready));
            });
    }

    // Behind a trusted proxy: the client address from Forwarded / X-Forwarded-For (ClientAddress.h).
    void takeForwardedAddress()
    {
        if (trusted_.empty()) {
            return;
        }
        const auto joined = [this](http::field field) {
            std::string all;
            for (auto [it, end] = request_.equal_range(field); it != end; ++it) {
                all += (all.empty() ? "" : ",") + std::string(it->value());
            }
            return all;
        };
        const std::string peer = address_;
        address_ = ClientAddressFromHeaders(peer, joined(http::field::forwarded), joined(http::field::x_forwarded_for),
                                            trusted_);
        if (debug_ && address_ != peer) {
            debug_("ws client " + address_ + " (via proxy " + peer + ")");
        }
    }

    void accept(Ready onReady)
    {
        beast::get_lowest_layer(ws_).expires_never(); // the WebSocket stream keeps its own timeouts from here
        ws_.set_option(websocket::stream_base::timeout::suggested(beast::role_type::server));
        ws_.set_option(websocket::stream_base::decorator(
            [](websocket::response_type& res) { res.set(http::field::server, "verity-server"); }));
        ws_.binary(true);
        ws_.async_accept(request_, [self = shared_from_this(), this, ready = std::move(onReady)](error_code ec) {
            if (!ec) {
                ready(shared_from_this());
            } else {
                drop();
            }
        });
    }

    void reject()
    {
        response_.result(http::status::not_found);
        response_.version(request_.version());
        response_.set(http::field::server, "verity-server");
        response_.set(http::field::content_type, "text/plain");
        response_.body() = "not found\n";
        response_.keep_alive(false);
        response_.prepare_payload();
        http::async_write(ws_.next_layer(), response_,
                          [self = shared_from_this(), this](error_code, std::size_t) { drop(); });
    }

    void drop()
    {
        error_code ec;
        beast::get_lowest_layer(ws_).socket().close(ec);
    }

    void read()
    {
        ws_.async_read(buffer_, [self = shared_from_this(), this](error_code ec, std::size_t /*n*/) {
            if (closing_) {
                return;
            }
            if (!ec) {
                std::string bytes = beast::buffers_to_string(buffer_.data());
                buffer_.consume(buffer_.size());
                if (ws_.got_text()) {
                    if (handlers_.onText) {
                        handlers_.onText(std::move(bytes));
                    }
                } else if (handlers_.onData) {
                    handlers_.onData(std::move(bytes));
                }
                if (!closing_) {
                    read();
                }
                return;
            }
            if (ec == websocket::error::closed || ec == asio::error::eof) {
                if (handlers_.onPeerClosed) {
                    handlers_.onPeerClosed();
                }
                return;
            }
            failed_ = true;
            if (handlers_.onError) {
                handlers_.onError(ec.value());
            }
        });
    }

    void queue(std::string bytes, bool text)
    {
        if (closing_ || failed_ || bytes.empty()) {
            return;
        }
        queue_.push_back({std::move(bytes), text});
        if (!writing_) {
            write();
        }
    }

    void write()
    {
        writing_ = true;
        ws_.text(queue_.front().text);
        ws_.async_write(asio::buffer(queue_.front().bytes),
                        [self = shared_from_this(), this](error_code ec, std::size_t) {
                            queue_.pop_front();
                            if (ec) {
                                queue_.clear();
                                writing_ = false;
                                failed_ = true;
                                if (closing_) {
                                    finish();
                                } else if (handlers_.onError) {
                                    handlers_.onError(ec.value());
                                }
                                return;
                            }
                            if (!queue_.empty()) {
                                write();
                                return;
                            }
                            writing_ = false;
                            if (closing_) {
                                finish();
                            }
                        });
    }

    void finish()
    {
        if (failed_ || !ws_.is_open()) {
            drop();
            return;
        }
        ws_.async_close(websocket::close_reason(closeReason_->code, closeReason_->reason),
                        [self = shared_from_this(), this](error_code) { drop(); });
    }

    struct Frame {
        std::string bytes;
        bool text = false;
    };

    std::string address_;
    std::string path_;
    const TrustedProxies& trusted_;
    const DebugLog& debug_;
    std::shared_ptr<const CloseReason> closeReason_; // the endpoint's, shared: it may go first
    websocket::stream<Next> ws_;
    http::request<http::string_body> request_;
    http::response<http::string_body> response_;
    Handlers handlers_;
    beast::flat_buffer buffer_;
    std::deque<Frame> queue_;
    bool writing_ = false;
    bool closing_ = false;
    bool failed_ = false;
};

bool bindsOverlap(const std::string& a, const std::string& b)
{
    const auto any = [](const std::string& s) { return s == "0.0.0.0" || s == "::"; };
    return a == b || any(a) || any(b);
}

} // namespace

struct Endpoint::Impl {
    Impl(asio::io_context& context, ListenSettings s) : io(context), settings(std::move(s)) {}
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;
    // The acceptors' cancelled accepts still complete on the loop after this: their handlers check `alive`.
    ~Impl() { *alive = false; }

    void accept(tcp::acceptor& acceptor, bool webSocket)
    {
        acceptor.async_accept([this, guard = alive, &acceptor, webSocket](error_code ec, tcp::socket socket) {
            if (!*guard || !running) {
                return;
            }
            if (!ec) {
                std::string peer = addressOf(socket);
                const ProxyProtocol protocol = webSocket ? settings.wsProxyProtocol : settings.tcpProxyProtocol;
                if (protocol != ProxyProtocol::Off && settings.trustedProxies.contains(peer)) {
                    auto preface = std::make_shared<ProxyPreface>(std::move(socket), protocol, std::move(peer),
                                                                  webSocket ? "ws" : "tcp", debug);
                    preface->start([this, guard = alive, webSocket](tcp::socket s, std::string address) {
                        if (*guard && running) {
                            connected(std::move(s), std::move(address), webSocket);
                        }
                    });
                } else {
                    connected(std::move(socket), std::move(peer), webSocket);
                }
            }
            if (running) {
                accept(acceptor, webSocket);
            }
        });
    }

    void connected(tcp::socket socket, std::string address, bool webSocket)
    {
        if (webSocket) {
            startWebSocket(std::move(socket), std::move(address));
        } else if (onAccept) {
            auto connection = std::make_shared<TcpConnection>(std::move(socket), std::move(address));
            track(connection);
            onAccept(std::move(connection));
        }
    }

    // Every connection past its handshake, so that a shutdown can wait for their closes (Endpoint::openConnections()).
    void track(const std::shared_ptr<Connection>& connection)
    {
        std::erase_if(connections, [](const std::weak_ptr<Connection>& c) { return c.expired(); });
        connections.push_back(connection);
    }

    void startWebSocket(tcp::socket socket, std::string address)
    {
        // A handshake that completes after stop() (a shutdown began meanwhile) is closed with the endpoint's close
        // reason; the server never sees it.
        auto ready = [this, guard = alive](std::shared_ptr<Connection> connection) {
            if (*guard) {
                track(connection);
            }
            if (*guard && running && onAccept) {
                onAccept(std::move(connection));
            } else {
                connection->close();
            }
        };
#if defined(VERITY_WITH_TLS)
        if (tls) {
            auto c = std::make_shared<WsConnection<beast::ssl_stream<beast::tcp_stream>>>(
                std::move(socket), std::move(address), settings, debug, closeReason, *tls);
            c->handshake(std::move(ready));
            return;
        }
#endif
        auto c = std::make_shared<WsConnection<beast::tcp_stream>>(std::move(socket), std::move(address), settings,
                                                                   debug, closeReason);
        c->handshake(std::move(ready));
    }

    // Binds and listens; errors name the listener and the address.
    void open(tcp::acceptor& acceptor, const char* name, const std::string& bind, int port)
    {
        const std::string where = std::string(name) + " " + bind + ":" + std::to_string(port);
        if (settings.forbiddenPorts.count(port) != 0) {
            throw std::system_error(std::make_error_code(std::errc::permission_denied),
                                    where + ": port " + std::to_string(port) + " is in [network] forbid_ports");
        }
        error_code ec;
        const auto address = asio::ip::make_address(bind, ec);
        if (ec) {
            throw std::system_error(ec, where + ": not an IP address");
        }
        const tcp::endpoint endpoint(address, static_cast<unsigned short>(port));
        ec = acceptor.open(endpoint.protocol(), ec);
#if !defined(_WIN32)
        // POSIX: allows a restart while old connections are in TIME_WAIT (Winsock binds then anyway); a port another
        // process listens on still fails. On Windows SO_REUSEADDR would let a second server share the port, so not.
        if (!ec) {
            ec = acceptor.set_option(tcp::acceptor::reuse_address(true), ec);
        }
#endif
        if (!ec) {
            ec = acceptor.bind(endpoint, ec);
        }
        if (!ec) {
            ec = acceptor.listen(asio::socket_base::max_listen_connections, ec);
        }
        if (ec) {
            throw std::system_error(ec, where);
        }
    }

#if defined(VERITY_WITH_TLS)
    void loadTls()
    {
        auto context = std::make_unique<asio::ssl::context>(asio::ssl::context::tls_server);
        context->set_options(asio::ssl::context::default_workarounds | asio::ssl::context::no_sslv2 |
                             asio::ssl::context::no_sslv3 | asio::ssl::context::no_tlsv1 |
                             asio::ssl::context::no_tlsv1_1);
        error_code ec;
        ec = context->use_certificate_chain_file(settings.certFile, ec);
        if (ec) {
            throw std::system_error(ec, "[network] cert_file '" + settings.certFile + "'");
        }
        ec = context->use_private_key_file(settings.keyFile, asio::ssl::context::pem, ec);
        if (ec) {
            throw std::system_error(ec, "[network] key_file '" + settings.keyFile + "'");
        }
        tls = std::move(context);
    }
#endif

    asio::io_context& io;
    ListenSettings settings;
    tcp::acceptor tcpAcceptor{io};
    tcp::acceptor wsAcceptor{io};
#if defined(VERITY_WITH_TLS)
    std::unique_ptr<asio::ssl::context> tls;
#endif
    AcceptHandler onAccept;
    DebugLog debug;
    std::shared_ptr<CloseReason> closeReason = std::make_shared<CloseReason>();
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    std::vector<std::weak_ptr<Connection>> connections;
    bool running = false;
    std::string lastError;
};

Endpoint::Endpoint(asio::io_context& io, ListenSettings settings)
    : impl_(std::make_unique<Impl>(io, std::move(settings)))
{
}

Endpoint::~Endpoint()
{
    stop();
}

void Endpoint::listen(int gamePort, AcceptHandler onAccept)
{
    stop();
    impl_->onAccept = std::move(onAccept);
    impl_->lastError.clear();
    const ListenSettings& s = impl_->settings;
    const int tcpPort = s.tcpPort.value_or(gamePort);
    try {
        if (!s.tcpEnabled && !s.wsEnabled) {
            throw std::system_error(std::make_error_code(std::errc::invalid_argument),
                                    "[network] tcp_enabled and ws_enabled are both off: nothing to listen on");
        }
        if (s.tcpEnabled && s.wsEnabled && tcpPort != 0 && tcpPort == s.wsPort && bindsOverlap(s.tcpBind, s.wsBind)) {
            throw std::system_error(std::make_error_code(std::errc::address_in_use),
                                    "[network] the tcp and ws listeners both want port " + std::to_string(tcpPort));
        }
        if (s.wsEnabled && s.wssEnabled) {
#if defined(VERITY_WITH_TLS)
            impl_->loadTls();
#else
            throw std::system_error(std::make_error_code(std::errc::not_supported),
                                    "[network] wss_enabled = on, but this build has no TLS (VERITY_WITH_TLS)");
#endif
        }
        if (s.tcpEnabled) {
            impl_->open(impl_->tcpAcceptor, "tcp", s.tcpBind, tcpPort);
        }
        if (s.wsEnabled) {
            impl_->open(impl_->wsAcceptor, s.wssEnabled ? "wss" : "ws", s.wsBind, s.wsPort);
        }
    } catch (const std::exception& e) {
        impl_->lastError = e.what();
        error_code ec;
        ec = impl_->tcpAcceptor.close(ec);
        ec = impl_->wsAcceptor.close(ec);
        throw;
    }
    impl_->running = true;
    if (impl_->tcpAcceptor.is_open()) {
        impl_->accept(impl_->tcpAcceptor, false);
    }
    if (impl_->wsAcceptor.is_open()) {
        impl_->accept(impl_->wsAcceptor, true);
    }
}

void Endpoint::stop()
{
    impl_->running = false;
    error_code ec;
    ec = impl_->tcpAcceptor.close(ec);
    ec = impl_->wsAcceptor.close(ec);
}

std::size_t Endpoint::openConnections() const
{
    std::size_t open = 0;
    for (const auto& weak : impl_->connections) {
        if (const auto connection = weak.lock(); connection && !connection->socketClosed()) {
            ++open;
        }
    }
    return open;
}

bool Endpoint::listening() const
{
    return impl_->running;
}

int Endpoint::tcpPort() const
{
    error_code ec;
    const auto ep = impl_->tcpAcceptor.local_endpoint(ec);
    return ec ? 0 : ep.port();
}

int Endpoint::wsPort() const
{
    error_code ec;
    const auto ep = impl_->wsAcceptor.local_endpoint(ec);
    return ec ? 0 : ep.port();
}

std::string Endpoint::describe() const
{
    const ListenSettings& s = impl_->settings;
    std::string text;
    if (impl_->tcpAcceptor.is_open()) {
        text = "tcp " + s.tcpBind + ":" + std::to_string(tcpPort());
    }
    if (impl_->wsAcceptor.is_open()) {
        text += (text.empty() ? "" : ", ") + std::string(s.wssEnabled ? "wss " : "ws ") + s.wsBind + ":" +
                std::to_string(wsPort()) + s.wsPath;
    }
    return text.empty() ? "no listener" : text;
}

const std::string& Endpoint::lastError() const
{
    return impl_->lastError;
}

const ListenSettings& Endpoint::settings() const
{
    return impl_->settings;
}

void Endpoint::setDebugLog(std::function<void(const std::string&)> log)
{
    impl_->debug = std::move(log);
}

void Endpoint::setCloseReason(int code, std::string reason)
{
    impl_->closeReason->code = static_cast<websocket::close_code>(code);
    impl_->closeReason->reason = std::move(reason);
}

} // namespace verity::net
