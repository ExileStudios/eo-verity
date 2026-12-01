#include "tools/import/Command.h"

#include "app/Settings.h"
#include "db/Database.h"
#include "db/ImportTables.h"
#include "db/PasswordStore.h"
#include "security/ImportedPassword.h"
#include "security/Password.h"
#include "tools/Setup.h"
#include "tools/import/Boards.h"
#include "tools/import/Eoserv.h"
#include "tools/import/Load.h"
#include "tools/import/Report.h"
#include "tools/import/Source.h"
#include "verity/tools/Config.h"
#include "verity/tools/OwnerOnlyFile.h"
#include "verity/tools/Terminal.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <istream>
#include <iterator>
#include <map>
#include <optional>
#include <ostream>
#include <random>
#include <set>
#include <sstream>

namespace verity::import {

namespace fs = std::filesystem;

namespace {

const char* const kUsage =
    "usage: verity-dbtool import-eoserv --from sqlite:PATH|dump:PATH|csv:DIR\n"
    "                                   (--source-dir DIR | --salt-file FILE) (--to DB.sqlite | --config FILE)\n"
    "                                   [--source eoserv|etheos|reoserv] [--world-map FILE]\n"
    "                                   [--check | --dry-run] [--report json]\n"
    "                                   [--report-file FILE] [--backup FILE] [--replace | --merge] [--resume]\n"
    "                                   [--accept-loss | --accept-loss-file FILE] [--boards-to FILE]\n"
    "       --config: a [database] backend = mysql target is loaded in batches; --resume finishes a load\n"
    "       that stopped. A REOSERV source needs neither --source-dir nor --salt-file. --merge adds the\n"
    "       source to a target that has rows, refusing any name the target has already. csv:DIR is a\n"
    "       folder of TABLE.csv files with header rows, as an etheos SQL Server database is exported.\n"
    "       --boards-to writes a REOSERV source's boards as the original's pub/dbb001.ebf to FILE, which\n"
    "       must not hold posts already\n";

// How a dump: source is made (EOSERV_IMPORT.md 8.2): the SET NAMES header says how its text is encoded, and
// --hex-blob writes binary values as the 0x literals the reader takes.
const char* const kDumpCommand =
    "mysqldump --single-transaction --default-character-set=utf8mb4 --hex-blob --no-tablespaces DBNAME > DUMP.sql";

std::string utcStamp()
{
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y%m%dT%H%M%SZ", &tm);
    return buf;
}

// A file name as an SQL literal. The connection takes MySQL's text (backslash escapes; db/MysqlDialect.h), so a Windows
// path is escaped as MySQL would escape it.
std::string sqlPath(const std::string& path)
{
    return db::MysqlLiteral(path, db::FieldKind::Text);
}

bool yes(const std::string& value)
{
    const std::string v = tools::Lower(value);
    return v == "yes" || v == "true" || v == "on" || v == "1" || v == "enabled";
}

// The report written where it was asked for, then the exit code.
int finish(Report& report, int code, bool json, const std::string& reportFile, const Context& context)
{
    report.exitCode = code;
    const std::string text = report.json();
    if (!reportFile.empty()) {
        // Account and character names are in it: the current user's alone (0600; on Windows an owner-only DACL)
        try {
            tools::WriteOwnerOnlyFile(reportFile, text, false);
        } catch (const std::exception& e) {
            *context.err << "verity-dbtool import-eoserv: the report file: " << e.what() << "\n";
        }
    }
    if (json) {
        *context.out << text;
        *context.err << report.summary();
    } else {
        *context.out << report.summary();
    }
    return code;
}

std::size_t rowsIn(db::Connection& c, const char* table)
{
    const auto r = c.query(std::string("SELECT COUNT(*) FROM ") + table);
    return r->rows.empty() ? 0 : static_cast<std::size_t>(std::stoll(r->rows[0][0].value_or("0")));
}

// A recent log in the server folder: a sign that a server may be running on this database (there is no lock file;
// OPERATING.md: stop the server before an import).
std::string recentLog(const fs::path& serverFolder)
{
    std::error_code ec;
    const fs::path logs = serverFolder / "logs";
    if (!fs::is_directory(logs, ec)) {
        return "";
    }
    const auto now = fs::file_time_type::clock::now();
    for (const auto& entry : fs::directory_iterator(logs, ec)) {
        const auto when = entry.last_write_time(ec);
        if (!ec && now - when < std::chrono::minutes(10)) {
            return tools::PathToUtf8(entry.path());
        }
    }
    return "";
}

// A MariaDB load's staging file: beside the backup (backups/ when --backup is not given), named for the import's
// fingerprint, so a --resume of the same import finds it.
fs::path stagingFile(const std::string& backup, const std::string& fingerprint)
{
    const fs::path folder = backup.empty() ? fs::absolute("backups") : fs::absolute(backup).parent_path();
    return folder / ("import-" + fingerprint.substr(7, 16) + ".staging.sqlite");
}

// MariaDB (EOSERV_IMPORT.md 8.4): the converted rows into a SQLite staging file, then into the target in batches
// (Load.h). The staging file of an interrupted run is the same conversion (its name carries the fingerprint), so
// --resume takes it as it is; it is deleted once the load is done. `emptyFirst` deletes the target's rows and runs
// before a new run.
int loadMysql(db::Connection& target, const Converted& rows, const std::optional<db::ImportRun>& pending,
              bool emptyFirst, bool merge, const std::optional<db::MergeBase>& mergeBase, long long started,
              const fs::path& staging, const std::function<std::string()>& afterLoad, Report& report, bool json,
              const std::string& reportFile, const Context& context)
{
    const std::string hex = report.fingerprint.substr(7);
    std::error_code ignored;
    if (pending && merge && !fs::exists(staging)) {
        // its rows were moved past the target's as the target was then; made again now they would not be
        report.note = "the interrupted merge's staging file " + staging.string() +
                      " is gone: restore the target from the backup it made, then merge again";
        return finish(report, kExitTargetNotReady, json, reportFile, context);
    }
    try {
        if (!pending || !fs::exists(staging)) {
            fs::remove(staging, ignored);
            fs::create_directories(staging.parent_path());
            StageConverted(staging.string(), context.sqliteSchema, rows);
        }
        // every account the load writes may take an ident a resume token names (A-RESUME): none survives it
        db::ClearResumeTokens(target);
        db::ImportRun run;
        if (pending) {
            run = *pending;
        } else {
            if (emptyFirst) {
                for (const char* table : {"endl_accounts", "endl_characters", "endl_guilds", "endl_banlist",
                                          "endl_import_passwords", "endl_import_runs"}) {
                    target.exec(std::string("DELETE FROM ") + table);
                }
            }
            run.phase = LoadTables().front().phase;
            run.runId = db::BeginImportRun(target, report.sourceKind, hex, run.phase, started);
            if (mergeBase) {
                db::RecordMergeBase(target, run.runId, *mergeBase);
            }
        }
        LoadStaged(target, staging.string(), run, LoadOptions{}, static_cast<long long>(std::time(nullptr)));
    } catch (const std::exception& e) {
        for (auto& [table, count] : report.counts) {
            count.written = 0;
        }
        report.note =
            std::string("the load stopped: ") + e.what() +
            ". Run the same command again with --resume to finish it; the backup is " +
            (report.targetBackup.empty() ? std::string("the one the interrupted run took") : report.targetBackup);
        return finish(report, kExitRuntime, json, reportFile, context);
    }
    fs::remove(staging, ignored);
    if (const std::string failed = afterLoad(); !failed.empty()) {
        report.note = "imported, but " + failed;
        return finish(report, kExitRuntime, json, reportFile, context);
    }
    report.note = pending ? "imported (the interrupted load is finished)" : "imported";
    return finish(report, kExitDone, json, reportFile, context);
}

// What import-eoserv and verify-import are given about the source.
struct Inputs {
    std::string from;
    std::string requested; // --source, or ""
    std::string sourceDir;
    std::string saltFile;
    std::string worldMap;
    bool noSalt = false;
    bool merge = false;  // --merge: rows moved past the target's, so another import than without it (the fingerprint)
    bool boards = false; // --boards-to: a REOSERV source's board_posts are converted
};

// REOSERV's admin board (config/Config.toml, then config/Config.local.toml: [board] admin_board), as REOSERV's
// settings read it (src/settings.rs). `from` names the file it was read from; 5, REOSERV's default, when none has it.
long long reoservAdminBoard(const std::string& sourceDir, std::string& from)
{
    from.clear();
    if (sourceDir.empty()) {
        return 5;
    }
    const tools::TomlSettings settings = tools::ReadReoservSettings(sourceDir);
    const tools::TomlSetting* board = settings.find("board.admin_board");
    if (board == nullptr) {
        return 5;
    }
    if (board->kind != tools::TomlSetting::Kind::Integer) {
        throw std::runtime_error(board->file + ": [board] admin_board is not a whole number");
    }
    from = board->file + " [board]";
    return board->integer;
}

// The source read and recognised (1.1), and the options its conversion takes: the salt, SeoseCompat, the world map,
// and the fingerprint. -1 to go on; otherwise the exit code, after `stop` (the report) or `usage` said why.
int readInputs(const Inputs& in, const char* command, Report& report, Source& source, Options& options,
               const Context& context, const std::function<int(int)>& stop,
               const std::function<int(const std::string&)>& usage)
{
    try {
        source = ReadSource(in.from);
    } catch (const std::exception& e) {
        report.add(Issue{"source_unreadable", "", "", "", e.what(), {}});
        report.note = "the source cannot be read";
        return stop(kExitSourceUnknown);
    }
    report.sourceEngine = source.engine;
    if (source.engine == "dump") {
        // Without its character-set header a dump's text cannot be told apart: UTF-8 read as Windows-1252 would be
        // carried wrong without a word, so the import stops before it writes anything (EOSERV_IMPORT.md 8.2).
        const std::string& charset = source.dumpCharset;
        const bool known = charset == "utf8mb4" || charset == "utf8" || charset == "utf8mb3" || charset == "latin1";
        if (!known) {
            *context.err << "verity-dbtool " << command << ": " << source.path
                         << (charset.empty() ? " has no character-set header (SET NAMES)"
                                             : " was made over the " + charset + " character set")
                         << ", so its text cannot be read safely. Make the dump again with:\n"
                         << "  " << kDumpCommand << "\n";
            return kExitUsage;
        }
    }
    if (!DetectSchema(source, in.requested, report)) {
        return stop(kExitSourceUnknown);
    }
    if (in.noSalt && report.sourceKind != "reoserv") {
        return usage("give --source-dir (for the source's PasswordSalt) or --salt-file");
    }
    if (in.boards && report.sourceKind != "reoserv") {
        return usage("--boards-to: only a REOSERV database keeps message boards (EOSERV and etheos keep none)");
    }
    options.requestedKind = in.requested;
    options.now = static_cast<std::int64_t>(std::time(nullptr));
    std::string optionText = "kind=" + report.sourceKind + ";";
    try {
        if (!in.saltFile.empty()) {
            options.salt = tools::ReadFile(in.saltFile);
            while (!options.salt.empty() && (options.salt.back() == '\n' || options.salt.back() == '\r')) {
                options.salt.pop_back();
            }
        }
        if (!in.sourceDir.empty() && !fs::is_directory(in.sourceDir)) {
            return usage("--source-dir " + in.sourceDir + " is not a folder");
        }
        if (!in.sourceDir.empty() && report.sourceKind != "reoserv") {
            const tools::EoservConfig settings = tools::ReadEoservConfig(in.sourceDir);
            if (in.saltFile.empty()) {
                if (const std::string* salt = settings.get("PasswordSalt")) {
                    options.salt = *salt;
                } else {
                    // EOSERV's own default, which it hashed with too; but a server that set one elsewhere would leave
                    // every carried password unable to match
                    *context.err << "warning: " << in.sourceDir << "'s config has no PasswordSalt: EOSERV's default, "
                                 << options.salt
                                 << ", is used, as EOSERV used it (give --salt-file if it had another)\n";
                    report.add(
                        Issue{"defaulted",
                              "config",
                              "",
                              "PasswordSalt",
                              "the source's config has no PasswordSalt: EOSERV's default " + options.salt + " is used",
                              {}});
                }
            }
            const std::string* seose = settings.get("SeoseCompat");
            options.seoseCompat = seose != nullptr && yes(*seose);
        }
        if (in.boards) {
            options.boards = true;
            options.adminBoard = reoservAdminBoard(in.sourceDir, options.adminBoardFrom);
        }
        if (!in.worldMap.empty()) {
            options.world = ReadWorldMap(in.worldMap);
            optionText += "world=" + tools::ReadFile(in.worldMap) + ";";
        }
    } catch (const SourceError& e) {
        report.note = e.what();
        return stop(kExitSourceUnknown);
    } catch (const tools::ConfigError& e) {
        report.note = e.what(); // the source's own settings
        return stop(kExitSourceUnknown);
    } catch (const std::exception& e) {
        report.note = e.what();
        return stop(kExitRuntime);
    }
    optionText += "salt=" + options.salt + ";seose=" + (options.seoseCompat ? "1" : "0") + ";tool=" + context.version;
    if (in.merge) {
        optionText += ";merge=1";
    }
    report.fingerprint = Fingerprint(source, optionText);
    return -1;
}

// The target: --to's SQLite file, or --config's database and its [security] parameters. -1 to go on; otherwise the
// exit code, after `stop` (the report) said why.
int readTarget(const std::string& to, const std::string& config, Report& report, db::Config& database, Options& options,
               const Context& context, const std::function<int(int)>& stop)
{
    report.targetPasswordHash = "unknown";
    report.targetPasswordColumn = "unknown";
    if (!config.empty()) {
        try {
            const auto settings =
                app::LoadSettings(config, [&](const std::string& name) { return context.environment(name); });
            security::ValidatePolicy(settings.passwords);
            database = settings.database;
            options.policy = settings.passwords;
            report.targetPasswordHash = settings.passwords.scheme == security::Scheme::Argon2id ? "argon2id" : "legacy";
        } catch (const std::exception& e) {
            report.note = std::string("settings: ") + e.what();
            return stop(kExitUsage);
        }
    } else {
        database.sqlitePath = to;
    }
    options.policy.scheme = security::Scheme::Argon2id;
    const bool mysql = database.backend == "mysql";
    report.targetBackend = database.backend;
    report.targetPath = mysql ? database.database : database.sqlitePath;
    if (report.targetPasswordHash == "legacy") {
        report.note = "[security] password_hash is legacy: imported passwords need argon2id (CONFIG.md, Security)";
        return stop(kExitTargetNotReady);
    }
    return -1;
}

// --merge (EOSERV_IMPORT.md 14.2, D4): the source's rows go in after the target's. A name the target has already, an
// account's, a character's or a guild's tag or name, compared as the original compares them (case and trailing spaces
// ignored, SCHEMA.md), is a duplicate_name and nothing is written: the original keys its logins, its characters and
// its guilds by them, so two of one name cannot both be kept.
std::string nameKeyOf(const std::optional<std::string>& v)
{
    std::string s = tools::Lower(v.value_or(""));
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    return s;
}

const std::optional<std::string>* columnOf(const TargetRow& row, const std::string& column)
{
    for (const auto& [name, value] : row) {
        if (name == column) {
            return &value;
        }
    }
    return nullptr;
}

std::size_t mergeClashes(db::Connection& target, const Converted& rows, Report& report)
{
    std::size_t clashes = 0;
    auto check = [&](const char* table, const char* column, const std::vector<TargetRow>& converted,
                     const char* reportTable, const char* what) {
        std::set<std::string> taken;
        const auto names = target.query(std::string("SELECT ") + column + " FROM " + table);
        for (const auto& row : names->rows) {
            taken.insert(nameKeyOf(row[0]));
        }
        for (const TargetRow& row : converted) {
            const auto* value = columnOf(row, column);
            if (value != nullptr && taken.count(nameKeyOf(*value)) != 0) {
                report.add(
                    Issue{"duplicate_name", reportTable,
                          std::string(column) + "=" + tools::Cp1252ToUtf8(value->value_or("")), column,
                          std::string("the target has ") + what + " already, and --merge never makes two of one name"});
                ++clashes;
            }
        }
    };
    check("endl_accounts", "account", rows.accounts, "accounts", "an account of this name");
    check("endl_characters", "name", rows.characters, "characters", "a character of this name");
    check("endl_guilds", "tag", rows.guilds, "guilds", "a guild of this tag");
    check("endl_guilds", "name", rows.guilds, "guilds", "a guild of this name");
    return clashes;
}

long long highestIdent(db::Connection& target, const char* table)
{
    const auto r = target.query(std::string("SELECT MAX(ident) FROM ") + table);
    return r->rows.empty() ? 0 : std::stoll(r->rows[0][0].value_or("0"));
}

db::MergeBase mergeBaseOf(db::Connection& target)
{
    return db::MergeBase{highestIdent(target, "endl_accounts"), highestIdent(target, "endl_characters"),
                         highestIdent(target, "endl_guilds"), highestIdent(target, "endl_banlist")};
}

// Every ident of `rows` moved past `base`, and each account's characters and carried password with it. "" when done;
// otherwise why not, with nothing moved: an ident past the original's INT columns, which a MariaDB without strict
// mode would cut to its limit.
std::string moveIdents(Converted& rows, const db::MergeBase& base)
{
    constexpr long long kMaxIdent = 2147483647;
    std::string why;
    auto check = [&](const std::vector<TargetRow>& table, const char* column, long long by, const char* what) {
        for (const TargetRow& row : table) {
            for (const auto& [name, value] : row) {
                if (why.empty() && name == column && value && std::stoll(*value) > kMaxIdent - by) {
                    why = std::string("the merged ") + what + " would take idents past " + std::to_string(kMaxIdent) +
                          ", the original's INT column: nothing written";
                }
            }
        }
    };
    check(rows.accounts, "ident", base.accounts, "accounts");
    check(rows.characters, "ident", base.characters, "characters");
    check(rows.guilds, "ident", base.guilds, "guilds");
    check(rows.banlist, "ident", base.banlist, "bans");
    if (!why.empty()) {
        return why;
    }
    auto shift = [](std::vector<TargetRow>& table, const char* column, long long by) {
        for (TargetRow& row : table) {
            for (auto& [name, value] : row) {
                if (name == column && value) {
                    value = std::to_string(std::stoll(*value) + by);
                }
            }
        }
    };
    shift(rows.accounts, "ident", base.accounts);
    shift(rows.characters, "ident", base.characters);
    shift(rows.characters, "ident_account", base.accounts);
    shift(rows.guilds, "ident", base.guilds);
    shift(rows.banlist, "ident", base.banlist);
    for (ImportedPassword& password : rows.passwords) {
        password.ident += base.accounts;
    }
    return "";
}

} // namespace

std::unique_ptr<db::Connection> Context::connection(const db::Config& config) const
{
    return connect ? connect(config) : db::MakeConnection(config);
}

std::optional<std::string> Context::environment(const std::string& name) const
{
    return env ? env(name) : app::ProcessEnvironment(name);
}

namespace {

// A carriage return in a secret is nearly always a Windows line ending. verity-dbtool and verity-server drop one at
// the end of a _FILE, but MariaDB's image keeps it in MARIADB_ROOT_PASSWORD_FILE, so the two would disagree and the
// login would be refused without saying why. The value itself is never printed.
void warnOfCarriageReturn(const Context& context, const std::string& where, const std::string& raw,
                          const std::string& used)
{
    if (raw.find('\r') == std::string::npos || context.err == nullptr) {
        return;
    }
    *context.err << "warning: " << where << " holds a carriage return, most likely a Windows line ending. "
                 << (used.find('\r') == std::string::npos
                         ? "It is left out here, but MariaDB's own *_FILE settings keep it"
                         : "It is kept as part of the secret")
                 << ": save it with a plain newline ending, or none (docs/server/DOCKER.md)\n";
}

} // namespace

std::optional<std::string> Secret(const Context& context, const std::string& name)
{
    if (auto value = context.environment(name)) {
        warnOfCarriageReturn(context, name, *value, *value);
        return value;
    }
    const auto file = context.environment(name + "_FILE");
    if (!file || file->empty()) {
        return std::nullopt;
    }
    std::string value;
    try {
        value = tools::ReadFile(*file);
    } catch (const std::runtime_error&) {
        throw std::runtime_error(name + "_FILE: cannot read " + *file);
    }
    const std::string raw = value;
    if (!value.empty() && value.back() == '\n') {
        value.pop_back();
    }
    if (!value.empty() && value.back() == '\r') {
        value.pop_back();
    }
    warnOfCarriageReturn(context, name + "_FILE (" + *file + ")", raw, value);
    return value;
}

namespace {

// import-eoserv's command line, as given.
struct ImportArgs {
    std::string from;
    std::string requested; // --source, or ""
    std::string sourceDir;
    std::string saltFile;
    std::string to;
    std::string config;
    std::string worldMap;
    std::string backup;
    std::string reportFile;
    std::string acceptFile;
    std::string boardsTo;
    bool json = false;
    bool replace = false;
    bool merge = false;
    bool acceptLoss = false;
    bool resume = false;
};

// One run of import-eoserv, in the order EOSERV_IMPORT.md 8 gives: the arguments and the source, the target, the
// conversion, the losses, the backup, then the write. Each step gives an exit code to stop with, or nullopt to go on.
class EoservImport {
public:
    explicit EoservImport(const Context& context) : context_(context)
    {
        report_.version = context.version;
        report_.mode = "import";
    }

    int run(const std::vector<std::string>& args)
    {
        if (const std::optional<int> code = readArgs(args)) {
            return *code;
        }
        for (const auto step : {&EoservImport::readSource, &EoservImport::examineTarget, &EoservImport::checkBoardsTo,
                                &EoservImport::convert, &EoservImport::placeAfterTarget, &EoservImport::judgeLosses,
                                &EoservImport::takeBackup}) {
            if (const std::optional<int> code = (this->*step)()) {
                return *code;
            }
        }
        return write();
    }

private:
    int usage(const std::string& why) const
    {
        *context_.err << "verity-dbtool import-eoserv: " << why << "\n" << kUsage;
        return kExitUsage;
    }

    int stop(int code) { return finish(report_, code, args_.json, args_.reportFile, context_); }

    // `note`, nothing written: every count's written is 0
    int stopUnwritten(int code, const std::string& note)
    {
        for (auto& [table, count] : report_.counts) {
            count.written = 0;
        }
        report_.note = note;
        return stop(code);
    }

    std::optional<int> readArgs(const std::vector<std::string>& args)
    {
        ImportArgs& a = args_;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string& arg = args[i];
            auto value = [&](std::string& into) {
                if (i + 1 >= args.size()) {
                    throw std::invalid_argument(arg + " needs a value");
                }
                into = args[++i];
            };
            try {
                if (arg == "--from") {
                    value(a.from);
                } else if (arg == "--source") {
                    value(a.requested);
                    if (a.requested != "eoserv" && a.requested != "etheos" && a.requested != "reoserv") {
                        throw std::invalid_argument("--source is eoserv, etheos or reoserv");
                    }
                } else if (arg == "--source-dir") {
                    value(a.sourceDir);
                } else if (arg == "--salt-file") {
                    value(a.saltFile);
                } else if (arg == "--to") {
                    value(a.to);
                } else if (arg == "--config") {
                    value(a.config);
                } else if (arg == "--world-map") {
                    value(a.worldMap);
                } else if (arg == "--backup") {
                    value(a.backup);
                } else if (arg == "--report-file") {
                    value(a.reportFile);
                } else if (arg == "--report") {
                    std::string kind;
                    value(kind);
                    if (kind != "json") {
                        throw std::invalid_argument("--report takes json");
                    }
                    a.json = true;
                } else if (arg == "--check") {
                    report_.mode = report_.mode == "dry-run" ? "both" : "check";
                } else if (arg == "--dry-run") {
                    report_.mode = report_.mode == "check" ? "both" : "dry-run";
                } else if (arg == "--replace") {
                    a.replace = true;
                } else if (arg == "--merge") {
                    a.merge = true;
                } else if (arg == "--resume") {
                    a.resume = true;
                } else if (arg == "--accept-loss") {
                    a.acceptLoss = true;
                } else if (arg == "--accept-loss-file") {
                    value(a.acceptFile);
                } else if (arg == "--boards-to") {
                    value(a.boardsTo);
                } else {
                    throw std::invalid_argument("unknown argument " + arg);
                }
            } catch (const std::invalid_argument& e) {
                return usage(e.what());
            }
        }
        if (report_.mode == "both") {
            return usage("--check and --dry-run cannot both be given");
        }
        if (a.from.empty()) {
            return usage("--from is needed");
        }
        if (a.acceptLoss && !a.acceptFile.empty()) {
            return usage("--accept-loss and --accept-loss-file cannot both be given");
        }
        if (a.replace && a.merge) {
            return usage("--replace empties the target and --merge keeps its rows: give one of them");
        }
        if (!a.acceptFile.empty()) {
            try {
                accepted_ = ReadAcceptedLosses(tools::ReadFile(a.acceptFile), report_.tool);
            } catch (const std::exception& e) {
                return usage("--accept-loss-file " + a.acceptFile + ": " + e.what());
            }
        }
        if (a.to.empty() == a.config.empty()) {
            return usage("give the target with --to or --config (one of them)");
        }
        // EOSERV and etheos hash with their PasswordSalt, from their config; REOSERV has none (2.1). Without
        // --source, the source's kind says whether it is needed (readInputs).
        if (a.sourceDir.empty() && a.saltFile.empty() && (a.requested == "eoserv" || a.requested == "etheos")) {
            return usage("give --source-dir (for the source's PasswordSalt) or --salt-file");
        }
        return std::nullopt;
    }

    // The source, its options, and the target's settings
    std::optional<int> readSource()
    {
        const ImportArgs& a = args_;
        const bool noSalt = a.sourceDir.empty() && a.saltFile.empty();
        if (const int code = readInputs(
                {a.from, a.requested, a.sourceDir, a.saltFile, a.worldMap, noSalt, a.merge, !a.boardsTo.empty()},
                "import-eoserv", report_, source_, options_, context_, [this](int c) { return stop(c); },
                [this](const std::string& why) { return usage(why); });
            code >= 0) {
            return code;
        }
        if (const int code =
                readTarget(a.to, a.config, report_, database_, options_, context_, [this](int c) { return stop(c); });
            code >= 0) {
            return code;
        }
        mysql_ = database_.backend == "mysql";
        if (!mysql_ && !fs::is_regular_file(database_.sqlitePath)) {
            report_.note = database_.sqlitePath + " does not exist: make it with verity-dbtool setup --sqlite " +
                           database_.sqlitePath;
            return stop(kExitTargetNotReady);
        }
        if (a.resume && !mysql_) {
            return usage("--resume continues a MariaDB load; a SQLite import is one transaction, with nothing to "
                         "resume");
        }
        return std::nullopt;
    }

    // The target: ready for an import, with no interrupted load in the way, and no server on it
    std::optional<int> examineTarget()
    {
        const ImportArgs& a = args_;
        try {
            target_ = mysql_ ? context_.connection(database_) : db::MakeSqliteConnection(database_.sqlitePath);
            target_->open();
            if (mysql_ && !tools::HasDecode(*target_)) {
                report_.note = tools::kNoDecodeMessage;
                return stop(kExitTargetNotReady);
            }
            report_.targetPasswordColumn = db::HasPasswordHashColumn(*target_) ? "yes" : "missing";
            if (report_.targetPasswordColumn == "missing") {
                report_.note =
                    mysql_ ? "the target has no endl_accounts.password_hash: make the database with "
                             "verity-dbtool setup --mysql (or run verity-dbtool upgrade-schema)"
                           : "the target has no endl_accounts.password_hash: run verity-dbtool upgrade-schema first";
                return stop(kExitTargetNotReady);
            }
            if (mysql_ && !(db::HasImportPasswordsTable(*target_) && db::HasImportRunsTable(*target_))) {
                report_.note = "the target has no import tables: make the database with verity-dbtool setup --mysql, "
                               "which creates every table, so the server's user needs no CREATE right";
                return stop(kExitTargetNotReady);
            }
            const std::string hex = report_.fingerprint.substr(7);
            for (const auto& run : db::ImportRuns(*target_)) {
                if (run.phase != "done") {
                    pending_ = run;
                }
            }
            if (pending_ && !a.replace) {
                if (!a.resume) {
                    report_.note = "an interrupted load is waiting (run " + std::to_string(pending_->runId) + ", at " +
                                   pending_->phase + "): rerun with --resume to finish it, or --replace to start again";
                    return stop(kExitResume);
                }
                if (pending_->fingerprint != hex) {
                    report_.note = "the interrupted load (run " + std::to_string(pending_->runId) +
                                   ") came from another source or other options: --resume continues only the same "
                                   "import; give --replace to start again";
                    return stop(kExitTargetNotReady);
                }
            }
            if (pending_ && a.replace) {
                pending_.reset(); // started again from the start, after the backup; its run is deleted with the rows
            }
            resuming_ = a.resume && pending_;
            for (const char* table : {"endl_accounts", "endl_characters", "endl_guilds", "endl_banlist"}) {
                targetHasRows_ = targetHasRows_ || rowsIn(*target_, table) > 0;
            }
            if (targetHasRows_ && !resuming_) {
                for (const auto& run : db::ImportRuns(*target_)) {
                    if (run.fingerprint == hex && run.phase == "done") {
                        if (!a.boardsTo.empty()) {
                            report_.note = "the target holds this same import already, so --boards-to wrote "
                                           "nothing: give --replace to import it again with its boards";
                            return stop(kExitTargetNotReady);
                        }
                        report_.note = "the target holds this same import already: nothing to do";
                        return stop(kExitDone);
                    }
                }
                if (!a.replace && !a.merge) {
                    report_.note = "the target has rows: give --replace to back it up and empty it first, or --merge "
                                   "to add the source to them";
                    return stop(kExitTargetNotReady);
                }
            }
            if (targetHasRows_) {
                // The original marks a character online while it plays: a server is running on this database.
                const auto online = target_->query("SELECT COUNT(*) FROM endl_characters WHERE online <> 0");
                if (!online->rows.empty() && online->rows[0][0].value_or("0") != "0") {
                    report_.note = "characters are online in the target: stop the server first";
                    return stop(kExitTargetNotReady);
                }
            }
        } catch (const std::exception& e) {
            report_.note = std::string("the target: ") + e.what();
            return stop(kExitRuntime);
        }
        if (!mysql_) {
            fs::path folder = fs::absolute(database_.sqlitePath).parent_path();
            if (folder.filename() == "data") {
                folder = folder.parent_path();
            }
            if (const std::string log = recentLog(folder); !log.empty()) {
                *context_.err << "warning: " << log
                              << " changed in the last 10 minutes: stop the server before an import (it keeps no "
                                 "lock)\n";
            }
        }
        return std::nullopt;
    }

    // --boards-to (D4): never over a file with posts in it, nor into the folder of a server that runs, which would
    // write its own boards over it when it stops (Msgboardcontrol.cpp SaveBoards).
    std::optional<int> checkBoardsTo()
    {
        if (args_.boardsTo.empty()) {
            return std::nullopt;
        }
        const fs::path file = fs::absolute(args_.boardsTo);
        std::error_code ec;
        if (!fs::is_directory(file.parent_path(), ec)) {
            report_.note = "--boards-to: the folder " + file.parent_path().string() + " does not exist";
            return stop(kExitTargetNotReady);
        }
        if (fs::exists(file, ec) && !IsEmptyBoardsFile(tools::ReadFile(file))) {
            report_.note = "--boards-to: " + file.string() +
                           " holds boards already (its own posts, or a file the original did not write): the import "
                           "never writes over them. Move it away, or give another path";
            return stop(kExitTargetNotReady);
        }
        if (const std::string log = recentLog(file.parent_path().parent_path()); !log.empty()) {
            report_.note = "--boards-to: " + log +
                           " changed in the last 10 minutes: a server may run in that folder, and it writes its own "
                           "boards when it stops. Stop it, or give a path in a new folder";
            return stop(kExitTargetNotReady);
        }
        return std::nullopt;
    }

    // The conversion. A dry run's rows are never loaded, nor are a resume's when its staging file holds them already:
    // neither spends Argon2id's time on every account.
    std::optional<int> convert()
    {
        staging_ = stagingFile(args_.backup, report_.fingerprint);
        if (report_.mode == "check") {
            options_.passwordValues = PasswordValues::Counted;
        } else if (report_.mode == "dry-run" || (resuming_ && mysql_ && fs::exists(staging_))) {
            options_.passwordValues = PasswordValues::Placeholder;
        }
        try {
            rows_ = Convert(source_, options_, report_);
        } catch (const std::exception& e) {
            report_.note = std::string("the conversion: ") + e.what();
            return stop(kExitRuntime);
        }
        if (report_.countOf(Severity::Error) > 0) {
            return stopUnwritten(kExitSourceUnknown, "errors in the source: nothing written");
        }
        return std::nullopt;
    }

    // --merge: nothing of a name the target has, and every ident after the target's, which the run records for
    // verify-import --merge. An interrupted merge's staging file holds its rows as they were moved, so --resume takes
    // it as it is (loadMysql).
    std::optional<int> placeAfterTarget()
    {
        if (!args_.merge || resuming_) {
            return std::nullopt;
        }
        try {
            if (const std::size_t clashes = mergeClashes(*target_, rows_, report_); clashes > 0) {
                return stopUnwritten(kExitTargetNotReady,
                                     std::to_string(clashes) +
                                         " name(s) the target has already: nothing written. --merge refuses a name "
                                         "clash; rename them in the source (or the target) first");
            }
            mergeBase_ = mergeBaseOf(*target_);
            if (const std::string why = moveIdents(rows_, *mergeBase_); !why.empty()) {
                return stopUnwritten(kExitTargetNotReady, why);
            }
        } catch (const std::exception& e) {
            report_.note = std::string("the target: ") + e.what();
            return stop(kExitRuntime);
        }
        return std::nullopt;
    }

    // The losses, against --accept-loss or --accept-loss-file: --check and --dry-run end here, and an import with a
    // loss not accepted
    std::optional<int> judgeLosses()
    {
        const std::string& acceptFile = args_.acceptFile;
        bool acceptLoss = args_.acceptLoss;
        const bool losses = report_.countOf(Severity::Loss) > 0;
        if (losses && !acceptFile.empty()) {
            // every loss must be on the operator's list; then the list stands for --accept-loss. Each loss it covers
            // names the first entry that does (8.5, accepted_entry).
            report_.uncovered = tools::AcceptLosses(report_.issues, &accepted_);
            if (report_.uncovered.empty()) {
                acceptLoss = true;
                report_.acceptedBy = acceptFile;
            }
        } else if (losses && acceptLoss) {
            tools::AcceptLosses(report_.issues, nullptr);
        }
        const bool stopped = losses && !acceptLoss;
        if (report_.mode == "check") {
            report_.note = !losses   ? "checked: nothing written"
                           : stopped ? "checked: losses found (a dry run lists them the same way); nothing written"
                                     : "checked: losses found, all accepted; nothing written";
            if (stopped && !acceptFile.empty()) {
                report_.note = "checked: " + std::to_string(report_.uncovered.size()) + " loss(es) not in " +
                               acceptFile + "; nothing written";
            }
            return stop(stopped ? kExitLoss : kExitDone);
        }
        if (report_.mode == "dry-run") {
            if (const std::optional<int> failed = dryRun()) {
                return failed;
            }
            report_.note = stopped ? "nothing written (dry run). To import with these losses: add --accept-loss"
                                   : "nothing written (dry run)";
            if (stopped && !acceptFile.empty()) {
                report_.note = "nothing written (dry run): " + std::to_string(report_.uncovered.size()) +
                               " loss(es) not in " + acceptFile;
            }
            return stop(stopped ? kExitLoss : kExitDone);
        }
        if (stopped) {
            return stopUnwritten(kExitLoss,
                                 acceptFile.empty()
                                     ? "losses found: nothing written. Read them (a --dry-run lists them), then add "
                                       "--accept-loss"
                                     : "losses found: nothing written. " + std::to_string(report_.uncovered.size()) +
                                           " of them are not in " + acceptFile);
        }
        return std::nullopt;
    }

    // The whole conversion into a temporary database, then deleted: the rows must go in as the target takes them. Its
    // name draws from std::random_device: std::rand() is unseeded, so two dry runs started in the same second (two
    // operators, or the tests' processes) took the same file and the second failed.
    std::optional<int> dryRun()
    {
        std::random_device random;
        const fs::path temp =
            fs::temp_directory_path() /
            ("verity-import-" + utcStamp() + "-" + std::to_string(random()) + std::to_string(random()) + ".sqlite");
        try {
            StageConverted(temp.string(), context_.sqliteSchema, rows_);
            fs::remove(temp);
        } catch (const std::exception& e) {
            std::error_code ignored;
            fs::remove(temp, ignored);
            report_.note = std::string("the dry run's database: ") + e.what();
            return stop(kExitRuntime);
        }
        return std::nullopt;
    }

    // The backup, before the first write. A --resume takes none: the interrupted run's backup holds the target as it
    // was before the import, where one now would hold its half-loaded rows. Its --backup, given again, finds the
    // staging file.
    std::optional<int> takeBackup()
    {
        std::string& backup = args_.backup;
        if (resuming_) {
            if (!backup.empty() && fs::is_regular_file(backup)) {
                report_.targetBackup = backup;
            }
            return std::nullopt;
        }
        if (backup.empty()) {
            // a second import in the same second takes the next free name
            const std::string stamp = "import-" + utcStamp();
            const char* extension = mysql_ ? ".sql" : ".sqlite";
            backup = (fs::path("backups") / (stamp + extension)).string();
            for (int n = 2; fs::exists(backup); ++n) {
                backup = (fs::path("backups") / (stamp + "-" + std::to_string(n) + extension)).string();
            }
        }
        if (fs::exists(backup)) {
            return usage("the backup file " + backup + " exists already: give a new one with --backup");
        }
        try {
            fs::create_directories(fs::absolute(backup).parent_path());
            if (mysql_) {
                BackupMysql(*target_, backup);
            } else {
                tools::CreateOwnerOnlyFile(backup); // VACUUM INTO fills an empty file and keeps its access rules
                target_->exec("VACUUM INTO " + sqlPath(backup));
            }
            report_.targetBackup = backup;
        } catch (const std::exception& e) {
            report_.note = std::string("the backup: ") + e.what() + ": nothing written";
            return stop(kExitRuntime);
        }
        return std::nullopt;
    }

    // The write: the boards to FILE.partial first, then the target (MariaDB in batches, SQLite in one transaction),
    // then FILE.partial becomes FILE.
    int write()
    {
        const fs::path boardsFile = args_.boardsTo.empty() ? fs::path() : fs::absolute(args_.boardsTo);
        const fs::path boardsPartial = boardsFile.string() + ".partial";
        if (!args_.boardsTo.empty()) {
            // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
            std::ofstream out(boardsPartial, std::ios::binary | std::ios::trunc);
            out << BoardsFileBytes(rows_.boards);
            if (!out.flush()) {
                report_.note = "--boards-to: cannot write " + boardsPartial.string() + ": nothing written";
                return stop(kExitRuntime);
            }
        }
        auto boardsInPlace = [&]() -> std::string {
            if (args_.boardsTo.empty()) {
                return "";
            }
            std::error_code ec;
            fs::rename(boardsPartial, boardsFile, ec);
            return ec ? "the boards are in " + boardsPartial.string() + " (" + ec.message() + "): rename it to " +
                            boardsFile.string()
                      : std::string();
        };
        const auto started = static_cast<long long>(std::time(nullptr));
        // --replace empties the target even when it holds no rows: an interrupted run's record goes with them, so no
        // later import finds it waiting
        const bool emptyFirst = (targetHasRows_ || args_.replace) && !args_.merge;
        if (mysql_) {
            return loadMysql(*target_, rows_, pending_, emptyFirst, args_.merge, mergeBase_, started, staging_,
                             boardsInPlace, report_, args_.json, args_.reportFile, context_);
        }
        try {
            writeSqlite(emptyFirst, started);
        } catch (const std::exception& e) {
            std::error_code ignored;
            fs::remove(boardsPartial, ignored);
            return stopUnwritten(kExitRuntime, std::string("the import failed and was rolled back: ") + e.what() +
                                                   "; the backup is " + args_.backup);
        }
        if (const std::string failed = boardsInPlace(); !failed.empty()) {
            report_.note = "imported, but " + failed;
            return stop(kExitRuntime);
        }
        report_.note = args_.merge && targetHasRows_ ? "imported (merged after the target's rows)" : "imported";
        return stop(kExitDone);
    }

    // SQLite: one transaction, all or nothing; rolled back and rethrown on a failure
    void writeSqlite(bool emptyFirst, long long started)
    {
        try {
            db::CreateImportTables(*target_);
            target_->exec("BEGIN");
            if (emptyFirst) {
                for (const char* table : {"endl_accounts", "endl_characters", "endl_guilds", "endl_banlist",
                                          "endl_import_passwords", "endl_import_runs"}) {
                    target_->exec(std::string("DELETE FROM ") + table);
                }
            }
            db::ClearResumeTokens(*target_); // the accounts it writes may take an ident a token names (A-RESUME)
            WriteConverted(*target_, rows_);
            const long long run = db::RecordImportRun(*target_, report_.sourceKind, report_.fingerprint.substr(7),
                                                      started, static_cast<long long>(std::time(nullptr)));
            if (mergeBase_) {
                db::RecordMergeBase(*target_, run, *mergeBase_);
            }
            target_->exec("COMMIT");
        } catch (const std::exception&) {
            try {
                target_->exec("ROLLBACK");
            } catch (const std::exception&) { // NOLINT(bugprone-empty-catch): the first error is the one to report
            }
            throw;
        }
    }

    const Context& context_;
    Report report_;
    ImportArgs args_;
    std::vector<AcceptedLoss> accepted_;
    Source source_;
    Options options_;
    db::Config database_;
    bool mysql_ = false;
    std::unique_ptr<db::Connection> target_;
    std::optional<db::ImportRun> pending_; // a MariaDB load that did not finish
    bool resuming_ = false;                // --resume, and such a load is there to finish
    bool targetHasRows_ = false;
    fs::path staging_;
    Converted rows_;
    std::optional<db::MergeBase> mergeBase_;
};

} // namespace

bool AsksForHelp(const std::vector<std::string>& args)
{
    return std::any_of(args.begin(), args.end(), [](const std::string& a) { return a == "--help" || a == "-h"; });
}

int ImportEoserv(const std::vector<std::string>& args, const Context& context)
{
    if (AsksForHelp(args)) {
        *context.out << kUsage;
        return kExitDone;
    }
    return EoservImport(context).run(args);
}

namespace {

const char* const kVerifyUsage =
    "usage: verity-dbtool verify-import --from sqlite:PATH|dump:PATH|csv:DIR\n"
    "                                   (--source-dir DIR | --salt-file FILE) (--to DB.sqlite | --config FILE)\n"
    "                                   [--source eoserv|etheos|reoserv] [--world-map FILE] [--merge]\n"
    "       the same source, salt and world map the import was given. --merge checks an import-eoserv\n"
    "       --merge: only the rows it added, under the idents it recorded\n";

std::string shown(const std::optional<std::string>& v)
{
    return v ? "'" + *v + "'" : "NULL";
}

// A CHAR column gives its value back without the trailing spaces MySQL drops; both sides are read that way.
std::optional<std::string> comparable(std::optional<std::string> v)
{
    if (v) {
        while (!v->empty() && v->back() == ' ') {
            v->pop_back();
        }
    }
    return v;
}

// Every row of `table` by its key column, each as column -> value.
std::map<std::string, std::map<std::string, std::optional<std::string>>> rowsByKey(db::Connection& c, const char* table,
                                                                                   const char* key)
{
    std::map<std::string, std::map<std::string, std::optional<std::string>>> out;
    const auto r = c.query(std::string("SELECT * FROM ") + table);
    for (const auto& row : r->rows) {
        std::map<std::string, std::optional<std::string>> named;
        for (std::size_t i = 0; i < r->names.size(); ++i) {
            named[r->names[i]] = comparable(row[i]);
        }
        out[named[key].value_or("")] = std::move(named);
    }
    return out;
}

} // namespace

int VerifyImport(const std::vector<std::string>& args, const Context& context)
{
    Report report;
    report.version = context.version;
    report.mode = "verify";
    if (AsksForHelp(args)) {
        *context.out << kVerifyUsage;
        return kExitDone;
    }
    Inputs in;
    std::string to;
    std::string config;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto value = [&](std::string& into) {
            if (i + 1 >= args.size()) {
                throw std::invalid_argument(a + " needs a value");
            }
            into = args[++i];
        };
        try {
            if (a == "--from") {
                value(in.from);
            } else if (a == "--source") {
                value(in.requested);
                if (in.requested != "eoserv" && in.requested != "etheos" && in.requested != "reoserv") {
                    throw std::invalid_argument("--source is eoserv, etheos or reoserv");
                }
            } else if (a == "--source-dir") {
                value(in.sourceDir);
            } else if (a == "--salt-file") {
                value(in.saltFile);
            } else if (a == "--to") {
                value(to);
            } else if (a == "--config") {
                value(config);
            } else if (a == "--world-map") {
                value(in.worldMap);
            } else if (a == "--merge") {
                in.merge = true;
            } else {
                throw std::invalid_argument("unknown argument " + a);
            }
        } catch (const std::invalid_argument& e) {
            *context.err << "verity-dbtool verify-import: " << e.what() << "\n" << kVerifyUsage;
            return kExitUsage;
        }
    }
    auto usage = [&](const std::string& why) {
        *context.err << "verity-dbtool verify-import: " << why << "\n" << kVerifyUsage;
        return kExitUsage;
    };
    if (in.from.empty()) {
        return usage("--from is needed");
    }
    if (to.empty() == config.empty()) {
        return usage("give the target with --to or --config (one of them)");
    }
    in.noSalt = in.sourceDir.empty() && in.saltFile.empty();
    if (in.noSalt && (in.requested == "eoserv" || in.requested == "etheos")) {
        return usage("give --source-dir (for the source's PasswordSalt) or --salt-file");
    }
    auto stop = [&](int code) {
        report.exitCode = code;
        *context.out << report.summary();
        return code;
    };
    Source source;
    Options options;
    if (const int code = readInputs(in, "verify-import", report, source, options, context, stop, usage); code >= 0) {
        return code;
    }
    db::Config database;
    if (const int code = readTarget(to, config, report, database, options, context, stop); code >= 0) {
        return code;
    }
    const bool mysql = database.backend == "mysql";
    if (!mysql && !fs::is_regular_file(database.sqlitePath)) {
        report.note = "the database " + database.sqlitePath + " does not exist";
        return stop(kExitTargetNotReady);
    }
    try {
        auto target = mysql ? context.connection(database) : db::MakeSqliteConnection(database.sqlitePath);
        target->open();
        report.targetPasswordColumn = db::HasPasswordHashColumn(*target) ? "yes" : "missing";
    } catch (const std::exception& e) {
        report.note = std::string("the target: ") + e.what();
        return stop(kExitRuntime);
    }

    // The conversion, without hashing: the rows the import wrote, and the issues it named for them.
    options.passwordValues = PasswordValues::Counted;
    Converted rows;
    try {
        rows = Convert(source, options, report);
    } catch (const std::exception& e) {
        report.note = std::string("the conversion: ") + e.what();
        return stop(kExitRuntime);
    }
    if (report.countOf(Severity::Error) > 0) {
        report.note = "errors in the source: it cannot have been imported";
        return stop(kExitSourceUnknown);
    }
    // --merge: the run of this merge (its fingerprint) and the idents it moved the source's rows past
    std::optional<db::MergeBase> mergeBase;
    if (in.merge) {
        try {
            auto target = mysql ? context.connection(database) : db::MakeSqliteConnection(database.sqlitePath);
            target->open();
            for (const auto& run : db::ImportRuns(*target)) {
                if (run.fingerprint == report.fingerprint.substr(7) && run.phase == "done" && run.merge) {
                    mergeBase = run.merge;
                }
            }
        } catch (const std::exception& e) {
            report.note = std::string("the target: ") + e.what();
            return stop(kExitRuntime);
        }
        if (!mergeBase) {
            report.note = "the target holds no finished import-eoserv --merge of this source with these options: "
                          "nothing to check (without --merge, verify-import checks an import into an empty target)";
            return stop(kExitTargetNotReady);
        }
        moveIdents(rows, *mergeBase);
    }

    // Both sides read the same way: the conversion through a scratch SQLite database (as the dry run writes it),
    // and the target, each table by its key.
    std::random_device random;
    const fs::path scratch =
        fs::temp_directory_path() /
        ("verity-verify-" + utcStamp() + "-" + std::to_string(random()) + std::to_string(random()) + ".sqlite");
    std::vector<std::string> differences;
    std::size_t compared = 0;
    std::size_t notCompared = 0; // --merge: the target's rows the merge did not add
    try {
        StageConverted(scratch.string(), context.sqliteSchema, rows);
        auto expected = db::MakeSqliteConnection(scratch.string());
        expected->open();
        auto target = mysql ? context.connection(database) : db::MakeSqliteConnection(database.sqlitePath);
        target->open();
        std::map<std::string, std::string> sourceValue; // ident_account -> the source's password value
        std::map<std::string, std::string> schemeOf;
        for (const ImportedPassword& p : rows.passwords) {
            sourceValue[std::to_string(p.ident)] = p.source;
            schemeOf[std::to_string(p.ident)] = p.scheme;
        }
        for (const LoadTable& t : LoadTables()) {
            const auto want = rowsByKey(*expected, t.table, t.key);
            auto have = rowsByKey(*target, t.table, t.key);
            if (mergeBase) {
                // the merge added the keys past its base, up to the source's highest; the rest are not its rows
                const std::string table = t.table;
                const long long base = table == "endl_characters" ? mergeBase->characters
                                       : table == "endl_guilds"   ? mergeBase->guilds
                                       : table == "endl_banlist"  ? mergeBase->banlist
                                                                  : mergeBase->accounts;
                long long highest = base;
                for (const auto& entry : want) {
                    highest = std::max(highest, std::stoll(entry.first));
                }
                for (auto it = have.begin(); it != have.end();) {
                    const long long key = std::stoll(it->first);
                    if (key <= base || key > highest) {
                        ++notCompared;
                        it = have.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            const bool passwords = std::string(t.table) == "endl_import_passwords";
            for (const auto& [key, row] : want) {
                const std::string where = std::string(t.table) + " " + t.key + "=" + key;
                const auto found = have.find(key);
                if (found == have.end()) {
                    differences.push_back(where + ": the source gives this row; the target has none");
                    continue;
                }
                ++compared;
                for (const auto& [column, value] : row) {
                    if (passwords && column == "stored") {
                        continue; // below: the target's value must take the source's
                    }
                    const auto other = found->second.find(column);
                    if (other == found->second.end()) {
                        std::string difference = where;
                        difference.append(": the target has no column ").append(column);
                        differences.push_back(std::move(difference));
                    } else if (other->second != value) {
                        std::string difference = where;
                        difference.append(" ").append(column).append(": the source gives ").append(shown(value));
                        difference.append(", the target holds ").append(shown(other->second));
                        differences.push_back(std::move(difference));
                    }
                }
                if (passwords) {
                    const std::string stored =
                        found->second.count("stored") != 0 ? found->second.at("stored").value_or("") : std::string();
                    const std::string& from = sourceValue[key];
                    const bool same = schemeOf[key] == security::kSchemeEoservSha256
                                          ? security::Verify(stored, tools::Lower(from))
                                          : stored == from;
                    if (!same) {
                        differences.push_back(where + " stored: the target's value does not take the source's " +
                                              schemeOf[key] + " password");
                    }
                }
            }
            for (const auto& [key, row] : have) {
                if (want.count(key) == 0) {
                    differences.push_back(std::string(t.table) + " " + t.key + "=" + key +
                                          ": the target has this row; the source gives none");
                }
            }
        }
    } catch (const std::exception& e) {
        std::error_code ignored;
        fs::remove(scratch, ignored);
        report.note = std::string("the comparison: ") + e.what();
        return stop(kExitRuntime);
    }
    std::error_code ignored;
    fs::remove(scratch, ignored);
    for (std::size_t i = 0; i < differences.size() && i < 50; ++i) {
        *context.out << "differs  " << differences[i] << "\n";
    }
    if (differences.size() > 50) {
        *context.out << "differs  ... and " << (differences.size() - 50) << " more\n";
    }
    if (mergeBase) {
        *context.out << "not compared  " << notCompared
                     << " row(s) of the target the merge did not add (its own, from before the merge or after it)\n";
    }
    report.note = differences.empty()
                      ? "verified: the target holds the source's rows as the import maps them (" +
                            std::to_string(compared) + " rows); every difference from the source is an issue above"
                      : std::to_string(differences.size()) +
                            " difference(s) the import's issues do not explain: the target is not this source's import "
                            "(or was changed since; a login, for one, sets password_hash)";
    return stop(differences.empty() ? kExitDone : kExitRuntime);
}

int SetPassword(const std::vector<std::string>& args, const Context& context)
{
    const char* const usage = "usage: verity-dbtool set-password (<db.sqlite> | --config FILE) <account>\n"
                              "       the password: the first line of stdin, or the file VERITY_SET_PASSWORD_FILE "
                              "names; never an argument\n";
    if (AsksForHelp(args)) {
        *context.out << usage;
        return kExitDone;
    }
    std::string config;
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--config" && i + 1 < args.size()) {
            config = args[++i];
        } else if (args[i].rfind("--", 0) == 0) {
            *context.err << "verity-dbtool set-password: unknown argument " << args[i]
                         << " (the password is read from stdin or VERITY_SET_PASSWORD_FILE, never an argument)\n";
            return kExitUsage;
        } else {
            positional.push_back(args[i]);
        }
    }
    const std::size_t wanted = config.empty() ? 2 : 1;
    if (positional.size() != wanted) {
        *context.err << usage;
        return kExitUsage;
    }
    try {
        db::Config database;
        security::PasswordPolicy policy;
        if (!config.empty()) {
            const auto settings =
                app::LoadSettings(config, [&](const std::string& name) { return context.environment(name); });
            security::ValidatePolicy(settings.passwords);
            database = settings.database;
            policy = settings.passwords;
        } else {
            database.sqlitePath = positional.front();
        }
        policy.scheme = security::Scheme::Argon2id;
        if (database.backend == "sqlite" && !fs::is_regular_file(database.sqlitePath)) {
            *context.err << "verity-dbtool set-password: " << database.sqlitePath << " does not exist\n";
            return kExitTargetNotReady;
        }
        std::string password;
        if (const auto file = context.environment("VERITY_SET_PASSWORD_FILE"); file && !file->empty()) {
            std::istringstream lines(tools::ReadFile(*file));
            std::getline(lines, password);
        } else if (context.in != nullptr) {
            // typed at a terminal: asked for, and not shown
            const bool terminal = context.in == &std::cin && tools::StdinIsTerminal();
            if (terminal) {
                *context.err << "password for " << OriginalSanitize(positional.back()) << ": " << std::flush;
            }
            {
                const tools::StdinEchoOff hidden(terminal);
                std::getline(*context.in, password);
            }
            if (terminal) {
                *context.err << "\n";
            }
        }
        while (!password.empty() && (password.back() == '\r' || password.back() == '\n')) {
            password.pop_back();
        }
        // The original's rule, as every argon2id password (CONFIG.md, Security)
        const std::string sanitized = OriginalSanitize(password);
        if (sanitized.empty()) {
            *context.err << "verity-dbtool set-password: no password read (or only characters the original drops)\n";
            return kExitUsage;
        }
        auto c = db::MakeConnection(database);
        c->open();
        if (!db::HasPasswordHashColumn(*c)) {
            *context.err << "verity-dbtool set-password: no password_hash column: run upgrade-schema first\n";
            return kExitTargetNotReady;
        }
        const std::string account = OriginalSanitize(positional.back());
        const auto found = c->query("SELECT ident FROM endl_accounts WHERE account = " +
                                    db::MysqlLiteral(account, db::FieldKind::Text));
        if (found->rows.empty()) {
            *context.err << "verity-dbtool set-password: no account " << account << "\n";
            return kExitRuntime;
        }
        const std::string ident = found->rows[0][0].value_or("0");
        c->exec("UPDATE endl_accounts SET password = '', password_hash = " +
                db::MysqlLiteral(security::Hash(sanitized, policy), db::FieldKind::Text) + " WHERE ident = " + ident);
        if (db::HasImportPasswordsTable(*c)) {
            c->exec("DELETE FROM endl_import_passwords WHERE ident_account = " + ident);
        }
        db::ClearResumeTokens(*c, std::stoll(ident)); // as the server does on a password change (A-RESUME)
        *context.out << "set-password: " << account << " has a new password\n";
        return kExitDone;
    } catch (const std::exception& e) {
        *context.err << "verity-dbtool set-password: " << e.what() << "\n";
        return kExitRuntime;
    }
}

int BanAccount(const std::vector<std::string>& args, const Context& context, bool ban)
{
    const char* const name = ban ? "ban-account" : "unban-account";
    if (AsksForHelp(args)) {
        *context.out << "usage: verity-dbtool " << name << " (<db.sqlite> | --config FILE) <account>\n";
        return kExitDone;
    }
    std::string config;
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--config" && i + 1 < args.size()) {
            config = args[++i];
        } else if (args[i].rfind("--", 0) == 0) {
            *context.err << "verity-dbtool " << name << ": unknown argument " << args[i] << "\n";
            return kExitUsage;
        } else {
            positional.push_back(args[i]);
        }
    }
    if (positional.size() != (config.empty() ? 2U : 1U)) {
        *context.err << "usage: verity-dbtool " << name << " (<db.sqlite> | --config FILE) <account>\n";
        return kExitUsage;
    }
    try {
        db::Config database;
        if (!config.empty()) {
            database = app::LoadSettings(config).database;
        } else {
            database.sqlitePath = positional.front();
        }
        if (database.backend == "sqlite" && !fs::is_regular_file(database.sqlitePath)) {
            *context.err << "verity-dbtool " << name << ": " << database.sqlitePath << " does not exist\n";
            return kExitTargetNotReady;
        }
        auto c = db::MakeConnection(database);
        c->open();
        // The same rule as the import: the original keeps no lock, so a character marked online is the sign of a
        // running server, which keeps the account in memory and would not see the change.
        const auto online = c->query("SELECT COUNT(*) FROM endl_characters WHERE online <> 0");
        if (!online->rows.empty() && online->rows[0][0].value_or("0") != "0") {
            *context.err << "verity-dbtool " << name
                         << ": characters are online in the target: stop the server first\n";
            return kExitTargetNotReady;
        }
        if (database.backend == "sqlite") {
            fs::path folder = fs::absolute(database.sqlitePath).parent_path();
            if (folder.filename() == "data") {
                folder = folder.parent_path();
            }
            const std::string log = recentLog(folder);
            if (!log.empty()) {
                *context.err << "warning: " << log
                             << " changed in the last 10 minutes: stop the server first (it keeps no lock)\n";
            }
        }
        // the account as the original stores and looks it up (Db_SanitizeString)
        const std::string account = OriginalSanitize(positional.back());
        const auto found = c->query("SELECT ident, banned FROM endl_accounts WHERE account = " +
                                    db::MysqlLiteral(account, db::FieldKind::Text));
        if (account.empty() || found->rows.empty()) {
            *context.err << "verity-dbtool " << name << ": no account "
                         << (account.empty() ? positional.back() : account) << "\n";
            return kExitRuntime;
        }
        const bool wasBanned = std::stoll(found->rows[0][1].value_or("0")) > 0;
        if (wasBanned == ban) {
            *context.out << name << ": " << account << (ban ? " is banned already" : " is not banned") << "\n";
            return kExitDone;
        }
        c->exec(std::string("UPDATE endl_accounts SET banned = ") + (ban ? "1" : "0") +
                " WHERE ident = " + found->rows[0][0].value_or("0"));
        *context.out << name << ": " << account << (ban ? " is banned: the login refuses it" : " is no longer banned")
                     << "\n";
        return kExitDone;
    } catch (const std::exception& e) {
        *context.err << "verity-dbtool " << name << ": " << e.what() << "\n";
        return kExitRuntime;
    }
}

} // namespace verity::import
