// config/verity.ini: the operator settings the port adds (docs/server/CONFIG.md; every key, commented, in
// server/config/verity.example.ini). The original's own files (config/server.ini, the data files) are read by the
// original code, unchanged; server.ini's MySQL keys stay read-but-unused, as in the original.
//
// Every key is optional; a missing file gives the defaults. Any key can be overridden from the environment as
// VERITY_<SECTION>_<KEY> (VERITY_NETWORK_WS_PORT=8080), and the MySQL password also as VERITY_DB_PASSWORD, so it need
// not be stored in a file. The environment wins over the file.
//
//   [server]   licence, tick_ms, log_level, refused_step_refresh, activity_log, view_edge_updates
//   [network]  tcp_enabled, tcp_bind, tcp_port, ws_enabled, ws_bind, ws_port, ws_path, wss_enabled, cert_file,
//              key_file, forbid_ports, trusted_proxies, tcp_proxy_protocol, ws_proxy_protocol, resume,
//              resume_window_s
//   [database] backend, sqlite_path, mysql_host, mysql_port, mysql_database, mysql_user, mysql_password
//   [security] password_hash, memory_kib, iterations, parallelism, upgrade_on_login
//   [game]     clients, ignore_warp_levels, count_levelup_kills, restore_hp_on_respawn, drop_stale_trades,
//              action_timer_counts_date, guild_create_all_members, npc_talk_scale, npc_talk_map_gap_ms,
//              npc_talk_same_npc_gap_ms, npc_talk_rate_override
//   [v03]      account_reply_timeout_s, skins, hair_styles, name_max_length, barber_price_per_level,
//              captcha_kills, captcha_reward_exp, boss_bars, item_lookup, hotswap (0.3 connections only)
//   [sln]      enabled, url, host, port, name, site, clienturl, zone, period, uptime, discord, facebook, twitter,
//              youtube, bot_accounts, ca_file (ADAPTATIONS.md A-SLN)
#pragma once

#include "db/Database.h"
#include "net/Endpoint.h"
#include "npctalk/NpcTalk.h"
#include "resume/Resume.h"
#include "security/Password.h"
#include "sln/Sln.h"
#include "versions/Versions.h"

#include <functional>
#include <optional>
#include <string>

namespace verity::app {

struct Settings {
    bool licence = false;   // off: no licence needed (the author's decision); on: the original check
    double tickMs = 15.625; // the game timer's period: 64 Hz, as the original ran on Windows (S-TIMER)
    bool debugLog = false;  // log_level = debug: also the port's debug lines (proxied client addresses)
    // activity_log: a console line per connection and session event (ADAPTATIONS.md A-ACTIVITY)
    bool activityLog = false;
    // refused_step_refresh: a step refused onto an npc's tile gets a refresh (ADAPTATIONS.md A-STEPSYNC)
    bool refusedStepRefresh = true;
    // view_edge_updates: a step out of a client's view, and the kill of an npc it shows, reach that client
    // (ADAPTATIONS.md A-VIEWEDGE)
    bool viewEdgeUpdates = false;
    net::ListenSettings network;
    resume::Settings resume; // [network] resume, resume_window_s (ADAPTATIONS.md A-RESUME)
    db::Config database;
    security::PasswordPolicy passwords;
    versions::ClientSet clients; // [game] clients (ADAPTATIONS.md A-VERSIONS); default 0.0.28 alone
    // [game] ignore_warp_levels: every warp of every map without its level (ADAPTATIONS.md A-WARPLEVELS); off: the
    // original's levels
    bool ignoreWarpLevels = false;
    // [game] count_levelup_kills: the kill that levels its killer up also counts toward a quest's KilledNpcs
    // (ADAPTATIONS.md A-LEVELUPKILL); off: the original's, that kill never counts
    bool countLevelUpKills = false;
    // [game] restore_hp_on_respawn: a player who dies respawns with their max hp (ADAPTATIONS.md A-RESPAWNHP); off:
    // the original's, they respawn with 0 hp, saved as 0 until the minute's recovery
    bool restoreHpOnRespawn = false;
    // [game] drop_stale_trades: a trade add, remove or agree after its trade is over is dropped and the trade closed
    // on the sender's side (ADAPTATIONS.md A-TRADESTALE); off: the original's, the server closes the connection
    bool dropStaleTrades = false;
    // [game] action_timer_counts_date: the gap since a player's last action counts the date (ADAPTATIONS.md
    // A-ACTIONDATE); off: the original's, the times of day alone, so a day later at an earlier time the actions wait
    bool actionTimerCountsDate = false;
    // [game] guild_create_all_members: every player who agreed to a new guild, still in the game and without a
    // guild, is a member once it is made (ADAPTATIONS.md A-GUILDCREATE); off: the original's, only the first of them
    bool guildCreateAllMembers = false;
    // [game] npc_talk_scale, npc_talk_map_gap_ms, npc_talk_same_npc_gap_ms, npc_talk_rate_override: the npcs' ambient
    // lines thinned (ADAPTATIONS.md A-NPCTALK); the defaults are the original's rolls
    npctalk::Settings npcTalk;
    versions::V03Settings v03; // [v03]: the 0.3 connections' settings
    sln::Settings sln;         // [sln]: the Server Link Network check-in (ADAPTATIONS.md A-SLN); off by default
};

using Environment = std::function<std::optional<std::string>(const std::string& name)>;

// The process environment.
std::optional<std::string> ProcessEnvironment(const std::string& name);

// Reads `path` (absent: defaults), then the environment overrides. Throws std::runtime_error with "file:line: ..."
// or "VERITY_...: ..." on a malformed value, an unknown section or an unknown key.
Settings LoadSettings(const std::string& path, const Environment& environment = ProcessEnvironment);

// Checks what can be checked before the server starts: a listener is enabled, no two listeners want the same port,
// no configured port is forbidden, wss has its files and this build has TLS, the database backend is built in, the
// Argon2id parameters are in range, [sln] can check in (https, TCP listener on).
// Throws std::runtime_error with a message naming the setting.
void ValidateSettings(const Settings& settings);

// One line for the log and the console: "sqlite ./data/endless_db.sqlite" or "mysql user@host:3306/endless_db".
// Never contains the password.
std::string DescribeDatabase(const db::Config& config);

} // namespace verity::app
