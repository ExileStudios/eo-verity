#include "EoClient.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/EoPacket.h"

#include <algorithm>
#include <random>
#include <stdexcept>
#include <thread>

namespace verity::flows {

namespace {

// EO_EncodeNumber as the client writes it: base 253, each digit + 1, the unused ones 254. A value too large for
// `width` keeps its low digits, as the client's arithmetic does.
std::string Number(long long value, int width)
{
    std::string out;
    for (int i = 0; i < width; ++i) {
        if (value > 0 || i == 0) {
            const long long digit = ((value % 253) + 253) % 253;
            out += static_cast<char>(digit + 1);
            value = (value - digit) / 253;
        } else {
            out += static_cast<char>(tools::kEoNumberEmpty);
        }
    }
    return out;
}

long long Decode(std::string_view bytes)
{
    return static_cast<long long>(tools::DecodeEoNumber(bytes.substr(0, 4)));
}

int Byte(const std::string& bytes, std::size_t at)
{
    return static_cast<unsigned char>(bytes[at]);
}

Seconds Left(Clock::time_point end)
{
    return std::chrono::duration_cast<Seconds>(end - Clock::now());
}

Seconds AtLeastATenth(Seconds s)
{
    return std::max(s, Seconds(0.1));
}

Clock::time_point After(Seconds s)
{
    return Clock::now() + std::chrono::duration_cast<Clock::duration>(s);
}

} // namespace

std::string RandomBytes(std::size_t n)
{
    static std::random_device device;
    std::uniform_int_distribution<int> pick(0, 255);
    std::string out(n, '\0');
    for (char& c : out) {
        c = static_cast<char>(pick(device));
    }
    return out;
}

std::string Base64(std::string_view bytes)
{
    constexpr std::string_view kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        unsigned group = static_cast<unsigned>(static_cast<unsigned char>(bytes[i])) << 16U;
        if (i + 1 < bytes.size()) {
            group |= static_cast<unsigned>(static_cast<unsigned char>(bytes[i + 1])) << 8U;
        }
        if (i + 2 < bytes.size()) {
            group |= static_cast<unsigned char>(bytes[i + 2]);
        }
        out += kAlphabet[(group >> 18U) & 63U];
        out += kAlphabet[(group >> 12U) & 63U];
        out += i + 1 < bytes.size() ? kAlphabet[(group >> 6U) & 63U] : '=';
        out += i + 2 < bytes.size() ? kAlphabet[group & 63U] : '=';
    }
    return out;
}

std::string InitPacket(int challenge, std::string_view hdid, Version version)
{
    std::string payload = "\xFF\xFF" + Number(challenge, 3);
    for (const int part : version) {
        payload += Number(part, 1);
    }
    payload += static_cast<char>(113);
    payload += static_cast<char>(hdid.size() + 1);
    payload += hdid;
    return Number(static_cast<long long>(payload.size()), 2) + payload;
}

std::string Fields(const std::vector<std::string_view>& values)
{
    std::string out;
    for (const std::string_view value : values) {
        out += value;
        out += static_cast<char>(kBreak);
    }
    return out;
}

Session Session::Tcp(const std::string& host, int port, std::string_view preface)
{
    Socket socket = Socket::Connect(host, port);
    if (!preface.empty()) {
        socket.SendAll(preface);
    }
    return Session(std::move(socket), false);
}

Session Session::WebSocket(const std::string& host, int port, const std::string& path,
                           const std::vector<std::pair<std::string, std::string>>& headers, std::string_view preface)
{
    Socket socket = Socket::Connect(host, port);
    if (!preface.empty()) {
        socket.SendAll(preface);
    }
    std::string request =
        "GET " + path + " HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) +
        "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + Base64(RandomBytes(16)) +
        "\r\nSec-WebSocket-Version: 13\r\n";
    for (const auto& [name, value] : headers) {
        request.append(name).append(": ").append(value).append("\r\n");
    }
    socket.SendAll(request + "\r\n");
    // Byte by byte, so nothing after the handshake is read here.
    std::string head;
    while (head.find("\r\n\r\n") == std::string::npos) {
        std::string byte;
        try {
            byte = socket.Receive(1, Seconds(10));
        } catch (const ConnectionError&) {
            throw ConnectionError("websocket handshake closed");
        }
        if (byte.empty()) {
            throw TimeoutError("websocket handshake timed out");
        }
        head += byte;
    }
    const std::string status = head.substr(0, head.find("\r\n"));
    if (status.find(" 101 ") == std::string::npos) {
        throw ConnectionError(status);
    }
    return Session(std::move(socket), true);
}

void Session::Write(std::string_view data, int opcode)
{
    if (!websocket_) {
        socket_.SendAll(data);
        return;
    }
    std::string frame(1, static_cast<char>(0x80U | static_cast<unsigned>(opcode)));
    const std::size_t n = data.size();
    if (n < 126) {
        frame += static_cast<char>(0x80U | n);
    } else if (n <= 0xFFFF) {
        frame += static_cast<char>(0x80U | 126U);
        frame += static_cast<char>(n >> 8U);
        frame += static_cast<char>(n & 0xFFU);
    } else {
        frame += static_cast<char>(0x80U | 127U);
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame += static_cast<char>((static_cast<unsigned long long>(n) >> static_cast<unsigned>(shift)) & 0xFFU);
        }
    }
    const std::string mask = RandomBytes(4);
    frame += mask;
    for (std::size_t i = 0; i < n; ++i) {
        frame += static_cast<char>(static_cast<unsigned char>(data[i]) ^ static_cast<unsigned char>(mask[i % 4]));
    }
    socket_.SendAll(frame);
}

std::string Session::Exact(std::size_t n, Seconds timeout)
{
    std::string data;
    while (data.size() < n) {
        const std::string chunk = socket_.Receive(n - data.size(), timeout);
        if (chunk.empty()) {
            throw TimeoutError("a WebSocket frame stopped partway");
        }
        data += chunk;
    }
    return data;
}

bool Session::Fill(Seconds timeout)
{
    if (!websocket_) {
        const std::string chunk = socket_.Receive(4096, timeout);
        buffer_ += chunk;
        return !chunk.empty();
    }
    std::string head = socket_.Receive(2, timeout);
    if (head.empty()) {
        return false;
    }
    head += Exact(2 - head.size(), timeout);
    std::size_t n = static_cast<unsigned char>(head[1]) & 0x7FU;
    if (n == 126 || n == 127) {
        const std::string length = Exact(n == 126 ? 2 : 8, timeout);
        n = 0;
        for (const char c : length) {
            n = (n << 8U) | static_cast<unsigned char>(c);
        }
    }
    const std::string payload = Exact(n, timeout);
    const unsigned opcode = static_cast<unsigned char>(head[0]) & 0x0FU;
    if (opcode == 0x8) {
        if (payload.size() >= 2) {
            closeCode = static_cast<int>(static_cast<unsigned>(Byte(payload, 0)) << 8U |
                                         static_cast<unsigned>(Byte(payload, 1)));
            closeReason = payload.substr(2);
        }
        throw ConnectionError("closed by the server");
    }
    if (opcode == 0x2) {
        buffer_ += payload;
    } else if (opcode == 0x1) {
        texts.push_back(payload);
    }
    return true;
}

std::string Session::NextPacket(Seconds timeout)
{
    const auto end = After(timeout);
    for (;;) {
        if (buffer_.size() >= 2) {
            const auto n = static_cast<std::size_t>(Decode(std::string_view(buffer_).substr(0, 2)));
            if (buffer_.size() >= 2 + n) {
                std::string packet = buffer_.substr(2, n);
                buffer_.erase(0, 2 + n);
                return packet;
            }
        }
        const Seconds left = Left(end);
        if (left <= Seconds(0) || !Fill(left)) {
            throw TimeoutError("no packet from the server");
        }
    }
}

void Session::SendText(std::string_view line)
{
    Write(line, 0x1);
}

std::string Session::RecvText(Seconds timeout)
{
    const auto end = After(timeout);
    while (texts.empty()) {
        const Seconds left = Left(end);
        if (left <= Seconds(0) || !Fill(left)) {
            throw TimeoutError("no text frame from the server");
        }
    }
    std::string text = std::move(texts.front());
    texts.pop_front();
    return text;
}

void Session::WaitClosed(Seconds timeout)
{
    const auto end = After(timeout);
    try {
        while (Clock::now() < end) {
            Fill(AtLeastATenth(Left(end)));
        }
    } catch (const ConnectionError&) {
        return;
    }
    throw TimeoutError("the server did not close");
}

std::string Session::Hello(std::string_view hdid, Version version)
{
    Write(InitPacket(12345, hdid, version));
    return NextPacket(Seconds(10));
}

std::string Session::Init(std::string_view hdid, Version version)
{
    return Accept(Hello(hdid, version));
}

std::string Session::Accept(const std::string& reply)
{
    if (reply.size() < 3) {
        throw ConnectionError("init reply of " + std::to_string(reply.size()) + " byte(s)");
    }
    if (Byte(reply, 2) != 2) {
        throw ConnectionError("init refused: code " + std::to_string(Byte(reply, 2)));
    }
    if (reply.size() < 9) {
        throw ConnectionError("init reply of " + std::to_string(reply.size()) + " byte(s)");
    }
    seqStart = Byte(reply, 3) * 7LL + Byte(reply, 4) - 13;
    serverMultiple = Byte(reply, 5);
    clientMultiple = Byte(reply, 6);
    playerId = static_cast<int>(Decode(std::string_view(reply).substr(7, 2)));
    // The accept: both multiples and the player id back (Packets.cpp, OP_SECURITY / AC_CONFIRM).
    Send(OP_SECURITY, AC_CONFIRM, Number(clientMultiple, 2) + Number(serverMultiple, 2) + Number(playerId, 2));
    return reply;
}

void Session::Send(int family, int action, std::string_view data)
{
    if (clientMultiple <= 0) {
        throw std::logic_error("a packet sent before the init reply gave the client multiple");
    }
    count_ = (count_ + 1) % 10;
    std::string plain;
    plain += static_cast<char>(action);
    plain += static_cast<char>(family);
    plain += Number(seqStart + count_, 1);
    plain += data;
    const std::string payload = tools::FlipEoBytes(tools::InterleaveEo(clientMultiple, plain));
    Write(Number(static_cast<long long>(payload.size()), 2) + payload);
}

Packet Session::Recv(Seconds timeout)
{
    if (serverMultiple <= 0) {
        throw std::logic_error("a packet read before the init reply gave the server multiple");
    }
    const std::string plain = tools::DeinterleaveEo(serverMultiple, tools::FlipEoBytes(NextPacket(timeout)));
    if (plain.size() < 2) {
        throw ConnectionError("a packet of " + std::to_string(plain.size()) + " byte(s) from the server");
    }
    Packet packet{Byte(plain, 1), Byte(plain, 0), plain.substr(2)};
    if (answerPings && packet.family == OP_SECURITY && packet.action == AC_SET && plain.size() >= 5) {
        // The ping (Packets.cpp Connection_Ping, every 20 s): its value, sent as value + offset and the offset,
        // starts the sequence from now on, and the answer (OP_SECURITY AC_SYN1) clears ping_timeout, which removes a
        // player who missed two pings. The packet is still returned.
        seqStart = Decode(std::string_view(plain).substr(2, 2)) - Decode(std::string_view(plain).substr(4, 1));
        Send(OP_SECURITY, AC_SYN1, "k");
    }
    return packet;
}

std::string Session::Expect(int family, int action, Seconds timeout)
{
    const auto end = After(timeout);
    for (;;) {
        Packet packet = Recv(AtLeastATenth(Left(end)));
        if (stale_ && *stale_ == packet) {
            stale_.reset();
        } else if (packet.family == family && packet.action == action) {
            return std::move(packet.data);
        }
        if (Clock::now() >= end) {
            throw TimeoutError("no packet " + std::to_string(family) + "/" + std::to_string(action) +
                               " from the server");
        }
    }
}

std::string Session::Request(int family, int action, std::string_view data, const RequestOptions& options)
{
    const auto [replyFamily, replyAction] = options.reply.value_or(std::pair{family, AC_RESULT});
    const auto end = After(options.timeout);
    bool sentAgain = false;
    for (;;) {
        Send(family, action, data);
        const auto waitEnd = std::min(end, After(options.silence));
        std::string answer;
        try {
            answer = Expect(replyFamily, replyAction, AtLeastATenth(Left(waitEnd)));
        } catch (const TimeoutError&) {
            if (Clock::now() >= end) {
                throw;
            }
            sentAgain = true;
            continue;
        }
        const bool notYet = std::any_of(options.againOn.begin(), options.againOn.end(),
                                        [&](const std::string& prefix) { return answer.rfind(prefix, 0) == 0; });
        if (notYet && After(options.every) < end) {
            std::this_thread::sleep_for(options.every);
            continue;
        }
        if (sentAgain) {
            stale_ = Packet{replyFamily, replyAction, answer};
        }
        return answer;
    }
}

void Session::Close()
{
    socket_.Close();
}

} // namespace verity::flows
