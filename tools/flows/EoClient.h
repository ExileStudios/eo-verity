// A minimal 0.0.28 client for the server's own flows, derived from the server's code paths (Packets.cpp), not from a
// capture of the original: derived, not yet trace-confirmed.
//
// - A packet on the wire: its length (2 EO bytes), then the payload.
// - Client to server: [action, family, sequence byte, data...], interleaved by the client multiple
//   (EO_Encode_Interleave), then every byte but 128 with its top bit flipped.
// - Server to client: [action, family, data...], scrambled the same way with the server multiple.
// - The sequence: the init reply carries ping_history[0] + 13 as (seq1, seq2) = divmod(total, 7); the server counts
//   one per packet (1..9, then 0) and accepts sequence byte - 1 - count among its last three ping values.
//
//   Session s = Session::Tcp("127.0.0.1", port);      // or Session::WebSocket("127.0.0.1", port, "/")
//   s.Init();
//   s.Send(OP_LOGIN, AC_REQUEST, Fields({"name", "pass"}));
//   const Packet p = s.Recv();
#pragma once

#include "Net.h"

#include <array>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::flows {

inline constexpr unsigned char kBreak = 0xFF;

// `n` random bytes (a WebSocket key or mask), and RFC 4648 base64 with padding.
std::string RandomBytes(std::size_t n);
std::string Base64(std::string_view bytes);

// Packets.h / Playercommand.h
inline constexpr int OP_SECURITY = 1;
inline constexpr int AC_CONFIRM = 2;
inline constexpr int OP_ACCOUNT = 2;
inline constexpr int OP_LOGIN = 4;
inline constexpr int AC_REQUEST = 1;
inline constexpr int AC_RESULT = 3;
inline constexpr int AC_UPDATE = 5;
inline constexpr int AC_NEW = 6;
inline constexpr int AC_SET = 8;
inline constexpr int AC_SYN1 = 240;

// The 0.3.29K client's own numbers, which the 0.0.28 units do not name (K Packetcontrols.h PacketFamily,
// PacketAction).
inline constexpr int OP_ITEM = 14;
inline constexpr int OP_ADMIN = 48;
inline constexpr int OP_BOSS = 52;
inline constexpr int OP_CAPTCHA = 249;
inline constexpr int AC_GET = 9;
inline constexpr int AC_PUBLIC = 21;
inline constexpr int AC_SWAP = 35;
inline constexpr int AC_CONFIG = 220;
inline constexpr int AC_ERROR = 250;

// The 0.3.29K client's requests the original has no handler for (docs/VERSIONS_PLAN.md 1.1; ADAPTATIONS.md
// A-V03-PAIRS, A-V03-ITEMS, A-V03-CAPTCHA). The original drops a connection on each.
struct V03Request {
    int family;
    int action;
    const char* what;
};
inline constexpr std::array<V03Request, 9> kV03Requests = {{
    {OP_LOGIN, AC_GET, "recovery: the recover button"},
    {OP_LOGIN, AC_NEW, "recovery: the account and the mail"},
    {OP_LOGIN, AC_CONFIRM, "recovery: the code"},
    {OP_LOGIN, AC_UPDATE, "recovery: the new password"},
    {OP_ACCOUNT, AC_CONFIRM, "signup: the code, when ACCOUNT CONFIG turned confirmation on"},
    {OP_ITEM, AC_PUBLIC, "a title certificate's title (item type 28)"},
    {OP_CAPTCHA, AC_RESULT, "a captcha's answer"},
    {OP_CAPTCHA, AC_REQUEST, "a new captcha picture"},
    {OP_ADMIN, AC_GET, "the #item and #npc lookups"},
}};

// Request's pacing: how long after a "not yet" reply it asks again, how long it waits for any reply before it sends
// the request again, and for how long in all. A copy of a request the server took but has not answered yet (its
// database is slow on a busy host) can drop the connection in the original: a second LOGIN REQUEST once the account
// is logged in, a second CHARACTER NEW while the first one's name is pending (Packets.cpp; pending_char_name). So a
// request is sent again only after a silence no slow database explains; the one silent drop a flow meets, the create
// cooldown, is waited out first (kCreateCooldown).
inline constexpr Seconds kResend{3.0};
inline constexpr Seconds kSilence{20.0};
inline constexpr Seconds kRequestTotal{60.0};
// account_create_cooldown: 6 after an account check or create, and a create while it is over 4 is dropped without a
// word (Packets.cpp OP_ACCOUNT, OP_CHARACTER AC_NEW). It counts down once a game second: every 10 Game_Tick calls,
// each 10 timer ticks of 15.625 ms (S-TIMER), so 1.5625 s. Two of them take at most 3.125 s, so 4 s pass before the
// next create on the same connection; on a starved server, where they run longer still, the create may still be
// dropped, and is then sent again after kSilence.
inline constexpr Seconds kCreateCooldown{4.0};

inline constexpr int LOGIN_WRONG_USER = 1;
inline constexpr int LOGIN_WRONG_PASSWORD = 2;
inline constexpr int LOGIN_OK = 3;
inline constexpr int ACCOUNT_EXISTS = 1;
inline constexpr int ACCOUNT_CREATED = 3;
inline constexpr int ACCOUNT_CHANGE_FAILED = 5;
inline constexpr int ACCOUNT_CHANGED = 6;

// The client's version in its init packet.
using Version = std::array<int, 3>;
inline constexpr Version kVersion0028 = {0, 0, 28};
inline constexpr std::string_view kHdid = "1234567890";

// The init packet, framed: 255 255, the challenge (3 bytes), the version (1 byte each), 113, the hdid's length + 1,
// the hdid.
std::string InitPacket(int challenge = 12345, std::string_view hdid = kHdid, Version version = kVersion0028);

// Break-terminated strings, as PacketReader_GetBreakString reads them.
std::string Fields(const std::vector<std::string_view>& values);

// One packet from the server: its family, its action and its data.
struct Packet {
    int family = 0;
    int action = 0;
    std::string data;
    bool operator==(const Packet&) const = default;
};

struct RequestOptions {
    std::optional<std::pair<int, int>> reply; // family and action; none: the request's family, AC_RESULT
    std::vector<std::string> againOn;         // a reply starting with one of these is a "not yet"
    Seconds every = kResend;
    Seconds silence = kSilence;
    Seconds timeout = kRequestTotal;
};

class Session {
public:
    // `preface`: raw bytes sent first (a PROXY protocol header, as a load balancer would). Throws ConnectionError.
    static Session Tcp(const std::string& host, int port, std::string_view preface = {});
    // `headers`: extra request headers (X-Forwarded-For, as a reverse proxy adds); `preface`: raw bytes first. Throws
    // ConnectionError when the handshake fails (its status line).
    static Session WebSocket(const std::string& host, int port, const std::string& path = "/",
                             const std::vector<std::pair<std::string, std::string>>& headers = {},
                             std::string_view preface = {});

    // Sends the init packet; the server's raw init reply (no accept sent).
    std::string Hello(std::string_view hdid = kHdid, Version version = kVersion0028);
    std::string Init(std::string_view hdid = kHdid, Version version = kVersion0028);
    // Takes the multiples and the sequence start from an init reply and sends the client's accept; throws
    // ConnectionError when the reply refuses the connection.
    std::string Accept(const std::string& reply);

    void Send(int family, int action, std::string_view data);
    // The next packet; TimeoutError after `timeout`. With answerPings, a ping is answered as a client does (and still
    // returned).
    Packet Recv(Seconds timeout = Seconds(10));
    // The data of the next packet of this family and action: others are skipped, and so is one late copy of the reply
    // a request got after it was sent again.
    std::string Expect(int family, int action, Seconds timeout = Seconds(10));
    // Sends a request and returns its reply's data. The original answers some requests only when it is ready for them
    // and drops the others without a word: a create inside the create cooldown, and a query the database queue drops
    // (the same kind from the same player as the one it last ran, until its thread has slept 25 ms after it). A
    // request with no reply within `silence` is sent again, as a player presses the button again; a reply that starts
    // with one of `againOn` (a "not yet", such as LoggedIn while the server still removes the account's last
    // connection) is asked again after `every`. Each is a request the original ignores or refuses with no change, so
    // asking again is what a player does. TimeoutError after `timeout`.
    std::string Request(int family, int action, std::string_view data, const RequestOptions& options = {});

    // The extension channel (WebSocket text frames, docs/server/PROTOCOL-EXT.md).
    void SendText(std::string_view line);
    // The next text frame; binary frames that arrive meanwhile stay buffered for Recv.
    std::string RecvText(Seconds timeout = Seconds(10));
    // Reads until the server closes (closeCode is then set for a WebSocket); TimeoutError when it does not.
    void WaitClosed(Seconds timeout = Seconds(10));
    void Close();

    // Off: pings are only returned, as the packet tests' exact streams expect. On: answered as a client does, for a
    // session longer than the 40 s or so the server keeps a player who does not answer.
    bool answerPings = false;
    int serverMultiple = 0;
    int clientMultiple = 0;
    int playerId = 0;
    long long seqStart = 0;
    std::deque<std::string> texts; // text frames not read yet, in order
    std::optional<int> closeCode;  // the server's WebSocket close code, once it closed
    std::string closeReason;
    // The reply the last request got after it was sent again (Expect skips one late copy of it), if it was.
    const std::optional<Packet>& stale() const { return stale_; }

private:
    Session(Socket socket, bool websocket) : socket_(std::move(socket)), websocket_(websocket) {}

    void Write(std::string_view data, int opcode = 0x2);
    bool Fill(Seconds timeout);
    std::string Exact(std::size_t n, Seconds timeout);
    std::string NextPacket(Seconds timeout);

    Socket socket_;
    bool websocket_ = false;
    std::string buffer_;
    int count_ = 0;
    std::optional<Packet> stale_; // the reply a request got after it was sent again
};

} // namespace verity::flows
