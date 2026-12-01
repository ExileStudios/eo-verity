// ADAPTATIONS.md A-SOCK, A-WS; SEMANTICS.md S-SOCKID, S-SOCKFREE: TServerSocket over the real listeners keeps
// Delphi 5 ScktComp's event order, on TCP and on WebSocket alike. Listeners bind 127.0.0.1 on a port the OS picks.
#include "net/Endpoint.h"
#include "verity_port.h"

#include <ScktComp.hpp>

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core/buffers_to_string.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/websocket.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace asio = boost::asio;
namespace websocket = boost::beast::websocket;
using boost::asio::ip::tcp;

namespace {

class SocketFixture : public ::testing::Test {
protected:
    void SetUp() override
    {
        verity::net::ListenSettings listen;
        listen.tcpBind = "127.0.0.1";
        listen.wsEnabled = false;
        listen.forbiddenPorts = {8078};
        endpoint_ = std::make_unique<verity::net::Endpoint>(io_, listen);
        server_.attach(endpoint_.get(), [this](std::function<void()> f) { asio::post(io_, std::move(f)); });
        server_.OnClientConnect = [this](TObject*, TCustomWinSocket* s) {
            events_.push_back("connect " + std::to_string(s->SocketHandle) + " active " +
                              std::to_string(server_.Socket->ActiveConnections));
            last_ = s;
        };
        server_.OnClientRead = [this](TObject*, TCustomWinSocket* s) {
            events_.push_back("read " + s->ReceiveText().str());
        };
        server_.OnClientDisconnect = [this](TObject*, TCustomWinSocket* s) {
            events_.push_back("disconnect " + std::to_string(s->SocketHandle));
        };
        server_.Port = 0;
        server_.Active = true;
    }

    // Runs the loop until `done` or a second has passed.
    void pump(const std::function<bool()>& done)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (!done() && std::chrono::steady_clock::now() < end) {
            io_.restart();
            io_.run_for(std::chrono::milliseconds(10));
        }
    }

    asio::io_context io_;
    std::unique_ptr<verity::net::Endpoint> endpoint_;
    TServerSocket server_;
    std::vector<std::string> events_;
    TCustomWinSocket* last_ = nullptr;
};

} // namespace

TEST_F(SocketFixture, TcpConnectReadSendAndServerCloseKeepScktCompOrder)
{
    asio::io_context clientIo;
    tcp::socket client(clientIo);
    client.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(endpoint_->tcpPort())});
    pump([&] { return last_ != nullptr; });
    ASSERT_EQ(events_.at(0), "connect 1 active 1");

    asio::write(client, asio::buffer(std::string("hi\0there", 8)));
    pump([&] { return events_.size() >= 2; });
    EXPECT_EQ(events_.at(1), std::string("read hi\0there", 13));

    EXPECT_EQ(last_->SendText(std::string("\xff\x01", 2).c_str() + AnsiString("x")), 3);
    pump([] { return false; });
    std::string got(3, '\0');
    asio::read(client, asio::buffer(got));
    EXPECT_EQ(got, std::string("\xff\x01x", 3));

    last_->Close();
    EXPECT_EQ(events_.at(2), "disconnect 1");        // fired while the handle was still valid
    EXPECT_EQ(last_->SocketHandle, -1);              // INVALID_SOCKET after
    EXPECT_EQ(server_.Socket->ActiveConnections, 1); // freed on a later turn (DeferFree)
    EXPECT_EQ(last_->SendText("ignored"), 0);
    pump([&] { return server_.Socket->ActiveConnections == 0; });
    EXPECT_EQ(server_.Socket->ActiveConnections, 0);
    char byte = 0;
    boost::system::error_code ec;
    client.read_some(asio::buffer(&byte, 1), ec);
    EXPECT_EQ(ec, asio::error::eof);
}

TEST_F(SocketFixture, PeerCloseFiresDisconnectAndIdsAreReusedLate)
{
    asio::io_context clientIo;
    {
        tcp::socket a(clientIo);
        a.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(endpoint_->tcpPort())});
        pump([&] { return events_.size() >= 1; });
        a.close();
        pump([&] { return events_.size() >= 2; });
    }
    ASSERT_EQ(events_.at(0), "connect 1 active 1");
    EXPECT_EQ(events_.at(1), "disconnect 1");
    tcp::socket b(clientIo);
    b.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(endpoint_->tcpPort())});
    pump([&] { return events_.size() >= 3; });
    EXPECT_EQ(events_.at(2).substr(0, 9), "connect 2"); // id 1 is free again, but not reused at once
}

TEST_F(SocketFixture, WebSocketCarriesTheSameBytesAsOneMessagePerSend)
{
    server_.Active = false; // before the endpoint it listens on goes away
    endpoint_.reset();
    verity::net::ListenSettings listen;
    listen.tcpBind = "127.0.0.1";
    listen.wsBind = "127.0.0.1";
    listen.wsPort = 0; // any free port
    listen.forbiddenPorts = {8078};
    endpoint_ = std::make_unique<verity::net::Endpoint>(io_, listen);
    server_.attach(endpoint_.get(), [this](std::function<void()> f) { asio::post(io_, std::move(f)); });
    server_.Active = true;
    const int wsPort = endpoint_->wsPort();
    events_.clear();
    last_ = nullptr;

    asio::io_context clientIo;
    websocket::stream<tcp::socket> ws(clientIo);
    std::thread client([&] {
        ws.next_layer().connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(wsPort)});
        ws.handshake("127.0.0.1", "/");
        ws.binary(true);
        ws.write(asio::buffer(std::string("\x05\xfe\x01", 3)));
    });
    pump([&] { return events_.size() >= 2; });
    client.join();
    ASSERT_GE(events_.size(), 2U);
    EXPECT_EQ(events_.at(0).substr(0, 8), "connect ");
    EXPECT_EQ(events_.at(1), std::string("read \x05\xfe\x01", 8));
    ASSERT_NE(last_, nullptr);
    last_->SendText(AnsiString("ab"));
    last_->SendText(AnsiString("cde"));
    pump([] { return false; });
    boost::beast::flat_buffer buffer;
    ws.read(buffer);
    EXPECT_TRUE(ws.got_binary());
    EXPECT_EQ(boost::beast::buffers_to_string(buffer.data()), "ab");
    buffer.consume(buffer.size());
    ws.read(buffer);
    EXPECT_EQ(boost::beast::buffers_to_string(buffer.data()), "cde");
}

TEST_F(SocketFixture, ActiveFalseClosesClientsWithoutEventsAndKeepsThemAllocated)
{
    asio::io_context clientIo;
    tcp::socket client(clientIo);
    client.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(endpoint_->tcpPort())});
    pump([&] { return last_ != nullptr; });
    ASSERT_NE(last_, nullptr);
    server_.Active = false;
    EXPECT_EQ(events_.size(), 1U); // no OnClientDisconnect
    EXPECT_EQ(server_.Socket->ActiveConnections, 0);
    EXPECT_EQ(last_->SocketHandle, -1); // the object is still there, closed
    EXPECT_EQ(last_->SendText("x"), 0);
}

// A-ACTIVITY over real sockets: how a connection ended, as a client really ends one. A close (end of stream, or a
// WebSocket close) and a reset (a client closing with bytes unread, or linger 0) are both the client's; the reset
// comes as a socket error, after which the original's error handler only marks the player for removal and the server
// closes the socket later (here: Close() after the error, as the removal does).
class ActivityFixture : public SocketFixture {
protected:
    void SetUp() override
    {
        SocketFixture::SetUp();
        verity::port::SetActivityLog([this](const std::string& line) { lines_.push_back(line); },
                                     [] {
                                         std::tm at{};
                                         at.tm_hour = 22;
                                         at.tm_min = 14;
                                         at.tm_sec = 3;
                                         return at;
                                     });
        server_.OnClientError = [this](TObject*, TCustomWinSocket* s, TErrorEvent, int& code) {
            code = 0; // as the original's handler: the player is marked for removal, the socket stays
            errored_ = s;
        };
    }
    void TearDown() override { verity::port::SetActivityLog({}); }

    // Restarts the endpoint with the WebSocket listener on; its port.
    int withWebSocket()
    {
        server_.Active = false;
        endpoint_.reset();
        verity::net::ListenSettings listen;
        listen.tcpBind = "127.0.0.1";
        listen.wsBind = "127.0.0.1";
        listen.wsPort = 0;
        listen.forbiddenPorts = {8078};
        endpoint_ = std::make_unique<verity::net::Endpoint>(io_, listen);
        server_.attach(endpoint_.get(), [this](std::function<void()> f) { asio::post(io_, std::move(f)); });
        server_.Active = true;
        events_.clear();
        lines_.clear();
        last_ = nullptr;
        return endpoint_->wsPort();
    }

    // The disconnect line, once one came (after Close() when the end came as an error).
    std::string disconnect()
    {
        pump([&] { return errored_ != nullptr || hasDisconnect(); });
        if (errored_ != nullptr && !hasDisconnect()) {
            errored_->Close();
        }
        for (const auto& line : lines_) {
            if (line.find(" disconnect #") != std::string::npos) {
                return line;
            }
        }
        return "(none)";
    }

    bool hasDisconnect() const
    {
        return std::any_of(lines_.begin(), lines_.end(),
                           [](const std::string& l) { return l.find(" disconnect #") != std::string::npos; });
    }

    std::vector<std::string> lines_;
    TCustomWinSocket* errored_ = nullptr;
};

TEST_F(ActivityFixture, ATcpClientsCloseAndResetAreTheClients)
{
    asio::io_context clientIo;
    {
        tcp::socket a(clientIo);
        a.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(endpoint_->tcpPort())});
        pump([&] { return last_ != nullptr; });
        a.close();
        EXPECT_EQ(disconnect(), "22:14:03 disconnect #1 tcp 127.0.0.1, closed by the client");
        EXPECT_EQ(lines_.at(0), "22:14:03 connect #1 tcp 127.0.0.1");
    }
    lines_.clear();
    tcp::socket b(clientIo);
    b.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(endpoint_->tcpPort())});
    pump([&] { return lines_.size() >= 1; });
    b.set_option(asio::socket_base::linger(true, 0));
    b.close(); // a reset, as a client closing with bytes unread sends
    EXPECT_EQ(disconnect(), "22:14:03 disconnect #2 tcp 127.0.0.1, closed by the client (connection reset)");
}

TEST_F(ActivityFixture, AWebSocketClientsCloseAndResetAreTheClients)
{
    const int wsPort = withWebSocket();
    asio::io_context clientIo;
    // The client's blocking calls on a thread of their own, while this thread runs the server's io_context: the
    // server's half of the handshake and of the close is work on that context, so the client's call ends only while it
    // is pumped. Pumping until the call has ended (and not only until the server's side shows the connection or its
    // end) keeps a busy machine from leaving the client waiting for a reply nobody runs. A call that has not ended
    // after 30 s is cut off by closing its socket, and the test fails instead of hanging.
    const auto pumpedWhile = [&](tcp::socket& socket, const std::function<void()>& call) {
        std::atomic<bool> done{false};
        std::thread caller([&] {
            call();
            done = true;
        });
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!done && std::chrono::steady_clock::now() < end) {
            pump([&] { return done.load(); });
        }
        const bool ended = done;
        if (!ended) {
            boost::system::error_code ignored;
            ignored = socket.close(ignored); // only unblocks the call: the test fails on `ended` either way
        }
        caller.join();
        return ended;
    };
    {
        websocket::stream<tcp::socket> ws(clientIo);
        ASSERT_TRUE(pumpedWhile(ws.next_layer(), [&] {
            ws.next_layer().connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(wsPort)});
            ws.handshake("127.0.0.1", "/");
        }));
        pump([&] { return last_ != nullptr; });
        ASSERT_TRUE(pumpedWhile(ws.next_layer(), [&] {
            boost::system::error_code ignored;
            ws.close(websocket::close_code::normal, ignored);
        }));
        const std::string line = disconnect();
        EXPECT_EQ(line.substr(line.find(" ws ")), " ws 127.0.0.1, closed by the client");
    }
    lines_.clear();
    last_ = nullptr;
    websocket::stream<tcp::socket> dropped(clientIo);
    ASSERT_TRUE(pumpedWhile(dropped.next_layer(), [&] {
        dropped.next_layer().connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(wsPort)});
        dropped.handshake("127.0.0.1", "/");
    }));
    pump([&] { return last_ != nullptr; });
    dropped.next_layer().set_option(asio::socket_base::linger(true, 0));
    dropped.next_layer().close(); // the page or the network went away: no close frame
    const std::string line = disconnect();
    EXPECT_EQ(line.substr(line.find(" ws ")), " ws 127.0.0.1, closed by the client (connection reset)");
}

TEST_F(ActivityFixture, AServerCloseIsTheServers)
{
    asio::io_context clientIo;
    tcp::socket client(clientIo);
    client.connect({asio::ip::make_address("127.0.0.1"), static_cast<unsigned short>(endpoint_->tcpPort())});
    pump([&] { return last_ != nullptr; });
    last_->Close();
    EXPECT_EQ(disconnect(), "22:14:03 disconnect #1 tcp 127.0.0.1, closed by the server");
}

TEST(Endpoint, ForbiddenPortFailsLoudly)
{
    asio::io_context io;
    verity::net::ListenSettings listen;
    listen.tcpBind = "127.0.0.1";
    listen.wsEnabled = false;
    listen.forbiddenPorts = {8078};
    verity::net::Endpoint endpoint(io, listen);
    EXPECT_THROW(endpoint.listen(8078, [](const std::shared_ptr<verity::net::Connection>&) {}), std::system_error);
    EXPECT_NE(endpoint.lastError().find("8078"), std::string::npos);
}
