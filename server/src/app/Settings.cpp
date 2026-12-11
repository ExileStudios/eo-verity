#include "app/Settings.h"

#include <boost/asio/ip/address.hpp>

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace verity::app {

namespace {

std::string trim(std::string_view s)
{
    std::size_t a = 0;
    std::size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) {
        ++a;
    }
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) {
        --b;
    }
    return std::string(s.substr(a, b - a));
}

std::string lower(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string upper(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

bool parseBool(const std::string& value, const std::string& where)
{
    const std::string v = lower(value);
    if (v == "on" || v == "true" || v == "yes" || v == "1") {
        return true;
    }
    if (v == "off" || v == "false" || v == "no" || v == "0") {
        return false;
    }
    throw std::runtime_error(where + ": expected on or off, got '" + value + "'");
}

int parsePort(const std::string& value, const std::string& where)
{
    std::size_t used = 0;
    int port = -1;
    try {
        port = std::stoi(value, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (value.empty() || used != value.size() || port < 0 || port > 65535) {
        throw std::runtime_error(where + ": not a port number (0-65535): '" + value + "'");
    }
    return port;
}

std::uint64_t parseUnsigned(const std::string& value, const std::string& where, const char* key)
{
    std::size_t used = 0;
    unsigned long long n = 0;
    try {
        n = std::stoull(value, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (value.empty() || used != value.size() || value[0] == '-' || n > 0xFFFFFFFFULL) {
        throw std::runtime_error(where + ": " + key + " must be a whole number, got '" + value + "'");
    }
    return n;
}

// A whole number from `low` to `high`; `why` names the range's origin in the message.
int parseRange(const std::string& value, const std::string& where, const char* key, int low, int high, const char* why)
{
    const std::uint64_t n = parseUnsigned(value, where, key);
    if (n < static_cast<std::uint64_t>(low) || n > static_cast<std::uint64_t>(high)) {
        throw std::runtime_error(where + ": " + key + " must be from " + std::to_string(low) + " to " +
                                 std::to_string(high) + " (" + why + "), got '" + value + "'");
    }
    return static_cast<int>(n);
}

std::string parseAddress(const std::string& value, const std::string& where)
{
    boost::system::error_code ec;
    static_cast<void>(boost::asio::ip::make_address(value, ec));
    if (ec) {
        throw std::runtime_error(where + ": not an IP address: '" + value + "' (0.0.0.0 = every interface)");
    }
    return value;
}

using Setter = void (*)(Settings&, const std::string& value, const std::string& where);

// Every key, as "section.key". The order is the documentation's (CONFIG.md, verity.example.ini).
const std::map<std::string, Setter>& keys()
{
    static const std::map<std::string, Setter> table = {
        {"server.activity_log",
         [](Settings& s, const std::string& v, const std::string& w) { s.activityLog = parseBool(v, w); }},
        {"server.licence",
         [](Settings& s, const std::string& v, const std::string& w) { s.licence = parseBool(v, w); }},
        {"server.tick_ms",
         [](Settings& s, const std::string& v, const std::string& w) {
             double ms = 0;
             try {
                 std::size_t used = 0;
                 ms = std::stod(v, &used);
                 if (used != v.size()) {
                     ms = 0;
                 }
             } catch (const std::exception&) {
                 ms = 0;
             }
             if (!(ms >= 1.0 && ms <= 1000.0)) {
                 throw std::runtime_error(w + ": tick_ms must be a number from 1 to 1000, got '" + v + "'");
             }
             s.tickMs = ms;
         }},
        {"server.log_level",
         [](Settings& s, const std::string& v, const std::string& w) {
             const std::string level = lower(v);
             if (level != "info" && level != "debug") {
                 throw std::runtime_error(w + ": log_level must be info or debug, got '" + v + "'");
             }
             s.debugLog = level == "debug";
         }},
        {"server.refused_step_refresh",
         [](Settings& s, const std::string& v, const std::string& w) { s.refusedStepRefresh = parseBool(v, w); }},
        {"server.view_edge_updates",
         [](Settings& s, const std::string& v, const std::string& w) { s.viewEdgeUpdates = parseBool(v, w); }},
        {"network.tcp_enabled",
         [](Settings& s, const std::string& v, const std::string& w) { s.network.tcpEnabled = parseBool(v, w); }},
        {"network.tcp_bind",
         [](Settings& s, const std::string& v, const std::string& w) { s.network.tcpBind = parseAddress(v, w); }},
        {"network.tcp_port",
         [](Settings& s, const std::string& v, const std::string& w) {
             if (lower(v) == "server.ini" || v.empty()) {
                 s.network.tcpPort.reset();
             } else {
                 s.network.tcpPort = parsePort(v, w);
             }
         }},
        {"network.ws_enabled",
         [](Settings& s, const std::string& v, const std::string& w) { s.network.wsEnabled = parseBool(v, w); }},
        {"network.ws_bind",
         [](Settings& s, const std::string& v, const std::string& w) { s.network.wsBind = parseAddress(v, w); }},
        {"network.ws_port",
         [](Settings& s, const std::string& v, const std::string& w) { s.network.wsPort = parsePort(v, w); }},
        {"network.ws_path",
         [](Settings& s, const std::string& v, const std::string& w) {
             if (v.empty() || v[0] != '/' || v.find_first_of("? \t") != std::string::npos) {
                 throw std::runtime_error(w + ": ws_path must start with / and have no query or spaces, got '" + v +
                                          "'");
             }
             s.network.wsPath = v;
         }},
        {"network.wss_enabled",
         [](Settings& s, const std::string& v, const std::string& w) { s.network.wssEnabled = parseBool(v, w); }},
        {"network.cert_file", [](Settings& s, const std::string& v, const std::string&) { s.network.certFile = v; }},
        {"network.key_file", [](Settings& s, const std::string& v, const std::string&) { s.network.keyFile = v; }},
        {"network.forbid_ports",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.network.forbiddenPorts.clear();
             std::size_t start = 0;
             while (start <= v.size()) {
                 const std::size_t comma = v.find(',', start);
                 const std::string item =
                     trim(v.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
                 if (!item.empty()) {
                     s.network.forbiddenPorts.insert(parsePort(item, w));
                 }
                 if (comma == std::string::npos) {
                     break;
                 }
                 start = comma + 1;
             }
         }},
        {"network.trusted_proxies",
         [](Settings& s, const std::string& v, const std::string& w) {
             try {
                 s.network.trustedProxies = net::TrustedProxies::Parse(v);
             } catch (const std::runtime_error& e) {
                 throw std::runtime_error(w + ": " + e.what());
             }
         }},
        {"network.tcp_proxy_protocol",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.network.tcpProxyProtocol = net::ParseProxyProtocol(trim(v), w);
         }},
        {"network.ws_proxy_protocol",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.network.wsProxyProtocol = net::ParseProxyProtocol(trim(v), w);
         }},
        {"network.resume",
         [](Settings& s, const std::string& v, const std::string& w) { s.resume.enabled = parseBool(v, w); }},
        {"network.resume_window_s",
         [](Settings& s, const std::string& v, const std::string& w) {
             const std::uint64_t seconds = parseUnsigned(v, w, "resume_window_s");
             if (seconds < 1 || seconds > 3600) {
                 throw std::runtime_error(w + ": resume_window_s must be from 1 to 3600, got '" + v + "'");
             }
             s.resume.windowSeconds = static_cast<int>(seconds);
         }},
        {"database.backend",
         [](Settings& s, const std::string& v, const std::string& w) {
             std::string b = lower(v);
             if (b == "mariadb") {
                 b = "mysql";
             }
             if (b != "sqlite" && b != "mysql") {
                 throw std::runtime_error(w + ": backend must be sqlite or mysql (MariaDB/MySQL), got '" + v + "'");
             }
             s.database.backend = b;
         }},
        {"database.sqlite_path",
         [](Settings& s, const std::string& v, const std::string&) { s.database.sqlitePath = v; }},
        {"database.mysql_host", [](Settings& s, const std::string& v, const std::string&) { s.database.host = v; }},
        {"database.mysql_port",
         [](Settings& s, const std::string& v, const std::string& w) { s.database.port = parsePort(v, w); }},
        {"database.mysql_database",
         [](Settings& s, const std::string& v, const std::string&) { s.database.database = v; }},
        {"database.mysql_user", [](Settings& s, const std::string& v, const std::string&) { s.database.user = v; }},
        {"database.mysql_password",
         [](Settings& s, const std::string& v, const std::string&) { s.database.password = v; }},
        {"security.password_hash",
         [](Settings& s, const std::string& v, const std::string& w) {
             const std::string scheme = lower(v);
             if (scheme == "legacy") {
                 s.passwords.scheme = security::Scheme::Legacy;
             } else if (scheme == "argon2id") {
                 s.passwords.scheme = security::Scheme::Argon2id;
             } else {
                 throw std::runtime_error(w + ": password_hash must be legacy or argon2id, got '" + v + "'");
             }
         }},
        {"security.memory_kib",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.passwords.memoryKib = parseUnsigned(v, w, "memory_kib");
         }},
        {"security.iterations",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.passwords.iterations = parseUnsigned(v, w, "iterations");
         }},
        {"security.parallelism",
         [](Settings& s, const std::string& v,
            const std::string&
                w) {
             s.passwords.parallelism = static_cast<std::uint32_t>(parseUnsigned(v, w, "parallelism")); }},
        {"security.upgrade_on_login",
         [](Settings& s, const std::string& v, const std::string& w) { s.passwords.upgradeOnLogin = parseBool(v, w); }},
        {"game.clients",
         [](Settings& s, const std::string& v, const std::string& w) { s.clients = versions::ParseClients(v, w); }},
        {"game.ignore_warp_levels",
         [](Settings& s, const std::string& v, const std::string& w) { s.ignoreWarpLevels = parseBool(v, w); }},
        {"game.count_levelup_kills",
         [](Settings& s, const std::string& v, const std::string& w) { s.countLevelUpKills = parseBool(v, w); }},
        {"game.restore_hp_on_respawn",
         [](Settings& s, const std::string& v, const std::string& w) { s.restoreHpOnRespawn = parseBool(v, w); }},
        {"game.drop_stale_trades",
         [](Settings& s, const std::string& v, const std::string& w) { s.dropStaleTrades = parseBool(v, w); }},
        {"game.action_timer_counts_date",
         [](Settings& s, const std::string& v, const std::string& w) { s.actionTimerCountsDate = parseBool(v, w); }},
        {"game.guild_create_all_members",
         [](Settings& s, const std::string& v, const std::string& w) { s.guildCreateAllMembers = parseBool(v, w); }},
        {"game.npc_talk_scale",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.npcTalk.scalePercent =
                 parseRange(v, w, "npc_talk_scale", 0, npctalk::kScaleMax, "percent of each npc's talk rate");
         }},
        {"game.npc_talk_map_gap_ms",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.npcTalk.mapGapMs = parseRange(v, w, "npc_talk_map_gap_ms", 0, npctalk::kGapMaxMs, "milliseconds");
         }},
        {"game.npc_talk_same_npc_gap_ms",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.npcTalk.sameNpcGapMs =
                 parseRange(v, w, "npc_talk_same_npc_gap_ms", 0, npctalk::kGapMaxMs, "milliseconds");
         }},
        {"game.npc_talk_rate_override",
         [](Settings& s, const std::string& v, const std::string& w) {
             try {
                 s.npcTalk.rateOverrides = npctalk::ParseRateOverrides(v);
             } catch (const std::runtime_error& e) {
                 throw std::runtime_error(w + ": " + e.what());
             }
         }},
        {"v03.account_reply_timeout_s",
         [](Settings& s, const std::string& v, const std::string& w) {
             const std::uint64_t seconds = parseUnsigned(v, w, "account_reply_timeout_s");
             if (seconds < versions::kAccountReplyTimeoutMinS || seconds > versions::kAccountReplyTimeoutMaxS) {
                 throw std::runtime_error(w + ": account_reply_timeout_s must be from 10 to 600 (the 0.3.29K " +
                                          "client's range), got '" + v + "'");
             }
             s.v03.accountReplyTimeoutS = static_cast<int>(seconds);
         }},
        {"v03.skins",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.v03.skins = parseRange(v, w, "skins", 1, versions::kSkinsMax, "the 0.3.29K client's skin slots");
         }},
        {"v03.hair_styles",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.v03.hairStyles = parseRange(v, w, "hair_styles", 1, versions::kHairStylesMax, "one byte");
         }},
        {"v03.name_max_length",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.v03.nameMaxLength = parseRange(v, w, "name_max_length", versions::kNameMaxLengthMin,
                                              versions::kNameMaxLengthMax, "the 0.3.29K client's range");
         }},
        {"v03.barber_price_per_level",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.v03.barberPricePerLevel =
                 parseRange(v, w, "barber_price_per_level", 0, versions::kBarberPriceMax, "two bytes");
         }},
        {"v03.captcha_kills",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.v03.captchaKills = parseRange(v, w, "captcha_kills", 0, versions::kCaptchaKillsMax, "0 is off");
         }},
        {"v03.captcha_reward_exp",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.v03.captchaRewardExp =
                 parseRange(v, w, "captcha_reward_exp", 1, versions::kCaptchaRewardMax, "three bytes");
         }},
        {"v03.boss_bars",
         [](Settings& s, const std::string& v, const std::string& w) { s.v03.bossBars = parseBool(v, w); }},
        {"v03.item_lookup",
         [](Settings& s, const std::string& v, const std::string& w) { s.v03.itemLookup = parseBool(v, w); }},
        {"v03.hotswap",
         [](Settings& s, const std::string& v, const std::string& w) { s.v03.hotswap = parseBool(v, w); }},
        {"v03.show_others_tp",
         [](Settings& s, const std::string& v, const std::string& w) { s.v03.showOthersTp = parseBool(v, w); }},
        {"sln.enabled",
         [](Settings& s, const std::string& v, const std::string& w) { s.sln.enabled = parseBool(v, w); }},
        {"sln.url", [](Settings& s, const std::string& v, const std::string&) { s.sln.url = v; }},
        {"sln.host", [](Settings& s, const std::string& v, const std::string&) { s.sln.host = v; }},
        {"sln.port",
         [](Settings& s, const std::string& v, const std::string& w) {
             if (lower(v) == "tcp_port" || v.empty()) {
                 s.sln.port.reset();
             } else {
                 s.sln.port = parseRange(v, w, "port", 1, 65535, "a port number");
             }
         }},
        {"sln.name", [](Settings& s, const std::string& v, const std::string&) { s.sln.name = v; }},
        {"sln.site", [](Settings& s, const std::string& v, const std::string&) { s.sln.site = v; }},
        {"sln.clienturl", [](Settings& s, const std::string& v, const std::string&) { s.sln.clientUrl = v; }},
        {"sln.zone", [](Settings& s, const std::string& v, const std::string&) { s.sln.zone = v; }},
        {"sln.period",
         [](Settings& s, const std::string& v, const std::string& w) {
             s.sln.periodS = parseRange(v, w, "period", sln::kMinPeriodS, sln::kMaxPeriodS, "seconds, as EOSERV");
         }},
        {"sln.uptime", [](Settings& s, const std::string& v, const std::string& w) { s.sln.uptime = parseBool(v, w); }},
        {"sln.discord", [](Settings& s, const std::string& v, const std::string&) { s.sln.discord = v; }},
        {"sln.facebook", [](Settings& s, const std::string& v, const std::string&) { s.sln.facebook = v; }},
        {"sln.twitter", [](Settings& s, const std::string& v, const std::string&) { s.sln.twitter = v; }},
        {"sln.youtube", [](Settings& s, const std::string& v, const std::string&) { s.sln.youtube = v; }},
        {"sln.bot_accounts",
         [](Settings& s, const std::string& v, const std::string& w) {
             try {
                 static_cast<void>(sln::BotAccounts(v));
             } catch (const std::runtime_error& e) {
                 throw std::runtime_error(w + ": " + e.what());
             }
             s.sln.botAccounts = v;
         }},
        {"sln.ca_file", [](Settings& s, const std::string& v, const std::string&) { s.sln.caFile = v; }},
    };
    return table;
}

void apply(Settings& s, const std::string& section, const std::string& key, const std::string& value,
           const std::string& where)
{
    const auto& table = keys();
    const auto it = table.find(section + "." + key);
    if (it == table.end()) {
        throw std::runtime_error(where + ": unknown key '" + key + "' in [" + section + "] (docs/server/CONFIG.md)");
    }
    it->second(s, value, where);
}

// The sections, in the documentation's order.
const std::vector<std::string>& sections()
{
    static const std::vector<std::string> list = {"server", "network", "database", "security", "game", "v03", "sln"};
    return list;
}

bool knownSection(const std::string& section)
{
    for (const std::string& known : sections()) {
        if (known == section) {
            return true;
        }
    }
    return false;
}

std::string sectionList()
{
    std::string list;
    for (const std::string& known : sections()) {
        list += (list.empty() ? "" : ", ") + known;
    }
    return list;
}

bool clash(const net::ListenSettings& n, int tcpPort)
{
    const auto any = [](const std::string& a) { return a == "0.0.0.0" || a == "::"; };
    return tcpPort != 0 && tcpPort == n.wsPort && (n.tcpBind == n.wsBind || any(n.tcpBind) || any(n.wsBind));
}

} // namespace

std::optional<std::string> ProcessEnvironment(const std::string& name)
{
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name.c_str()) != 0 || value == nullptr) {
        return std::nullopt;
    }
    std::string result(value);
    std::free(value); // NOLINT(cppcoreguidelines-no-malloc): _dupenv_s allocates with malloc
    return result;
#else
    const char* value = std::getenv(name.c_str()); // NOLINT(concurrency-mt-unsafe): read at start-up only
    if (value == nullptr) {
        return std::nullopt;
    }
    return std::string(value);
#endif
}

Settings LoadSettings(const std::string& path, const Environment& environment)
{
    Settings s;
    std::ifstream in(path);
    if (in) {
        std::string line;
        std::string section;
        int number = 0;
        while (std::getline(in, line)) {
            ++number;
            const std::string where = path + ":" + std::to_string(number);
            const std::string text = trim(line);
            if (text.empty() || text[0] == '#' || text[0] == ';') {
                continue;
            }
            if (text[0] == '[') {
                if (text.back() != ']') {
                    throw std::runtime_error(where + ": expected [section]");
                }
                section = lower(trim(text.substr(1, text.size() - 2)));
                if (!knownSection(section)) {
                    std::string problem = where;
                    problem.append(": unknown section [").append(section).append("] (").append(sectionList());
                    problem += ')';
                    throw std::runtime_error(problem);
                }
                continue;
            }
            const std::size_t eq = text.find('=');
            if (eq == std::string::npos) {
                throw std::runtime_error(where + ": expected key = value");
            }
            if (section.empty()) {
                throw std::runtime_error(where + ": key before the first [section]");
            }
            apply(s, section, lower(trim(text.substr(0, eq))), trim(text.substr(eq + 1)), where);
        }
    }
    if (environment) {
        for (const auto& [name, setter] : keys()) {
            const std::size_t dot = name.find('.');
            const std::string var = "VERITY_" + upper(name.substr(0, dot)) + "_" + upper(name.substr(dot + 1));
            if (const auto value = environment(var)) {
                setter(s, trim(*value), var);
            }
        }
        if (const auto password = environment("VERITY_DB_PASSWORD")) {
            s.database.password = *password;
        }
        // Docker/Compose secrets: the password in a file; one trailing newline is not part of it.
        if (const auto file = environment("VERITY_DB_PASSWORD_FILE")) {
            std::ifstream secret(*file, std::ios::binary);
            if (!secret) {
                throw std::runtime_error("VERITY_DB_PASSWORD_FILE: cannot read '" + *file + "'");
            }
            std::string password((std::istreambuf_iterator<char>(secret)), std::istreambuf_iterator<char>());
            if (!password.empty() && password.back() == '\n') {
                password.pop_back();
            }
            if (!password.empty() && password.back() == '\r') {
                password.pop_back();
            }
            s.database.password = password;
        }
    }
    return s;
}

void ValidateSettings(const Settings& s)
{
    security::ValidatePolicy(s.passwords);
    const net::ListenSettings& n = s.network;
    if (!n.tcpEnabled && !n.wsEnabled) {
        throw std::runtime_error("[network] tcp_enabled and ws_enabled are both off: nothing to listen on");
    }
    if (n.tcpEnabled && n.tcpPort && n.forbiddenPorts.count(*n.tcpPort) != 0) {
        throw std::runtime_error("[network] tcp_port " + std::to_string(*n.tcpPort) + " is in forbid_ports");
    }
    if (n.wsEnabled && n.forbiddenPorts.count(n.wsPort) != 0) {
        throw std::runtime_error("[network] ws_port " + std::to_string(n.wsPort) + " is in forbid_ports");
    }
    if (n.tcpEnabled && n.wsEnabled && n.tcpPort && clash(n, *n.tcpPort)) {
        throw std::runtime_error("[network] tcp_port and ws_port are both " + std::to_string(n.wsPort) +
                                 " on overlapping addresses");
    }
    for (const auto& [key, protocol] :
         {std::pair{"tcp_proxy_protocol", n.tcpProxyProtocol}, std::pair{"ws_proxy_protocol", n.wsProxyProtocol}}) {
        if (protocol != net::ProxyProtocol::Off && n.trustedProxies.empty()) {
            throw std::runtime_error(std::string("[network] ") + key +
                                     " needs trusted_proxies: only a listed proxy's PROXY header is read");
        }
    }
    if (n.wssEnabled) {
        if (!n.wsEnabled) {
            throw std::runtime_error("[network] wss_enabled = on needs ws_enabled = on");
        }
        if (!net::TlsAvailable()) {
            throw std::runtime_error("[network] wss_enabled = on, but this build has no TLS (VERITY_WITH_TLS)");
        }
        for (const auto& [key, file] : {std::pair{"cert_file", n.certFile}, std::pair{"key_file", n.keyFile}}) {
            if (file.empty()) {
                throw std::runtime_error(std::string("[network] wss_enabled = on needs ") + key);
            }
            if (!std::filesystem::is_regular_file(file)) {
                throw std::runtime_error(std::string("[network] ") + key + " '" + file + "' does not exist");
            }
        }
    }
    sln::Validate(s.sln);
    if (s.sln.enabled && !n.tcpEnabled) {
        throw std::runtime_error("[sln] enabled = on needs [network] tcp_enabled = on: the SLN connects over TCP");
    }
    if (s.sln.enabled && !s.sln.caFile.empty() && !std::filesystem::is_regular_file(s.sln.caFile)) {
        throw std::runtime_error("[sln] ca_file '" + s.sln.caFile + "' does not exist");
    }
    if (s.database.backend == "mysql") {
#if !defined(VERITY_WITH_MYSQL)
        throw std::runtime_error("[database] backend = mysql, but this build has no MySQL backend (VERITY_WITH_MYSQL)");
#endif
    } else if (!std::filesystem::is_regular_file(s.database.sqlitePath)) {
        throw std::runtime_error("[database] sqlite_path '" + s.database.sqlitePath +
                                 "' does not exist (create it with: verity-dbtool init " + s.database.sqlitePath + ")");
    }
}

std::string DescribeDatabase(const db::Config& c)
{
    if (c.backend == "mysql") {
        return "mysql " + (c.user.empty() ? std::string() : c.user + "@") + c.host + ":" + std::to_string(c.port) +
               "/" + c.database;
    }
    return "sqlite " + c.sqlitePath;
}

} // namespace verity::app
