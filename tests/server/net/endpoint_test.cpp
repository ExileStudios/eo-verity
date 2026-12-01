// docs/server/CONFIG.md [network]: each listener can be switched on or off, the WebSocket listener answers only on its
// path, and wss:// works with a certificate and key. Listeners bind 127.0.0.1 on ports the OS picks.
#include "net/Endpoint.h"

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core/buffers_to_string.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/http/read.hpp>
#include <boost/beast/http/string_body.hpp>
#include <boost/beast/http/write.hpp>
#include <boost/beast/websocket.hpp>

#if defined(VERITY_WITH_TLS)
#include <boost/asio/ssl/context.hpp>
#include <boost/beast/ssl/ssl_stream.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#endif

#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using boost::asio::ip::tcp;

namespace {

verity::net::ListenSettings local()
{
    verity::net::ListenSettings s;
    s.tcpBind = "127.0.0.1";
    s.wsBind = "127.0.0.1";
    s.tcpPort = 0;
    s.wsPort = 0;
    s.forbiddenPorts = {8078};
    return s;
}

// An echo server on an Endpoint: every connection sends back what it receives, prefixed with "tcp:" or "ws:"; "?"
// is answered with the connection's remote address instead.
class Echo {
public:
    explicit Echo(verity::net::ListenSettings settings) : endpoint_(io_, std::move(settings))
    {
        endpoint_.listen(0, [this](std::shared_ptr<verity::net::Connection> c) {
            auto* raw = c.get();
            verity::net::Connection::Handlers h;
            h.onData = [raw](const std::string& bytes) {
                raw->send((raw->isWebSocket() ? "ws:" : "tcp:") + (bytes == "?" ? raw->remoteAddress() : bytes));
            };
            c->start(std::move(h));
            connections_.push_back(std::move(c));
        });
        thread_ = std::thread([this] { io_.run_for(std::chrono::seconds(10)); });
    }
    Echo(const Echo&) = delete;
    Echo& operator=(const Echo&) = delete;
    Echo(Echo&&) = delete;
    Echo& operator=(Echo&&) = delete;
    // NOLINTNEXTLINE(bugprone-exception-escape): only a failed allocation or join throws; ~thread would terminate too
    ~Echo()
    {
        asio::post(io_, [this] {
            endpoint_.stop();
            connections_.clear();
            io_.stop();
        });
        thread_.join();
    }

    verity::net::Endpoint& endpoint() { return endpoint_; }

    // Runs `call` on the endpoint's loop thread and waits for it.
    template <class Call> auto onLoop(Call call)
    {
        std::packaged_task<decltype(call())()> task(std::move(call));
        auto result = task.get_future();
        asio::post(io_, [&task] { task(); });
        return result.get();
    }

private:
    asio::io_context io_;
    verity::net::Endpoint endpoint_;
    std::vector<std::shared_ptr<verity::net::Connection>> connections_;
    std::thread thread_;
};

std::string tcpRoundTrip(int port)
{
    asio::io_context io;
    tcp::socket s(io);
    s.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(port)});
    asio::write(s, asio::buffer(std::string("\x04\x01", 2)));
    std::string got(6, '\0');
    asio::read(s, asio::buffer(got));
    return got;
}

std::string wsRoundTrip(int port, const std::string& path)
{
    asio::io_context io;
    websocket::stream<tcp::socket> ws(io);
    ws.next_layer().connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(port)});
    ws.handshake("127.0.0.1", path);
    ws.binary(true);
    ws.write(asio::buffer(std::string("\x04\x01", 2)));
    beast::flat_buffer buffer;
    ws.read(buffer);
    return beast::buffers_to_string(buffer.data());
}

bool refused(int port)
{
    if (port == 0) {
        return true;
    }
    asio::io_context io;
    tcp::socket s(io);
    boost::system::error_code ec;
    return static_cast<bool>(s.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(port)}, ec));
}

} // namespace

TEST(Listeners, TcpAndWebSocketTogether)
{
    Echo echo(local());
    EXPECT_EQ(tcpRoundTrip(echo.endpoint().tcpPort()), std::string("tcp:\x04\x01", 6));
    EXPECT_EQ(wsRoundTrip(echo.endpoint().wsPort(), "/"), std::string("ws:\x04\x01", 5));
    EXPECT_NE(echo.endpoint().describe().find("tcp 127.0.0.1:"), std::string::npos);
    EXPECT_NE(echo.endpoint().describe().find(", ws 127.0.0.1:"), std::string::npos);
}

TEST(Listeners, TcpOnly)
{
    auto s = local();
    s.wsEnabled = false;
    Echo echo(s);
    EXPECT_EQ(tcpRoundTrip(echo.endpoint().tcpPort()), std::string("tcp:\x04\x01", 6));
    EXPECT_EQ(echo.endpoint().wsPort(), 0);
    EXPECT_EQ(echo.endpoint().describe().find("ws "), std::string::npos);
}

TEST(Listeners, WebSocketOnly)
{
    auto s = local();
    s.tcpEnabled = false;
    Echo echo(s);
    EXPECT_EQ(wsRoundTrip(echo.endpoint().wsPort(), "/"), std::string("ws:\x04\x01", 5));
    EXPECT_EQ(echo.endpoint().tcpPort(), 0);
    EXPECT_TRUE(refused(echo.endpoint().tcpPort()));
}

// A shutdown's first step (main.cpp): no connection is accepted any more; the open ones are counted until closed.
TEST(Listeners, StopRefusesNewConnectionsAndOpenOnesAreCounted)
{
    Echo echo(local());
    const int tcpPort = echo.endpoint().tcpPort();
    const int wsPort = echo.endpoint().wsPort();
    asio::io_context io;
    websocket::stream<tcp::socket> ws(io);
    ws.next_layer().connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(wsPort)});
    ws.handshake("127.0.0.1", "/");
    ws.binary(true);
    ws.write(asio::buffer(std::string("\x04\x01", 2)));
    beast::flat_buffer buffer;
    ws.read(buffer); // accepted and echoing
    EXPECT_EQ(echo.onLoop([&echo] { return echo.endpoint().openConnections(); }), 1U);

    echo.onLoop([&echo] {
        echo.endpoint().stop();
        return true;
    });
    EXPECT_TRUE(refused(tcpPort));
    EXPECT_TRUE(refused(wsPort));
    // The connection accepted before stop() is still served.
    ws.write(asio::buffer(std::string("\x04\x02", 2)));
    buffer.clear();
    ws.read(buffer);
    EXPECT_EQ(beast::buffers_to_string(buffer.data()), std::string("ws:\x04\x02", 5));
}

TEST(Listeners, WebSocketAnswersOnlyOnItsPath)
{
    auto s = local();
    s.wsPath = "/eo";
    Echo echo(s);
    EXPECT_EQ(wsRoundTrip(echo.endpoint().wsPort(), "/eo?x=1"), std::string("ws:\x04\x01", 5));
    EXPECT_THROW(wsRoundTrip(echo.endpoint().wsPort(), "/"), boost::system::system_error);

    // A plain GET of another path is told 404.
    asio::io_context io;
    tcp::socket socket(io);
    socket.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(echo.endpoint().wsPort())});
    http::request<http::string_body> req{http::verb::get, "/other", 11};
    req.set(http::field::host, "127.0.0.1");
    http::write(socket, req);
    beast::flat_buffer buffer;
    http::response<http::string_body> res;
    http::read(socket, buffer, res);
    EXPECT_EQ(res.result(), http::status::not_found);
}

TEST(Listeners, NoListenerOrAClashFailsLoudly)
{
    asio::io_context io;
    {
        auto s = local();
        s.tcpEnabled = false;
        s.wsEnabled = false;
        verity::net::Endpoint e(io, s);
        EXPECT_THROW(e.listen(0, {}), std::system_error);
        EXPECT_NE(e.lastError().find("nothing to listen on"), std::string::npos);
    }
    {
        auto s = local();
        s.tcpPort = 47999;
        s.wsPort = 47999;
        verity::net::Endpoint e(io, s);
        EXPECT_THROW(e.listen(0, {}), std::system_error);
        EXPECT_NE(e.lastError().find("both want port 47999"), std::string::npos);
        EXPECT_FALSE(e.listening());
    }
    {
        auto s = local();
        s.wsPort = 8078; // forbidden
        verity::net::Endpoint e(io, s);
        EXPECT_THROW(e.listen(0, {}), std::system_error);
        EXPECT_NE(e.lastError().find("ws 127.0.0.1:8078"), std::string::npos);
        EXPECT_EQ(e.tcpPort(), 0); // the tcp listener opened first is closed again
    }
}

TEST(Listeners, TheGamePortIsUsedUnlessTcpPortIsSet)
{
    asio::io_context io;
    // Find a free port, then ask for it as the game's (server.ini's) port.
    int free = 0;
    {
        tcp::acceptor probe(io, {asio::ip::make_address("127.0.0.1"), 0});
        free = probe.local_endpoint().port();
    }
    auto s = local();
    s.tcpPort.reset();
    s.wsEnabled = false;
    verity::net::Endpoint e(io, s);
    e.listen(free, {});
    EXPECT_EQ(e.tcpPort(), free);
}

#if defined(VERITY_WITH_TLS)
namespace {

// A throwaway self-signed certificate for 127.0.0.1, written next to the test's temp files.
struct TestCertificate {
    std::filesystem::path cert;
    std::filesystem::path key;

    TestCertificate()
    {
        const auto dir = std::filesystem::temp_directory_path();
        cert = dir / "verity_test_cert.pem";
        key = dir / "verity_test_key.pem";
        EVP_PKEY* pkey = EVP_EC_gen("P-256");
        X509* x = X509_new();
        X509_set_version(x, 2);
        ASN1_INTEGER_set(X509_get_serialNumber(x), 1);
        X509_gmtime_adj(X509_getm_notBefore(x), 0);
        X509_gmtime_adj(X509_getm_notAfter(x), 3600);
        X509_set_pubkey(x, pkey);
        X509_NAME* name = X509_get_subject_name(x);
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("127.0.0.1"), -1,
                                   -1, 0);
        X509_set_issuer_name(x, name);
        X509_sign(x, pkey, EVP_sha256());
        BIO* c = BIO_new_file(cert.string().c_str(), "w");
        PEM_write_bio_X509(c, x);
        BIO_free(c);
        BIO* k = BIO_new_file(key.string().c_str(), "w");
        PEM_write_bio_PrivateKey(k, pkey, nullptr, nullptr, 0, nullptr, nullptr);
        BIO_free(k);
        X509_free(x);
        EVP_PKEY_free(pkey);
    }
    TestCertificate(const TestCertificate&) = delete;
    TestCertificate& operator=(const TestCertificate&) = delete;
    TestCertificate(TestCertificate&&) = delete;
    TestCertificate& operator=(TestCertificate&&) = delete;
    ~TestCertificate()
    {
        std::error_code ec;
        std::filesystem::remove(cert, ec);
        std::filesystem::remove(key, ec);
    }
};

} // namespace

TEST(Listeners, SecureWebSocket)
{
    const TestCertificate certificate;
    auto s = local();
    s.tcpEnabled = false;
    s.wssEnabled = true;
    s.certFile = certificate.cert.string();
    s.keyFile = certificate.key.string();
    Echo echo(s);
    EXPECT_NE(echo.endpoint().describe().find("wss 127.0.0.1:"), std::string::npos);

    asio::io_context io;
    asio::ssl::context client(asio::ssl::context::tls_client);
    client.set_verify_mode(asio::ssl::verify_none); // the test's own self-signed certificate
    websocket::stream<beast::ssl_stream<tcp::socket>> ws(io, client);
    beast::get_lowest_layer(ws).connect(
        {asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(echo.endpoint().wsPort())});
    ws.next_layer().handshake(asio::ssl::stream_base::client);
    ws.handshake("127.0.0.1", "/");
    ws.binary(true);
    ws.write(asio::buffer(std::string("\x04\x01", 2)));
    beast::flat_buffer buffer;
    ws.read(buffer);
    EXPECT_EQ(beast::buffers_to_string(buffer.data()), std::string("ws:\x04\x01", 5));
}

TEST(Listeners, SecureWebSocketWithAMissingKeyFailsLoudly)
{
    asio::io_context io;
    auto s = local();
    s.wssEnabled = true;
    s.certFile = "no-such-cert.pem";
    s.keyFile = "no-such-key.pem";
    verity::net::Endpoint e(io, s);
    EXPECT_THROW(e.listen(0, {}), std::system_error);
    EXPECT_NE(e.lastError().find("cert_file 'no-such-cert.pem'"), std::string::npos);
}
#endif

// --- [network] trusted_proxies and the PROXY protocol (docs/server/CONFIG.md): the address the units see. ---

namespace {

// Sends `preface` raw, then "?" (TCP) and returns the answer; "" when the server closed the connection instead.
std::string tcpAddress(int port, const std::string& preface)
{
    asio::io_context io;
    tcp::socket s(io);
    s.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(port)});
    asio::write(s, asio::buffer(preface + "?"));
    std::string got(64, '\0');
    boost::system::error_code ec;
    const std::size_t n = s.read_some(asio::buffer(got), ec);
    return ec ? "" : got.substr(0, n);
}

// A WebSocket upgrade with extra request headers (after a raw preface), then "?"; "" when refused or closed.
std::string wsAddress(int port, const std::string& preface,
                      const std::vector<std::pair<std::string, std::string>>& headers)
{
    try {
        asio::io_context io;
        websocket::stream<tcp::socket> ws(io);
        ws.next_layer().connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(port)});
        if (!preface.empty()) {
            asio::write(ws.next_layer(), asio::buffer(preface));
        }
        ws.set_option(websocket::stream_base::decorator([&headers](websocket::request_type& req) {
            for (const auto& [name, value] : headers) {
                req.insert(name, value);
            }
        }));
        ws.handshake("127.0.0.1", "/");
        ws.binary(true);
        ws.write(asio::buffer(std::string("?")));
        beast::flat_buffer buffer;
        ws.read(buffer);
        return beast::buffers_to_string(buffer.data());
    } catch (const std::exception&) {
        return "";
    }
}

std::string proxyV2(const std::string& source4)
{
    std::string h("\r\n\r\n\0\r\nQUIT\n\x21\x11\x00\x0C", 16);
    return h + source4 + std::string("\x7F\x00\x00\x01\x13\x88\x1F\x8E", 8);
}

verity::net::ListenSettings behind(const char* trusted)
{
    auto s = local();
    s.trustedProxies = verity::net::TrustedProxies::Parse(trusted);
    return s;
}

} // namespace

TEST(Proxies, WithoutTrustedProxiesTheHeadersAreIgnored)
{
    Echo echo(local());
    EXPECT_EQ(wsAddress(echo.endpoint().wsPort(), "", {{"X-Forwarded-For", "203.0.113.5"}}), "ws:127.0.0.1");
    EXPECT_EQ(tcpAddress(echo.endpoint().tcpPort(), ""), "tcp:127.0.0.1");
}

TEST(Proxies, TrustedProxyHeaderIsHonoured)
{
    Echo echo(behind("127.0.0.1"));
    const int ws = echo.endpoint().wsPort();
    EXPECT_EQ(wsAddress(ws, "", {{"X-Forwarded-For", "203.0.113.5"}}), "ws:203.0.113.5");
    EXPECT_EQ(wsAddress(ws, "", {{"Forwarded", "for=\"[2001:db8::7]:4711\";proto=https"}}), "ws:2001:db8::7");
    // Two header lines are one list; a client's own claim on the left is skipped by the walk from the right.
    EXPECT_EQ(wsAddress(ws, "", {{"X-Forwarded-For", "1.2.3.4"}, {"X-Forwarded-For", "203.0.113.5"}}),
              "ws:203.0.113.5");
    EXPECT_EQ(wsAddress(ws, "", {}), "ws:127.0.0.1");
}

TEST(Proxies, UntrustedPeerHeaderIsIgnored)
{
    Echo echo(behind("10.0.0.0/8"));
    EXPECT_EQ(wsAddress(echo.endpoint().wsPort(), "", {{"X-Forwarded-For", "203.0.113.5"}}), "ws:127.0.0.1");
}

TEST(Proxies, ProxyProtocolOnTcp)
{
    auto s = behind("127.0.0.1");
    s.tcpProxyProtocol = verity::net::ProxyProtocol::V1;
    {
        Echo echo(s);
        const int port = echo.endpoint().tcpPort();
        EXPECT_EQ(tcpAddress(port, "PROXY TCP4 203.0.113.5 127.0.0.1 51234 8078\r\n"), "tcp:203.0.113.5");
        EXPECT_EQ(tcpAddress(port, "PROXY UNKNOWN\r\n"), "tcp:127.0.0.1");
        // A listed proxy without its header is refused: the stream would otherwise be misread.
        EXPECT_EQ(tcpAddress(port, ""), "");
        EXPECT_EQ(tcpAddress(port, "GET / HTTP/1.1\r\n\r\n"), "");
    }
    s.tcpProxyProtocol = verity::net::ProxyProtocol::V2;
    {
        Echo echo(s);
        EXPECT_EQ(tcpAddress(echo.endpoint().tcpPort(), proxyV2(std::string("\xCB\x00\x71\x05", 4))),
                  "tcp:203.0.113.5");
    }
}

TEST(Proxies, ProxyProtocolFromAnUntrustedPeerIsNotRead)
{
    auto s = behind("10.0.0.0/8");
    s.tcpProxyProtocol = verity::net::ProxyProtocol::V1;
    Echo echo(s);
    // Not a listed proxy: no header is expected, the bytes are the game's own (echoed back as they are).
    EXPECT_EQ(tcpAddress(echo.endpoint().tcpPort(), ""), "tcp:127.0.0.1");
}

TEST(Proxies, ProxyProtocolOnWebSocket)
{
    auto s = behind("127.0.0.1");
    s.wsProxyProtocol = verity::net::ProxyProtocol::V1;
    Echo echo(s);
    const int ws = echo.endpoint().wsPort();
    EXPECT_EQ(wsAddress(ws, "PROXY TCP4 198.51.100.9 127.0.0.1 51234 8079\r\n", {}), "ws:198.51.100.9");
    // A PROXY source that is itself a listed proxy (a chain) passes the word on to the HTTP headers.
    EXPECT_EQ(wsAddress(ws, "PROXY TCP4 127.0.0.1 127.0.0.1 51234 8079\r\n", {{"X-Forwarded-For", "203.0.113.5"}}),
              "ws:203.0.113.5");
    EXPECT_EQ(wsAddress(ws, "", {}), "");
}
