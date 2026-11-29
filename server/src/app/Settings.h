// config/verity.ini: the operator settings the port adds (docs/server/CONFIG.md; every key, commented, in
// server/config/verity.example.ini). The original's own files (config/server.ini, the data files) are read by the
// original code, unchanged; server.ini's MySQL keys stay read-but-unused, as in the original.
//
// Every key is optional; a missing file gives the defaults. Any key can be overridden from the environment as
// VERITY_<SECTION>_<KEY> (VERITY_NETWORK_WS_PORT=8080), and the MySQL password also as VERITY_DB_PASSWORD, so it need
// not be stored in a file. The environment wins over the file.
//
//   [server]   licence, tick_ms, log_level, refused_step_refresh
//   [network]  tcp_enabled, tcp_bind, tcp_port, ws_enabled, ws_bind, ws_port, ws_path, wss_enabled, cert_file,
//              key_file, forbid_ports, trusted_proxies, tcp_proxy_protocol, ws_proxy_protocol, resume,
//              resume_window_s
//   [database] backend, sqlite_path, mysql_host, mysql_port, mysql_database, mysql_user, mysql_password
//   [security] password_hash, memory_kib, iterations, parallelism, upgrade_on_login
//   [game]     clients
//   [v03]      account_reply_timeout_s, skins, hair_styles, name_max_length, barber_price_per_level,
//              captcha_kills, captcha_reward_exp, boss_bars, item_lookup, hotswap (0.3 connections only)
#pragma once

#include "db/Database.h"
#include "net/Endpoint.h"
#include "resume/Resume.h"
#include "security/Password.h"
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
    net::ListenSettings network;
    resume::Settings resume; // [network] resume, resume_window_s (ADAPTATIONS.md A-RESUME)
    db::Config database;
    security::PasswordPolicy passwords;
    versions::ClientSet clients; // [game] clients (ADAPTATIONS.md A-VERSIONS); default 0.0.28 alone
    versions::V03Settings v03;   // [v03]: the 0.3 connections' settings
};

using Environment = std::function<std::optional<std::string>(const std::string& name)>;

// The process environment.
std::optional<std::string> ProcessEnvironment(const std::string& name);

// Reads `path` (absent: defaults), then the environment overrides. Throws std::runtime_error with "file:line: ..."
// or "VERITY_...: ..." on a malformed value, an unknown section or an unknown key.
Settings LoadSettings(const std::string& path, const Environment& environment = ProcessEnvironment);

// Checks what can be checked before the server starts: a listener is enabled, no two listeners want the same port,
// no configured port is forbidden, wss has its files and this build has TLS, the database backend is built in, the
// Argon2id parameters are in range.
// Throws std::runtime_error with a message naming the setting.
void ValidateSettings(const Settings& settings);

// One line for the log and the console: "sqlite ./data/endless_db.sqlite" or "mysql user@host:3306/endless_db".
// Never contains the password.
std::string DescribeDatabase(const db::Config& config);

} // namespace verity::app
