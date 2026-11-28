// verity-flow account: the account flow of a live server (create, wrong password, login, password change, login
// again), recording what the server answered and what it stored, as JSON.
//
//   verity-flow account --exe <verity-server> --root <server folder> --dbtool <verity-dbtool>
//       [--mode legacy|argon2id|upgrade] [--setup-legacy-hash] [--golden FILE] [--write-golden FILE]
//
// Modes:
//   legacy     the original's storage. With --golden: every reply and every stored byte equals the recording
//              (tests/server/golden/account_flow_legacy.json); --setup-legacy-hash runs it on a database that has the
//              password_hash column, which must change nothing.
//   argon2id   [security] password_hash = argon2id. With --golden (the legacy recording): every reply is the same,
//              and the stored account holds an Argon2id hash and an empty legacy value instead.
//   upgrade    an account made by a legacy server logs in to an argon2id server (upgrade_on_login = on): after the
//              login it holds a hash and no legacy value, and its password still works.
//
// Each run uses a new SQLite database in <root>/data (made with verity-dbtool init, removed afterwards), listeners on
// 127.0.0.1 only, on proved-free high ports (FreePort), the server at below-normal priority (Server.h). --golden
// compares the run with a recorded one: the legacy path must stay byte-identical (SEMANTICS.md S-PWHASH). Expected
// bytes are derived from the original code paths, not yet trace-confirmed. Exit 0, or 1 when the result differs from
// the expected one.
#pragma once

#include "EoClient.h"
#include "Flow.h"
#include "Server.h"

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace verity::flows::account {

inline constexpr int LOGIN_LOGGED_IN = 5; // LoginReply_LoggedIn

// The other flows' account steps (dbtool, resume, sql, v03, walk, the fuzzer).

// {"code": the reply's first number, "tail": its last two bytes}.
Json ReplyCode(std::string_view data);
// An account check, then (when the name is free) the create, after the create cooldown.
Json Create(Session& s, std::string_view name, std::string_view password);
// `untilGone`: asked again while the server says LoggedIn, as it does until it has removed the account's last
// connection.
Json Login(Session& s, std::string_view name, std::string_view password, bool untilGone = false);
Json Change(Session& s, std::string_view name, std::string_view oldPassword, std::string_view newPassword);
// The database queue drops a query of the same type from the same player until 25 ms after the last one ended
// (mySQLbuffer::EnqueueTask, MySQLthread's Sleep(25)): the tools that replay packets as captured space them so.
void Settle();

// What the account `name` holds in the SQLite file `db`: whether it exists, its legacy password's bytes in hex, and
// the scheme of its password_hash (never the hash) when it has one.
Json Stored(const std::filesystem::path& db, const std::string& name);

// A server on 127.0.0.1 with its two listeners on free ports, on data/<dbName>; `scheme` "legacy" leaves the hash
// setting as it is; `extra`: more VERITY_* settings. Throws FlowError with its log when it does not start.
struct Started {
    std::unique_ptr<Server> server;
    int tcp = 0;
    int ws = 0;
};
Started Start(const std::filesystem::path& exe, const std::filesystem::path& root, const std::string& dbName,
              const std::string& scheme, const std::map<std::string, std::string>& extra = {});

int AccountFlow(const std::vector<std::string>& args);
std::string AccountUsage();

} // namespace verity::flows::account
