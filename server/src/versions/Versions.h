// The client versions a server serves (ADAPTATIONS.md A-VERSIONS, docs/VERSIONS_PLAN.md 3.1): [game] clients in
// config/verity.ini. The original serves the 0.0.28 client; the port can also serve the 0.3.29K client, alone or
// beside it. Each connection's version is known from its init packet, before anything else is sent.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace verity::versions {

// The protocols the port speaks. The number is the protocol line's minor version, which raw init reply 20 names.
enum class Protocol { V0028 = 0, V0329 = 3 };

// [game] clients: which clients are served. The default (a missing key) is 0.0.28 alone, 1.0.0's behaviour.
struct ClientSet {
    bool v0028 = true;
    bool v0329 = false;
    bool operator==(const ClientSet&) const = default;
};

// [v03]: the 0.3 behaviour's settings (docs/server/CONFIG.md). They apply to 0.3 connections only.
struct V03Settings {
    // ACCOUNT CONFIG's reply time: how long the 0.3.29K client shows "account accepted" before it sends the new
    // account (S2). The client takes 10 to 600 s and waits 120 s when the server sends nothing [code: K
    // Animationprotector.cpp SetServerReplyTimeout]. 10, its shortest, is our choice [inferred: no record of the
    // official server's value; the closest the client allows to 0.0.28's short wait] (docs/server/CONFIG.md).
    int accountReplyTimeoutS = 10;
    // LOGIN CONFIG's character-create limits (S3), which the create checks of a 0.3 connection follow: the skins
    // (0 to skins - 1), the hair styles (1 to hairStyles) and the longest name. The defaults are the original's own
    // create checks (4, 20, 12), also K's defaults [code: S Packets.cpp OP_CHARACTER AC_NEW; K Ctrl_menu.cpp,
    // Animationprotector.cpp].
    int skins = 4;
    int hairStyles = 20;
    int nameMaxLength = 12;
    // BARBER OPEN's price per level: K shows base + level * this, base 0, and the server charges the same. 20 is the
    // official one [notes: "+ barber 20gold per lvl, cheap haircuts for all"], also K's own when the server sends
    // none [code: K Packetproces.cpp OP_BARBER AC_OPEN]. A 0.0.28 connection keeps the original's 200 a level.
    int barberPricePerLevel = 20;
    // S9, the captcha: after this many npc kills a 0.3 player is shown one, and until it is answered kills give no
    // experience; 0, the default, is off [notes: "bot captcha", the inCaptcha flag]. The right answer gives
    // captchaRewardExp experience [notes: "+ captcha rewards (experience)"]; above 0, since K tells the server of an
    // easy captcha's answer only when it carries a reward [code: K Ctrl_captcha.cpp Submit].
    int captchaKills = 0;
    int captchaRewardExp = 100;
    // A private server's switches for three 0.3 answers, each on by default, which is 0.3's behaviour. Off sends no
    // reply and keeps the connection: S6's BOSS SYN1 is not sent (as in 1.0.0); S7's ADMIN GET is taken with no
    // ADMIN CONFIRM (1.0.0 dropped the connection there, A-V03-PAIRS); S4's equip over a worn weapon or shield is
    // refused with no reply, as by the original's Player_EquipItem. K then draws no bar and shows no lookup memo [code:
    // K Packetproces.cpp OP_BOSS, OP_ADMIN; K Packetoperations.cpp RequestItemInfo, which waits for no reply]; for the
    // swap it says "This server not (yet) support item-hotswap" at every later equip over a worn weapon or shield until
    // it is closed [code: K Ctrl_inventory.cpp UseItem, equip_pending and hotswap_supported] (docs/server/CONFIG.md,
    // [v03] hotswap).
    bool bossBars = true;
    bool itemLookup = true;
    bool hotswap = true;
    // A-V03-TPOTHERS: other players' TP drain and TP recovery, which the stock K draws only for its own player. On, a
    // 0.3 connection is sent OTHERS TP (family 200, action 18; docs/server/PROTOCOL-EXT.md) where the server tells
    // others of the same player's HP: a map's drain and a heal item. Off, the default, is the original's packets.
    bool showOthersTp = false;
    bool operator==(const V03Settings&) const = default;
};
inline constexpr int kAccountReplyTimeoutMinS = 10;
inline constexpr int kAccountReplyTimeoutMaxS = 600;
// K's create screen has 12 skin slots [code: K Gfx_menu.cpp, Sys_mouse.cpp]; a style is one EO byte [inferred: no
// client limit of its own]; K keeps a name length to 12-14 [code: K Packetproces.cpp OP_LOGIN AC_CONFIG].
inline constexpr int kSkinsMax = 12;
inline constexpr int kHairStylesMax = 252;
inline constexpr int kNameMaxLengthMin = 12;
inline constexpr int kNameMaxLengthMax = 14;
// BARBER OPEN's prices are 2-byte numbers [notes: techinfo, "values accepted: ( 0 - 64008 )"].
inline constexpr int kBarberPriceMax = 64008;
inline constexpr int kCaptchaKillsMax = 1000000;
// The reward: K reads 4 bytes, techinfo gives 3; the 3-byte limit suits both [notes: "rewardEXP // length: 3bytes"].
inline constexpr int kCaptchaRewardMax = 16194276;

// "0.0.28", "0.3.29" or both, comma-separated, in any order. Throws std::runtime_error naming `where` otherwise.
ClientSet ParseClients(const std::string& value, const std::string& where);

// "0.0.28", "0.3.29" or "0.0.28, 0.3.29": the form ParseClients reads.
std::string Describe(const ClientSet& clients);

// What the server does with an init packet's version.
struct Verdict {
    enum class Kind {
        Original, // the original's own version check runs, unchanged
        Version,  // raw init reply 1, naming the version below: the client's own "wrong version" message
        Protocol, // raw init reply 20, naming the protocol below: "Incompatible server protocol"
    };
    Kind kind = Kind::Original;
    Protocol protocol = Protocol::V0028; // Original: the connection's protocol; Protocol: the line the server speaks
    int major = 0;                       // Version: the version the client should be
    int minor = 0;
    int patch = 0;
};

// The verdict for a client that sent `major.minor.patch` [code: 0.3.29K Packetcontrols.cpp HandleRawPacket reads
// reply 1 with its three bytes and reply 20 with one]:
//   - a 0.3 client: served when 0.3.29 is listed and it is at least 0.3.29, reply 1 naming 0.3.29 when it is older,
//     reply 20 when 0.3.29 is not listed;
//   - any other client on a server that lists 0.0.28: the original's check decides, byte for byte as in 1.0.0 (it
//     accepts any 0.x.y with y >= 28, so 0.2.29 and 0.4.60 too, and sends reply 1 naming 0.0.28 to the rest);
//   - on a 0.3-only server, a 0.0 client gets reply 1 naming 0.3.29, which the 0.0.28 client shows as its
//     wrong-version message, and any other version (0.1, 0.2, 0.4 and later) reply 20.
// Reply 20 names the protocol line the server speaks [inferred: K only prints the number]: 3 when it serves 0.3.29,
// otherwise 0.
Verdict Judge(const ClientSet& clients, int major, int minor, int patch);

// The raw init reply for a refusal (Version or Protocol), as the original builds its init replies: the length (2
// EO digits), 255 255, the code and its values. Empty for Original.
std::string BuildRefusal(const Verdict& verdict);

// A mixed server's pub files must be ones the 0.0.28 client reads [code: the 0.0.28 client's pub loaders read the
// first part's header, then exactly 900 records from each part (250 for classes) until the header's count]: every
// part but the last holds exactly that many records and the parts' records add up to the header's count. The 0.3
// Pub Studio writes parts of any size. Returns one line per problem (empty when the files are fine), naming the file.
std::vector<std::string> CheckPubParts(const std::filesystem::path& pubFolder);

} // namespace verity::versions
