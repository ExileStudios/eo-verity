// The client's packets, on the game units themselves (both trees: client_game_tests and client_game_tests_0329k): the
// number encoding, the byte scrambling both ways, the frame lengths, and the connection's first exchange as the
// server sees it. The client sends its init request; the server's init reply sets the keys, the sequence and the
// player id, and the client confirms them encrypted; then a ping from the server, encrypted with the client's
// receive key, is decoded and answered with the pong. The server side is written here from the protocol, apart from
// the client's own functions, so an encoding fault on either side shows. Every byte is the test's own: a fake
// transport takes what the socket sends, and the word filter the client reads at start is a file the test writes.
#include <vcl.h>

#include "Animationprotector.h"
#include "Packetcontrols.h"
#include "Packetoperations.h"
#include "Stringunit.h"
#include "Tmainform.h"
#if defined(VERITY_GAME_0329K)
#include "Fileprotection.h"
#endif

#include <ScktComp.hpp>
#include <verity/net/Resume.h>
#include <verity/net/Transport.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
// The legacy prelude's remove(path) macro would rewrite libc++'s std::filesystem::remove declarations on wasm.
#pragma push_macro("remove")
#undef remove
#include <filesystem>
#pragma pop_macro("remove")
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace {

// UnscrambleBytes takes unsigned char pointers in 0.0.28 and char pointers in 0.3.29K (A003).
#if defined(VERITY_GAME_0329K)
using ScrambleByte = char;
#else
using ScrambleByte = unsigned char;
#endif

// --- The protocol, as the server writes and reads it ---

// A number in base 253, each digit plus one, lowest first, padded with 254 to `width`.
std::string Enc(unsigned value, std::size_t width)
{
    std::string out;
    do {
        out += static_cast<char>(value % 253 + 1);
        value /= 253;
    } while (value != 0);
    while (out.size() < width)
        out += static_cast<char>(254);
    return out;
}

unsigned Dec(std::string_view bytes)
{
    unsigned value = 0;
    unsigned scale = 1;
    for (const char c : bytes) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte == 254)
            break;
        value += (byte - 1U) * scale;
        scale *= 253;
    }
    return value;
}

// Each run of bytes the key divides, reversed where it stands (its own inverse).
std::string FlipRuns(int key, const std::string& bytes)
{
    std::string out;
    std::size_t i = 0;
    while (i < bytes.size()) {
        if (static_cast<unsigned char>(bytes[i]) % key != 0) {
            out += bytes[i++];
            continue;
        }
        std::size_t end = i;
        while (end < bytes.size() && static_cast<unsigned char>(bytes[end]) % key == 0)
            ++end;
        const std::string run = bytes.substr(i, end - i);
        out.append(run.rbegin(), run.rend());
        i = end;
    }
    return out;
}

// Read alternately from the front and the back...
std::string Interleave(const std::string& bytes)
{
    std::string out;
    std::size_t front = 0;
    std::size_t back = bytes.size();
    while (front < back) {
        out += bytes[front++];
        if (front < back)
            out += bytes[--back];
    }
    return out;
}

// ...and back: the bytes at even places in order, then those at odd places from the last.
std::string Deinterleave(const std::string& bytes)
{
    std::string even;
    std::string odd;
    for (std::size_t i = 0; i < bytes.size(); ++i)
        (i % 2 == 0 ? even : odd) += bytes[i];
    std::reverse(odd.begin(), odd.end());
    return even + odd;
}

// The high bit of every byte but 128 flipped, so no byte is 0 (its own inverse).
std::string FlipHigh(std::string bytes)
{
    for (char& c : bytes) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte != 128)
            c = static_cast<char>(byte ^ 0x80U);
    }
    return bytes;
}

std::string Scramble(int key, const std::string& bytes)
{
    return Interleave(FlipRuns(key, bytes));
}

std::string Unscramble(int key, const std::string& bytes)
{
    return FlipRuns(key, Deinterleave(bytes));
}

// One frame from the server: its length, then the bytes (raw), or action, family and data encrypted.
std::string RawFrame(const std::string& body)
{
    return Enc(static_cast<unsigned>(body.size()), 2) + body;
}

std::string ServerPacket(int key, int action, int family, const std::string& data)
{
    const std::string body =
        FlipHigh(Scramble(key, std::string(1, static_cast<char>(action)) + static_cast<char>(family) + data));
    return RawFrame(body);
}

struct ClientPacket {
    int action = 0;
    int family = 0;
    unsigned sequence = 0;
    std::string data;
};

// One encrypted packet the client sent, read as the server reads it; `sent` loses the bytes read.
ClientPacket ReadClientPacket(int key, std::string& sent)
{
    REQUIRE(sent.size() >= 2);
    const unsigned length = Dec(sent.substr(0, 2));
    REQUIRE(sent.size() >= 2 + length);
    const std::string body = Unscramble(key, FlipHigh(sent.substr(2, length)));
    sent.erase(0, 2 + length);
    REQUIRE(body.size() >= 3);
    ClientPacket packet;
    packet.action = static_cast<unsigned char>(body[0]);
    packet.family = static_cast<unsigned char>(body[1]);
    packet.sequence = Dec(body.substr(2, 1));
    packet.data = body.substr(3);
    return packet;
}

std::string Bytes(std::initializer_list<int> values)
{
    std::string out;
    for (const int value : values)
        out += static_cast<char>(value);
    return out;
}

// --- The client's surroundings ---

// The server end of the connection: what the client's socket sends.
class FakeServer final : public verity::net::Transport {
public:
    std::string sent;
    bool Connect(const std::string&, int) override { return true; }
    void Close() override {}
    int Send(const std::string& bytes) override
    {
        sent += bytes;
        return static_cast<int>(bytes.size());
    }
    std::vector<verity::net::TransportEvent> Poll() override { return {}; }
    bool Connected() const override { return true; }
};

// The word filter the client reads as it is made (.\data\dat003.edf): three words, scrambled with 26 as the data
// file is; 'h' (104), 'N' (78) and '4' (52) are multiples of 26, so runs are reversed too.
const char* const kFilterWords[] = {"hush", "N4h", "elephant"};

// The main form the client reaches through MainForm, with the members the connection uses: the socket (on a fake
// transport), the version, the texts (the word filter's file name) and the screen (not the menu, so the init reply
// opens no form). Zeroed storage first, as the program's heap would leave the members the test does not set.
std::vector<TMainForm*> test_forms;

struct ConnectionScope {
    TMainForm* form = nullptr;
    FakeServer* server = nullptr;
    alignas(AnimationController) unsigned char animation_storage[sizeof(AnimationController)] = {};

    ConnectionScope()
    {
        std::filesystem::create_directories("data");
        std::string words;
        for (const char* word : kFilterWords)
            words += std::string(word) + ":";
        const std::string file = Scramble(26, words);
        std::ofstream("data/dat003.edf", std::ios::binary)
            .write(file.data(), static_cast<std::streamsize>(file.size()));

        void* raw = ::operator new(sizeof(TMainForm));
        std::memset(raw, 0, sizeof(TMainForm));
        form = new (raw) TMainForm(nullptr);
        test_forms.push_back(form);
        MainForm = form;
        form->strings = new StringContainer(0);
#if defined(VERITY_GAME_0329K)
        form->files = new FileController();
#endif
        form->version_major = 0;
        form->version_minor = 3;
        form->version_build = 28;
        auto* animation = reinterpret_cast<AnimationController*>(animation_storage);
        animation->screen_mode = ScreenMode_Intro;
        form->animation = animation;
        auto transport = std::make_unique<FakeServer>();
        server = transport.get();
        verity::net::resume::Session::Instance().Offer(std::move(transport));
        form->client = new TClientSocket(nullptr);
        form->client->Active = true; // takes the offered connection over
    }
    ~ConnectionScope()
    {
        form->client->Active = false;
        MainForm = nullptr;
        std::error_code ignored;
        (std::filesystem::remove)("data/dat003.edf", ignored);
        (std::filesystem::remove)("data", ignored); // only when empty
    }
    ConnectionScope(const ConnectionScope&) = delete;
    ConnectionScope& operator=(const ConnectionScope&) = delete;

    TCustomWinSocket* Socket() const { return form->client->Socket; }
};

// The game's objects live for the whole run and are never freed (empty destructors); the tests keep theirs reachable.
std::vector<Client*> test_clients;

// A client made as the game makes it, once the form is there; the form's net_client, as TMainForm sets it.
Client& NewClient()
{
    test_clients.push_back(new Client());
    MainForm->net_client = test_clients.back();
    return *test_clients.back();
}

} // namespace

TEST_CASE("Packets: numbers encode in base 253 plus one, padded with 254, and decode back")
{
    ConnectionScope scope;
    Client& client = NewClient();
    const unsigned values[] = {0, 1, 7, 252, 253, 254, 64008, 64009, 64010, 999999, 16194276, 16194277};
    for (const unsigned value : values) {
        CAPTURE(value);
        const std::string expected = Enc(value, 1);
        CHECK(client.EncodeNumber(value, 1).str() == expected);
        CHECK(client.EncodeNumber(value, 4).str() == Enc(value, 4));
        CHECK(static_cast<unsigned>(client.DecodeNumber(AnsiString(std::string_view(Enc(value, 4))))) == value);
    }
    // A frame's length is the first two digits; 254 or 0 ends it.
    CHECK(client.DecodeLength(AnsiString(std::string_view(Enc(300, 2)))) == 300);
    CHECK(client.DecodeLength(AnsiString(std::string_view(Enc(17, 2)))) == 17);
    CHECK(client.DecodeLength(AnsiString(std::string_view(Bytes({9, 0})))) == 8);
}

TEST_CASE("Packets: the scramble and its undoing match the server's, for every key and byte")
{
    ConnectionScope scope;
    Client& client = NewClient();
    std::string all;
    for (int byte = 1; byte < 256; ++byte)
        all += static_cast<char>(byte);
    const std::string samples[] = {"", "a", "ab", Bytes({2, 4, 6, 8, 1, 12, 3}), all, "hello, server"};
    for (int key = 1; key <= 12; ++key) {
        for (const std::string& sample : samples) {
            CAPTURE(key);
            CAPTURE(sample.size());
            std::string copy = sample;
            const AnsiString scrambled = client.ScrambleBytes(key, copy.data(), copy.data() + copy.size());
            CHECK(scrambled.str() == Scramble(key, sample));
            std::string back = Scramble(key, sample);
            auto* begin = reinterpret_cast<ScrambleByte*>(back.data());
            CHECK(client.UnscrambleBytes(key, begin, begin + back.size()).str() == sample);
        }
    }
    CHECK(client.FlipHighBits(AnsiString(std::string_view(all))).str() == FlipHigh(all));
}

TEST_CASE("Packets: the connection's first exchange and a ping, as the server sees them")
{
    ConnectionScope scope;
    Client& client = NewClient();
    // The word filter the client read as it was made.
    REQUIRE(client.word_filter->Count == 3);
    for (int i = 0; i < 3; ++i)
        CHECK(client.word_filter->Strings[i] == AnsiString(kFilterWords[i]));

    // The init request, unencrypted: two 255 markers, the challenge, the version, 112, then the drive's serial
    // number as text (the stand-in's fixed 0x0EB0C0DE).
    client.SendInitRequest();
    std::string sent = scope.server->sent;
    scope.server->sent.clear();
    REQUIRE(sent.size() >= 2);
    CHECK(Dec(sent.substr(0, 2)) == sent.size() - 2);
    const std::string serial = "246464734";
    REQUIRE(sent.size() == 2 + 2 + 3 + 5 + serial.size());
    CHECK(sent.substr(2, 2) == Bytes({255, 255}));
    CHECK(Dec(sent.substr(4, 3)) == static_cast<unsigned>(client.challenge));
    CHECK(client.challenge < 1000000);
    CHECK(sent.substr(7, 5) == Enc(0, 1) + Enc(3, 1) + Enc(28, 1) + Enc(112, 1) + Enc(9, 1));
    CHECK(sent.substr(12) == serial);

    // The server's init reply, raw: kind 2, the sequence's two bytes, the client's receive and send keys, its player
    // id and the challenge's answer. It comes in two pieces, as a stream may split it.
    const int receive_key = 6;
    const int send_key = 11;
    const unsigned player_id = 1234;
    const std::string reply = RawFrame(Bytes({255, 255, 2, 20, 5, receive_key, send_key}) + Enc(player_id, 2) +
                                       Enc(static_cast<unsigned>(client.HashChallenge(client.challenge)), 3));
    client.ReceiveData(scope.Socket(), AnsiString(std::string_view(reply.substr(0, 5))));
    CHECK_FALSE(client.is_initialized);
    client.ReceiveData(scope.Socket(), AnsiString(std::string_view(reply.substr(5))));
    CHECK(client.is_initialized);
    CHECK(client.receive_key == receive_key);
    CHECK(client.send_key == send_key);
    CHECK(client.GetPlayerId() == static_cast<int>(player_id));
    CHECK(client.sequence_start == 7 * 20 + 5 - 13);

    // The client confirms, encrypted with its send key: action CONFIRM, family SECURITY, the first sequence number,
    // and both keys and the id back.
    sent = scope.server->sent;
    scope.server->sent.clear();
    const ClientPacket confirm = ReadClientPacket(send_key, sent);
    CHECK(sent.empty());
    CHECK(confirm.action == AC_CONFIRM);
    CHECK(confirm.family == OP_SECURITY);
    CHECK(confirm.sequence == static_cast<unsigned>(client.sequence_start + 1));
    CHECK(confirm.data == Enc(send_key, 2) + Enc(receive_key, 2) + Enc(player_id, 2));

    // A ping, encrypted with the receive key, and in the same read a ban notice (raw): the ping sets the sequence
    // (base 200 less 7) and is answered with the pong, the next sequence number after it.
    const std::string ping = ServerPacket(receive_key, AC_SET, OP_SECURITY, Enc(200, 2) + Enc(7, 1));
    const std::string ban = RawFrame(Bytes({255, 255, 3, 2, 30}));
    client.ReceiveData(scope.Socket(), AnsiString(std::string_view(ping + ban)));
    CHECK(client.sequence_start == 193);
    sent = scope.server->sent;
    const ClientPacket pong = ReadClientPacket(send_key, sent);
    CHECK(sent.empty());
    CHECK(pong.action == AC_SYN1);
    CHECK(pong.family == OP_SECURITY);
    CHECK(pong.sequence == 193 + 2);
    CHECK(pong.data == "k");
    CHECK(client.is_banned);
    CHECK(client.is_permanent_ban);
    CHECK(client.ban_minutes == 30);
    CHECK(client.receive_buffer.Length() == 0);
}

TEST_CASE("Packets: a bare refusal of the connection, and the sequence's ten steps")
{
    ConnectionScope scope;
    Client& client = NewClient();
    client.ReceiveData(scope.Socket(), AnsiString(std::string_view(RawFrame(Bytes({255, 255, 1})))));
    CHECK(client.init_rejected);
    CHECK_FALSE(client.is_banned);

    // Each packet takes the next of ten sequence numbers above the start, then the first again.
    client.SetConnectionKeys(40, 5, 7);
    client.sequence_counter = 0;
    std::vector<unsigned> sequence;
    for (int i = 0; i < 12; ++i) {
        std::string packet = client.BuildPacket(7, AC_REQUEST, OP_PLAYERS, "x").str();
        sequence.push_back(ReadClientPacket(7, packet).sequence);
    }
    CHECK(sequence == std::vector<unsigned>{41, 42, 43, 44, 45, 46, 47, 48, 49, 40, 41, 42});
    // An action or family of 0 is no packet.
    CHECK(client.BuildPacket(7, 0, OP_PLAYERS, "x").str().empty());
    CHECK(client.BuildPacket(7, AC_REQUEST, 0, "x").str().empty());
}

TEST_CASE("Packets: A006's requests start with their first field and nothing before it")
{
    // Each of these began `String packet = packet + ...`, reading the string it defined; the rewrite starts from
    // the empty string, which is what bcc32's one-pointer AnsiString read there.
    ConnectionScope scope;
    Client& client = NewClient();
    client.SetConnectionKeys(10, 5, 7);
    client.sequence_counter = 0;
    client.pending_action_tick = 70000; // CommitActionTime makes it the walk's action tick
    const std::string brk(1, static_cast<char>(255));
    const auto next = [&] {
        std::string sent = scope.server->sent;
        scope.server->sent.clear();
        const ClientPacket packet = ReadClientPacket(7, sent);
        CHECK(sent.empty());
        return packet;
    };
#if defined(VERITY_GAME_0329K)
    client.sender->SendPasswordReset("tester", "code9", "new2");
    const ClientPacket reset = next();
    CHECK(reset.action == AC_UPDATE);
    CHECK(reset.family == OP_LOGIN);
    CHECK(reset.data == "tester" + brk + "code9" + brk + "new2" + brk);
#else
    client.sender->SendLogin("tester", "secret");
    const ClientPacket login = next();
    CHECK(login.action == AC_REQUEST);
    CHECK(login.family == OP_LOGIN);
    CHECK(login.data == "tester" + brk + "secret" + brk);
#endif
    client.sender->SendChangePassword("tester", "old1", "new2");
    const ClientPacket change = next();
    CHECK(change.action == AC_UPDATE);
    CHECK(change.family == OP_ACCOUNT);
    CHECK(change.data == "tester" + brk + "old1" + brk + "new2" + brk);

    const std::string step = Enc(2, 1) + Enc(70000, 3) + Enc(10, 1) + Enc(12, 1);
    client.sender->SendWalk(2, 10, 12);
    const ClientPacket walk = next();
    CHECK(walk.action == AC_SET);
    CHECK(walk.family == OP_MOVE);
    CHECK(walk.data == step);
    client.sender->SendWalkNoWall(2, 10, 12);
    const ClientPacket no_wall = next();
    CHECK(no_wall.action == AC_CAST);
    CHECK(no_wall.data == step);
    client.sender->SendWalkGhost(2, 10, 12, 4);
    const ClientPacket ghost = next();
    CHECK(ghost.action == AC_HIT);
    CHECK(ghost.data == step);
#if defined(VERITY_GAME_0329K)
    // K's own: the title certificate's item, then the title.
    client.sender->SendChooseTitle(17, "Hero");
    const ClientPacket title = next();
    CHECK(title.action == AC_PUBLIC);
    CHECK(title.family == OP_ITEM);
    CHECK(title.data == Enc(17, 2) + brk + "Hero");
#endif
}
