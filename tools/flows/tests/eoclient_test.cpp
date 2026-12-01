// The flows' 0.0.28 client against a stand-in server on 127.0.0.1 (a Listener on a port the system picks). The byte
// strings are the wire bytes of the same calls, worked out from the server's code paths (Packets.cpp).
#include "EoClient.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/EoPacket.h"

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <thread>

namespace {

using namespace verity::flows;
namespace tools = verity::tools;

std::string Hex(std::string_view hex)
{
    std::string out;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        out += static_cast<char>(std::stoi(std::string(hex.substr(i, 2)), nullptr, 16));
    }
    return out;
}

std::string ReadExact(Socket& socket, std::size_t n)
{
    std::string data;
    while (data.size() < n) {
        const std::string chunk = socket.Receive(n - data.size(), Seconds(10));
        if (chunk.empty()) {
            throw TimeoutError("the client sent too little");
        }
        data += chunk;
    }
    return data;
}

// One framed packet from the client, as it is on the wire.
std::string ReadPacket(Socket& socket)
{
    const std::string length = ReadExact(socket, 2);
    return length + ReadExact(socket, static_cast<std::size_t>(tools::DecodeEoNumber(length)));
}

// One packet from the client, read back as the server reads it: [action, family, sequence, data...].
std::string ReadPlain(Socket& socket, int clientMultiple)
{
    return tools::DeinterleaveEo(clientMultiple, tools::FlipEoBytes(ReadPacket(socket).substr(2)));
}

// A packet from the server, as the server writes it.
std::string ServerPacket(int multiple, int family, int action, std::string_view data)
{
    std::string plain;
    plain += static_cast<char>(action);
    plain += static_cast<char>(family);
    plain += data;
    const std::string payload = tools::FlipEoBytes(tools::InterleaveEo(multiple, plain));
    return tools::EncodeEoNumber(payload.size(), 2) + payload;
}

// The init reply the vectors use: accepted, seq 10 * 7 + 3, server multiple 7, client multiple 9, player 1234.
// The account family's answer to a request (Packets.cpp OP_ACCOUNT, AC_REPLY).
constexpr int kAccountReply = 4;

const std::string& InitReply()
{
    static const std::string reply = Hex("0101020a030709df0572657374");
    return reply;
}

std::string Framed(const std::string& raw)
{
    return tools::EncodeEoNumber(raw.size(), 2) + raw;
}

TEST(EoClient, TheInitPacketIsTheRecordedBytes)
{
    EXPECT_EQ(InitPacket(), Hex("15feffffca31fe01011d710b31323334353637383930"));
    EXPECT_EQ(InitPacket(7, "abc", {0, 3, 29}), Hex("0efeffff08fefe01041e7104616263"));
}

TEST(EoClient, FieldsAreBreakTerminated)
{
    EXPECT_EQ(Fields({"name", "", "pass"}), std::string("name\xFF\xFFpass\xFF"));
    EXPECT_EQ(Fields({}), "");
}

TEST(EoClient, ASessionOverTcpWritesTheRecordedBytes)
{
    Listener listener = Listener::Loopback();
    std::string init, accept, login, pong, eleven;
    std::thread server([&] {
        Socket peer = listener.Accept();
        init = ReadPacket(peer);
        peer.SendAll(Framed(InitReply()));
        accept = ReadPacket(peer);
        login = ReadPacket(peer);
        peer.SendAll(Hex("09fe83ef84ec83ece8e5") + Hex("06fe8895818278")); // a reply, then a ping
        pong = ReadPacket(peer);
        for (int i = 0; i < 11; ++i) {
            eleven += ReadPacket(peer);
        }
    });
    Session s = Session::Tcp("127.0.0.1", listener.port());
    EXPECT_EQ(s.Init(), InitReply());
    EXPECT_EQ(s.serverMultiple, 7);
    EXPECT_EQ(s.clientMultiple, 9);
    EXPECT_EQ(s.playerId, 1234);
    EXPECT_EQ(s.seqStart, 60);
    s.Send(OP_LOGIN, AC_REQUEST, Fields({"name", "pass"}));
    EXPECT_EQ(s.Recv(), (Packet{OP_LOGIN, 3, "\x03hello"}));
    s.answerPings = true;
    EXPECT_EQ(s.Recv(), (Packet{OP_SECURITY, AC_SET, Hex("f80215")}));
    EXPECT_EQ(s.seqStart, 480);
    for (int i = 0; i < 11; ++i) {
        s.Send(OP_ACCOUNT, AC_REQUEST, std::string(1, static_cast<char>(i)));
    }
    server.join();
    EXPECT_EQ(init, InitPacket());
    EXPECT_EQ(accept, Hex("0afe8285815fbe7e8a887e"));
    EXPECT_EQ(login, Hex("0efe817f84f3bff3eee1e1f0ed7fe5"));
    EXPECT_EQ(pong, Hex("05fe70eb8167"));
    EXPECT_EQ(eleven, Hex("05fe8180826805fe8181826905fe8182826a05fe8183826b05fe8184826c05fe8185826d05fe8186826405fe8187"
                          "826505fe8188826605fe8189826705fe818a8268"));
}

TEST(EoClient, ARefusedInitSaysItsCode)
{
    Listener listener = Listener::Loopback();
    std::thread server([&] {
        Socket peer = listener.Accept();
        (void)ReadPacket(peer);
        peer.SendAll(Framed(Hex("010103")));
    });
    Session s = Session::Tcp("127.0.0.1", listener.port());
    try {
        s.Init();
        ADD_FAILURE() << "no refusal";
    } catch (const ConnectionError& e) {
        EXPECT_STREQ(e.what(), "init refused: code 3");
    }
    server.join();
}

TEST(EoClient, NothingInTimeIsATimeoutAndAClosedServerIsAConnectionError)
{
    Listener listener = Listener::Loopback();
    Session s = Session::Tcp("127.0.0.1", listener.port());
    Socket peer = listener.Accept();
    peer.SendAll(Framed(InitReply()));
    s.Accept(s.Hello());
    EXPECT_THROW((void)s.Recv(Seconds(0.2)), TimeoutError);
    peer.Close();
    EXPECT_THROW((void)s.Recv(Seconds(5)), ConnectionError);
}

TEST(EoClient, ARequestWithNoReplyIsSentAgainAndTheLateCopyIsDropped)
{
    Listener listener = Listener::Loopback();
    int requests = 0;
    std::thread server([&] {
        Socket peer = listener.Accept();
        (void)ReadPacket(peer);
        peer.SendAll(Framed(InitReply()));
        (void)ReadPacket(peer); // the accept
        (void)ReadPlain(peer, 9);
        ++requests; // the first one is not answered
        (void)ReadPlain(peer, 9);
        ++requests;
        // Both copies answered, then the next packet of the same kind.
        peer.SendAll(ServerPacket(7, OP_LOGIN, AC_RESULT, "a") + ServerPacket(7, OP_LOGIN, AC_RESULT, "a") +
                     ServerPacket(7, OP_LOGIN, AC_RESULT, "next"));
    });
    Session s = Session::Tcp("127.0.0.1", listener.port());
    s.Init();
    RequestOptions options;
    options.silence = Seconds(0.3);
    EXPECT_EQ(s.Request(OP_LOGIN, AC_REQUEST, "x", options), "a");
    EXPECT_EQ(s.Expect(OP_LOGIN, AC_RESULT), "next");
    server.join();
    EXPECT_EQ(requests, 2);
}

TEST(EoClient, ANotYetReplyIsAskedAgain)
{
    Listener listener = Listener::Loopback();
    std::thread server([&] {
        Socket peer = listener.Accept();
        (void)ReadPacket(peer);
        peer.SendAll(Framed(InitReply()));
        (void)ReadPacket(peer);
        (void)ReadPlain(peer, 9);
        peer.SendAll(ServerPacket(7, OP_ACCOUNT, kAccountReply, "\x05wait"));
        (void)ReadPlain(peer, 9);
        peer.SendAll(ServerPacket(7, OP_ACCOUNT, kAccountReply, "\x03ok"));
    });
    Session s = Session::Tcp("127.0.0.1", listener.port());
    s.Init();
    RequestOptions options;
    options.reply = std::pair{OP_ACCOUNT, kAccountReply};
    options.againOn = {"\x05"};
    options.every = Seconds(0.1);
    EXPECT_EQ(s.Request(OP_ACCOUNT, AC_REQUEST, "y", options), "\x03ok");
    server.join();
}

TEST(EoClient, AWebSocketSessionFramesItsPacketsAndReadsTextAndTheClose)
{
    Listener listener = Listener::Loopback();
    std::string request, init, text;
    std::thread server([&] {
        Socket peer = listener.Accept();
        while (request.find("\r\n\r\n") == std::string::npos) {
            request += ReadExact(peer, 1);
        }
        peer.SendAll("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n\r\n");
        // The client's frames are masked: FIN + binary, the mask bit and the length, the mask, the bytes.
        const std::string head = ReadExact(peer, 2);
        const std::size_t n = static_cast<unsigned char>(head[1]) & 0x7FU;
        const std::string mask = ReadExact(peer, 4);
        const std::string masked = ReadExact(peer, n);
        for (std::size_t i = 0; i < n; ++i) {
            init += static_cast<char>(static_cast<unsigned char>(masked[i]) ^ static_cast<unsigned char>(mask[i % 4]));
        }
        const std::string reply = Framed(InitReply());
        peer.SendAll(std::string("\x82") + static_cast<char>(reply.size()) + reply);
        peer.SendAll(std::string("\x81\x05hello", 7));
        const std::string textHead = ReadExact(peer, 2); // the accept, then the text frame
        (void)ReadExact(peer, 4 + (static_cast<unsigned char>(textHead[1]) & 0x7FU));
        const std::string frame = ReadExact(peer, 2);
        const std::string textMask = ReadExact(peer, 4);
        const std::string body = ReadExact(peer, static_cast<unsigned char>(frame[1]) & 0x7FU);
        for (std::size_t i = 0; i < body.size(); ++i) {
            text +=
                static_cast<char>(static_cast<unsigned char>(body[i]) ^ static_cast<unsigned char>(textMask[i % 4]));
        }
        text = std::string(1, static_cast<char>(static_cast<unsigned char>(frame[0]) & 0x0FU)) + text;
        peer.SendAll(std::string("\x88\x05\x03\xF0"
                                 "bye",
                                 7));
    });
    Session s = Session::WebSocket("127.0.0.1", listener.port(), "/play", {{"X-Forwarded-For", "203.0.113.5"}});
    s.Init();
    EXPECT_EQ(s.RecvText(), "hello");
    s.SendText("PING 1");
    s.WaitClosed();
    server.join();
    EXPECT_EQ(request.rfind("GET /play HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(listener.port()) +
                                "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ",
                            0),
              0U)
        << request;
    EXPECT_NE(request.find("==\r\nSec-WebSocket-Version: 13\r\nX-Forwarded-For: 203.0.113.5\r\n\r\n"),
              std::string::npos)
        << request;
    EXPECT_EQ(init, InitPacket());
    EXPECT_EQ(text, "\x01PING 1");
    EXPECT_EQ(s.closeCode, 1008);
    EXPECT_EQ(s.closeReason, "bye");
}

TEST(EoClient, ARefusedHandshakeSaysItsStatusLine)
{
    Listener listener = Listener::Loopback();
    std::thread server([&] {
        Socket peer = listener.Accept();
        std::string request;
        while (request.find("\r\n\r\n") == std::string::npos) {
            request += ReadExact(peer, 1);
        }
        peer.SendAll("HTTP/1.1 403 Forbidden\r\n\r\n");
    });
    try {
        (void)Session::WebSocket("127.0.0.1", listener.port());
        ADD_FAILURE() << "no refusal";
    } catch (const ConnectionError& e) {
        EXPECT_STREQ(e.what(), "HTTP/1.1 403 Forbidden");
    }
    server.join();
}

TEST(EoClient, FreePortsAreUsableAndNew)
{
    std::set<int> taken;
    const int a = FreePort(taken);
    const int b = FreePort(taken);
    EXPECT_GE(a, 20000);
    EXPECT_TRUE(IsUsablePort(a));
    EXPECT_TRUE(IsUsablePort(b));
    EXPECT_NE(a, b);
    EXPECT_EQ(taken, (std::set<int>{a, b}));
}

TEST(EoClient, TheForbiddenPortAndThePlayServersPortsAreNeverHandedOut)
{
    for (const int port : {8078, 43401, 57385, 35552, 19999, 1024}) {
        EXPECT_FALSE(IsUsablePort(port)) << port;
    }
    EXPECT_TRUE(IsUsablePort(20000));
    EXPECT_TRUE(IsUsablePort(43402));
}

} // namespace
