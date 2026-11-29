#include "AccountFlow.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/Text.h"

#include <cstdio>
#include <stdexcept>
#include <system_error>

namespace verity::flows::account {

namespace fs = std::filesystem;

namespace {

void Print(const std::string& text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

long long Number(std::string_view data)
{
    return static_cast<long long>(tools::DecodeEoNumber(data.substr(0, std::min<std::size_t>(data.size(), 2))));
}

struct Options {
    fs::path exe;
    fs::path root;
    fs::path dbtool;
    std::string mode;
    bool setupLegacyHash = false;
};

// A new database data/account_flow_<mode>.sqlite in the server folder (with the password_hash column when
// `withColumn`): its name under data/ and its path.
std::pair<std::string, fs::path> NewDatabase(const Options& o, const std::string& mode, bool withColumn)
{
    const std::string name = "account_flow_" + mode + ".sqlite";
    const fs::path db = o.root / "data" / name;
    Remove(db);
    Dbtool(o.dbtool, {"init", Utf8(db)});
    if (withColumn) {
        Dbtool(o.dbtool, {"upgrade-schema", Utf8(db)});
    }
    return {name, db};
}

Json RunUpgrade(const Options& o)
{
    const auto [dbName, db] = NewDatabase(o, "upgrade", true);
    Json result = Object({{"mode", Json::String("upgrade")}});
    Finally(
        [&] {
            {
                Started started = Start(o.exe, o.root, dbName, "legacy");
                Finally(
                    [&] {
                        Session s = Session::Tcp("127.0.0.1", started.tcp);
                        s.Init();
                        result.set("create_legacy", Create(s, "tester1", "secret12"));
                        s.Close();
                    },
                    [&] { result.set("exit_legacy", Json::Integer(started.server->Stop())); });
            }
            result.set("stored_legacy", Stored(db, "tester1"));
            Started started = Start(o.exe, o.root, dbName, "argon2id");
            Finally(
                [&] {
                    Session s = Session::Tcp("127.0.0.1", started.tcp);
                    s.Init();
                    result.set("login_wrong", Login(s, "tester1", "wrong12"));
                    result.set("login_ok", Login(s, "tester1", "secret12"));
                    s.Close();
                    result.set("stored_after_login", Stored(db, "tester1"));
                    Session again = Session::Tcp("127.0.0.1", started.tcp);
                    again.Init();
                    // wrong first: a logged-in session; asked again until the first session's player is gone
                    result.set("login_wrong_again", Login(again, "tester1", "other99", true));
                    result.set("login_again", Login(again, "tester1", "secret12")); // takes no second login
                    again.Close();
                },
                [&] { result.set("exit_argon2id", Json::Integer(started.server->Stop())); });
        },
        [&] { Remove(db); });
    return result;
}

Json UpgradeExpected()
{
    auto code = [](int c) { return Object({{"code", Json::Integer(c)}}); };
    return Object({
        {"mode", Json::String("upgrade")},
        {"create_legacy", Object({{"check", Object({{"tail", Json::String("OK")}})},
                                  {"create", Object({{"code", Json::Integer(3)}, {"tail", Json::String("GO")}})}})},
        {"exit_legacy", Json::Integer(0)},
        {"stored_legacy", Object({{"exists", Json::Bool(true)}, {"password_hex", Json::String("39ddc075a7a05eb5")}})},
        {"login_wrong", code(2)},
        {"login_ok", code(3)},
        {"stored_after_login", Object({{"exists", Json::Bool(true)},
                                       {"password_hex", Json::String("")},
                                       {"password_hash", Json::String("argon2id")}})},
        {"login_again", code(3)},
        {"login_wrong_again", code(2)},
        {"exit_argon2id", Json::Integer(0)},
    });
}

// The legacy recording with the storage argon2id is designed to have: the same replies, a hash, no legacy value.
Json Argon2idExpected(Json golden)
{
    golden.set("mode", Json::String("argon2id"));
    for (const char* key : {"stored_after_create", "stored_after_change"}) {
        golden.set(key, Object({{"exists", Json::Bool(true)},
                                {"password_hex", Json::String("")},
                                {"password_hash", Json::String("argon2id")}}));
    }
    return golden;
}

Json RunMode(const Options& o, const std::string& mode)
{
    const auto [dbName, db] = NewDatabase(o, mode, mode != "legacy" || o.setupLegacyHash);
    Started started = Start(o.exe, o.root, dbName, mode);
    Json result = Object({{"mode", Json::String(mode)}});
    Finally(
        [&] {
            Session s = Session::Tcp("127.0.0.1", started.tcp);
            s.Init();
            result.set("create", Create(s, "tester1", "secret12"));
            result.set("create_again", Create(s, "tester1", "other"));
            s.Close();
            Sleep(Seconds(1.0));
            result.set("stored_after_create", Stored(db, "tester1"));

            Session w = Session::WebSocket("127.0.0.1", started.ws);
            w.Init();
            result.set("login_unknown", Login(w, "nobody1", "secret12"));
            result.set("login_wrong", Login(w, "tester1", "wrong12"));
            result.set("login_ok", Login(w, "tester1", "secret12"));
            result.set("change_wrong_old", Change(w, "tester1", "nope", "newpass9"));
            result.set("change_ok", Change(w, "tester1", "secret12", "newpass9"));
            w.Close();
            Sleep(Seconds(1.0));
            result.set("stored_after_change", Stored(db, "tester1"));

            Session t = Session::Tcp("127.0.0.1", started.tcp);
            t.Init();
            result.set("login_old_after_change", Login(t, "tester1", "secret12"));
            result.set("login_new_after_change", Login(t, "tester1", "newpass9"));
            t.Close();
        },
        [&] {
            result.set("exit", Json::Integer(started.server->Stop()));
            Remove(db);
        });
    return result;
}

} // namespace

Json ReplyCode(std::string_view data)
{
    return Object({{"code", Json::Integer(Number(data))},
                   {"tail", Json::String(Latin1(data.substr(data.size() >= 2 ? data.size() - 2 : 0)))}});
}

Json Create(Session& s, std::string_view name, std::string_view password)
{
    const std::string check = s.Request(OP_ACCOUNT, AC_REQUEST, name);
    if (check.size() >= 2 && check.compare(check.size() - 2, 2, "NO") == 0) {
        return Object({{"check", ReplyCode(check)}});
    }
    const std::string form =
        tools::EncodeEoNumber(static_cast<std::uint64_t>(Number(check)), 2) + static_cast<char>(kBreak) +
        Fields({name, password, "Real Name", "Location", "mail@example.com", "serialc", "serialh"});
    // account_create_cooldown is 6 after the request and must be down to 4 when the create's query returns, or the
    // original drops the create without a word (Packets.cpp, DbQueryType_AccountCreate): the create waits it out
    // (kCreateCooldown), and is sent again only after a long silence (Session::Request). A copy that comes after the
    // account is made would drop the connection: its query finds the account (RecordCount > 0).
    Sleep(kCreateCooldown);
    RequestOptions options;
    options.reply = std::pair{OP_ACCOUNT, AC_RESULT};
    return Object({{"check", Object({{"tail", Json::String("OK")}})},
                   {"create", ReplyCode(s.Request(OP_ACCOUNT, AC_NEW, form, options))}});
}

void Settle()
{
    Sleep(Seconds(0.3));
}

Json Login(Session& s, std::string_view name, std::string_view password, bool untilGone)
{
    RequestOptions options;
    if (untilGone) {
        options.againOn = {tools::EncodeEoNumber(LOGIN_LOGGED_IN, 2)};
    }
    const std::string data = s.Request(OP_LOGIN, AC_REQUEST, Fields({name, password}), options);
    return Object({{"code", Json::Integer(Number(data))}});
}

Json Change(Session& s, std::string_view name, std::string_view oldPassword, std::string_view newPassword)
{
    return ReplyCode(s.Request(OP_ACCOUNT, AC_UPDATE, Fields({name, oldPassword, newPassword})));
}

Json Stored(const fs::path& db, const std::string& name)
{
    const std::vector<Row> rows = Query(db, "SELECT * FROM endl_accounts WHERE account = ?", {name});
    if (rows.empty()) {
        return Object({{"exists", Json::Bool(false)}});
    }
    const Row& row = rows.front();
    auto bytes = [&](const char* column) -> std::string {
        const Cell* cell = row.find(column);
        if (cell == nullptr) {
            return {};
        }
        switch (cell->type) {
        case Cell::Type::Text:
        case Cell::Type::Blob:
            return cell->bytes;
        case Cell::Type::Integer:
            return cell->integer == 0 ? std::string() : std::to_string(cell->integer);
        default:
            return {};
        }
    };
    const Cell* password = row.find("password");
    const bool isBytes = password == nullptr || password->type != Cell::Type::Integer;
    Json out = Object({{"exists", Json::Bool(true)},
                       {"password_hex", Json::String(isBytes ? Hex(bytes("password")) : bytes("password"))}});
    const std::string hash = bytes("password_hash");
    // an empty or missing column is the legacy layout: nothing is added, so the golden still compares
    if (!hash.empty()) {
        std::string scheme = "?";
        if (hash[0] == '$') {
            const std::size_t end = hash.find('$', 1);
            scheme = hash.substr(1, end == std::string::npos ? std::string::npos : end - 1);
        }
        out.set("password_hash", Json::String(Latin1(scheme))); // the scheme only, never the hash
    }
    return out;
}

Started Start(const fs::path& exe, const fs::path& root, const std::string& dbName, const std::string& scheme,
              const std::map<std::string, std::string>& extra)
{
    std::set<int> taken;
    Started started;
    started.tcp = FreePort(taken);
    started.ws = FreePort(taken);
    std::map<std::string, std::string> env{
        {"VERITY_NETWORK_TCP_BIND", "127.0.0.1"},
        {"VERITY_NETWORK_WS_BIND", "127.0.0.1"},
        {"VERITY_NETWORK_TCP_PORT", std::to_string(started.tcp)},
        {"VERITY_NETWORK_WS_PORT", std::to_string(started.ws)},
        {"VERITY_DATABASE_SQLITE_PATH", "data/" + dbName},
    };
    if (scheme != "legacy") {
        env["VERITY_SECURITY_PASSWORD_HASH"] = scheme;
    }
    for (const auto& [name, value] : extra) {
        env[name] = value;
    }
    started.server = std::make_unique<Server>(exe, root, env);
    if (!started.server->WaitForListening()) {
        started.server->Stop();
        std::string log;
        for (const std::string& line : started.server->log()) {
            log += "\n" + line;
        }
        throw FlowError("server did not start:" + log);
    }
    return started;
}

std::string AccountUsage()
{
    return "usage: verity-flow account --exe EXE --root ROOT --dbtool DBTOOL [--mode legacy|argon2id|upgrade]\n"
           "                           [--setup-legacy-hash] [--golden FILE] [--write-golden FILE]\n";
}

int AccountFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--root", "--dbtool", "--mode", "--golden", "--write-golden"},
                      {"--setup-legacy-hash"});
    if (a.help) {
        Print(AccountUsage());
        return 0;
    }
    const Options o{a.RequiredPath("--exe"), a.RequiredPath("--root"), a.RequiredPath("--dbtool"),
                    a.Value("--mode", "legacy"), a.Flag("--setup-legacy-hash")};
    const Json result = o.mode == "upgrade" ? RunUpgrade(o) : RunMode(o, o.mode);
    const std::string text = ResultText(result);
    Print(text + "\n");
    if (const auto out = a.Path("--write-golden")) {
        tools::WriteFile(*out, text + "\n");
    }
    std::optional<Json> expected;
    if (o.mode == "upgrade") {
        expected = UpgradeExpected();
    } else if (const auto golden = a.Path("--golden")) {
        expected = tools::ParseJson(tools::ReadFile(*golden), tools::JsonReading::Lenient());
        if (o.mode == "argon2id") {
            expected = Argon2idExpected(*expected);
        }
    }
    if (expected) {
        const bool same = SameResult(*expected, result);
        Print(o.mode + ": " + (same ? "identical to the expected result" : "DIFFERENT from the expected result") +
              "\n");
        return same ? 0 : 1;
    }
    return 0;
}

} // namespace verity::flows::account
