// ADAPTATIONS.md A-SOCK, A-WS; SEMANTICS.md S-SOCKID, S-SOCKFREE: TServerSocket over the real listeners keeps
// Delphi 5 ScktComp's event order, on TCP and on WebSocket alike. Listeners bind 127.0.0.1 on a port the OS picks.
#include "net/Endpoint.h"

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

#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace asio = boost::asio;
namespace websocket = boost::beast::websocket;
using tcp = asio::ip::tcp;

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

TEST(Endpoint, ForbiddenPortFailsLoudly)
{
    asio::io_context io;
    verity::net::ListenSettings listen;
    listen.tcpBind = "127.0.0.1";
    listen.wsEnabled = false;
    listen.forbiddenPorts = {8078};
    verity::net::Endpoint endpoint(io, listen);
    EXPECT_THROW(endpoint.listen(8078, [](std::shared_ptr<verity::net::Connection>) {}), std::system_error);
    EXPECT_NE(endpoint.lastError().find("8078"), std::string::npos);
}
