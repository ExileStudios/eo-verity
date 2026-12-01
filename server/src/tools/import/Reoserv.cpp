// verity-dbtool import-eoserv --source reoserv (docs/server/EOSERV_IMPORT.md 1.1 to 1.7, 2, 3, 6.3, 7.2): a REOSERV
// database (data/migrations 0001 to 0003: normalised tables, numeric ids, UTF-8 text) into the original's rows.
// REOSERV's ids are kept as the original's idents; its text is encoded to Windows-1252.
#include "db/ImportTables.h"
#include "security/ImportedPassword.h"
#include "tools/import/Convert.h"
#include "tools/import/Eoserv.h"
#include "verity/tools/Json.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace verity::import {

using tools::JsonError;
using tools::JsonValue;
using tools::ParseJson;

namespace detail {

namespace {

const char* const kAccountColumns[] = {"id",       "name",     "password_hash", "email",     "real_name",
                                       "location", "computer", "hdid",          "created_at"};
const char* const kCharacterColumns[] = {
    "id",           "account_id", "name",    "map",          "x",          "y",           "direction",
    "sitting",      "hidden",     "title",   "home",         "fiance",     "partner",     "admin_level",
    "class",        "gender",     "race",    "hair_style",   "hair_color", "bank_level",  "gold_bank",
    "guild_id",     "guild_rank", "level",   "experience",   "hp",         "tp",          "strength",
    "intelligence", "wisdom",     "agility", "constitution", "charisma",   "stat_points", "skill_points",
    "karma",        "usage",      "boots",   "accessory",    "gloves",     "belt",        "armor",
    "necklace",     "hat",        "shield",  "weapon",       "ring",       "ring2",       "armlet",
    "armlet2",      "bracer",     "bracer2", "created_at"};

} // namespace

bool DetectReoserv(const Source& source, const std::string& requestedKind, Report& report)
{
    report.sourceKind = "reoserv";
    const Table* accounts = source.table("accounts");
    const Table* characters = source.table("characters");
    if (accounts == nullptr && source.table("account") != nullptr) {
        report.note = "this is a legacy REOSERV database (its Account, Character ... tables): start REOSERV once so "
                      "that its own migrations bring it up to date, then import it";
        return false;
    }
    if (!requestedKind.empty() && requestedKind != "reoserv") {
        report.note = "--source " + requestedKind + " was given, but this is a reoserv database";
        return false;
    }
    if (accounts == nullptr || characters == nullptr) {
        report.add(
            Issue{"schema_unknown", "", "", "", "no accounts and characters tables: not a REOSERV database", {}});
        return false;
    }
    for (const char* column : kAccountColumns) {
        if (!accounts->has(column)) {
            report.add(Issue{
                "schema_unknown", "accounts", "", column, "the accounts table has no " + std::string(column), {}});
            return false;
        }
    }
    for (const char* column : kCharacterColumns) {
        if (!characters->has(column)) {
            report.add(Issue{
                "schema_unknown", "characters", "", column, "the characters table has no " + std::string(column), {}});
            return false;
        }
    }
    // REOSERV's migrations table names each one it applied (src/db/migrations.rs); the newest names the schema.
    report.sourceSchema = "reoserv";
    if (const Table* migrations = source.table("migrations");
        migrations != nullptr && migrations->has("migration_name")) {
        std::string newest;
        for (const auto& row : migrations->rows) {
            newest = std::max(newest, toText(row[migrations->index("migration_name")]));
        }
        if (!newest.empty()) {
            report.sourceSchema = "reoserv-" + newest;
        }
    }
    return true;
}

namespace {

class ReoservConverter : ConverterBase {
public:
    ReoservConverter(const Source& source, const Options& options, Report& report)
        : ConverterBase(source, options, report, true) // REOSERV's text is always UTF-8 (3.1)
    {
    }

    Converted run()
    {
        guilds();
        accounts();
        bans();
        children();
        characters();
        std::set<std::string> read = {"accounts",
                                      "characters",
                                      "guilds",
                                      "guild_ranks",
                                      "bans",
                                      "character_inventory",
                                      "character_bank",
                                      "character_spells",
                                      "character_quest_progress",
                                      "migrations"};
        if (options_.boards) {
            boards();
            read.insert("board_posts");
        }
        // account_sessions, history and character_auto_pickup have no place in the original (1.7); board_posts
        // goes to pub/dbb001.ebf only with --boards-to
        notCarriedTables(read);
        return std::move(out_);
    }

private:
    struct Guild {
        std::string tag;
        std::string name;
    };

    struct Progress {
        long long questId = 0;
        long long state = 0;
        std::string npcKills;
        long long playerKills = 0;
        bool done = false;
        long long completions = 0;
    };

    // -- guilds (1.4): guilds and guild_ranks
    void guilds()
    {
        Count& count = report_.counts["guilds"];
        const Table* t = source_.table("guilds");
        if (t == nullptr) {
            return;
        }
        std::map<long long, std::array<std::string, 9>> ranks;
        if (const Table* r = source_.table("guild_ranks"); r != nullptr) {
            for (const auto& row : r->rows) {
                const long long index = intOf(*r, row, "index", -1);
                if (index >= 0 && index < 9) {
                    // REOSERV's index 0 is the leader's rank, the original's rank1 (create_guild_ranks.sql)
                    ranks[intOf(*r, row, "guild_id")][static_cast<std::size_t>(index)] = toText(get(*r, row, "rank"));
                }
            }
        }
        TakenNames takenTags;
        TakenNames takenNames;
        for (const auto& r : t->rows) {
            ++count.read;
            const long long id = intOf(*t, r, "id");
            const std::string tag = tools::Trim(toText(get(*t, r, "tag")));
            const std::string key = "tag=" + tag;
            const std::string name = clientText(get(*t, r, "name"), "guilds", key, "name");
            // the tag (3) and the name (24) as the original stores them: one guild of each; a member of one left out
            // is guild_missing
            const auto tagTaken = nameTaken(takenTags, tag, 3);
            const auto nameTakenWhy = tagTaken ? std::nullopt : nameTaken(takenNames, name, 24);
            if (tagTaken || nameTakenWhy) {
                issue("duplicate_name", "guilds", key, tagTaken ? "tag" : "name", tagTaken ? *tagTaken : *nameTakenWhy);
                ++count.skipped;
                continue;
            }
            takeName(takenTags, tag, 3, tag);
            takeName(takenNames, name, 24, toText(get(*t, r, "name")));
            Guild& guild = guildById_[id];
            guild.tag = fit(tag, 3, "guilds", key, "tag");
            guild.name = fit(name, 24, "guilds", key, "name");
            TargetRow row;
            row.emplace_back("ident", number(id));
            row.emplace_back("tag", text(guild.tag));
            row.emplace_back("name", text(guild.name));
            row.emplace_back("description",
                             text(fit(clientText(get(*t, r, "description"), "guilds", key, "description"), 240,
                                      "guilds", key, "description")));
            row.emplace_back("money", number(clamp(intOf(*t, r, "bank"), 0, 2147483647, "guilds", key, "bank")));
            row.emplace_back("signup", date(unixTimeOf(toText(get(*t, r, "created_at")))));
            const auto& names = ranks[id];
            for (std::size_t i = 0; i < 9; ++i) {
                const std::string column = "rank" + std::to_string(i + 1);
                row.emplace_back(
                    column, text(fit(clientText(Value(names[i]), "guilds", key, column), 16, "guilds", key, column)));
            }
            out_.guilds.push_back(std::move(row));
            ++count.written;
        }
    }

    // -- accounts (1.2) and their passwords (2.3)
    void accounts()
    {
        Count& count = report_.counts["accounts"];
        const Table* t = source_.table("accounts");
        TakenNames seen;
        for (const auto& r : t->rows) {
            ++count.read;
            const std::string sourceName = toText(get(*t, r, "name"));
            const std::string key = "name=" + sourceName;
            const long long id = intOf(*t, r, "id");
            const std::string account = OriginalSanitize(clientText(get(*t, r, "name"), "accounts", key, "name"));
            if (const auto taken = nameTaken(seen, account, kNameWidth)) {
                issue("duplicate_name", "accounts", key, "name", *taken);
                ++count.skipped;
                continue;
            }
            takeName(seen, account, kNameWidth, sourceName);
            const long long created = unixTimeOf(toText(get(*t, r, "created_at")));
            accountName_[id] = sourceName;
            TargetRow row;
            row.emplace_back("ident", number(id));
            row.emplace_back("account", text(fit(account, kNameWidth, "accounts", key, "name")));
            row.emplace_back("password", text(""));
            auto field = [&](const char* source, const char* column, std::size_t width) {
                row.emplace_back(column,
                                 text(fit(OriginalSanitize(clientText(get(*t, r, source), "accounts", key, source)),
                                          width, "accounts", key, source)));
            };
            field("real_name", "realname", 64);
            field("location", "location", 64);
            field("email", "email", 64);
            row.emplace_back("type", text(""));
            row.emplace_back("signup", date(created));
            // REOSERV keeps no last visit: its account's creation is the last one known
            row.emplace_back("lastvisit", date(created));
            field("computer", "serial_c", 32);
            row.emplace_back("serial_h",
                             text(fit(tools::Trim(toText(get(*t, r, "hdid"))), 32, "accounts", key, "hdid")));
            // REOSERV keeps the address only in its history table, which is not carried (1.7)
            row.emplace_back("ipaddress", text(""));
            row.emplace_back("banned", number(0));
            out_.accounts.push_back(std::move(row));
            ++count.written;
            password(id, sourceName, key, toText(get(*t, r, "password_hash")));
        }
    }

    void password(long long ident, const std::string& sourceName, const std::string& key, const std::string& stored)
    {
        const std::string value = tools::Trim(stored);
        std::string why;
        if (!security::IsArgon2idPhc(value)) {
            why = "the stored value is not an Argon2id PHC string";
        } else if (const std::string cost = security::CarriedCostTooHigh(value); !cost.empty()) {
            why = "the stored value asks too much of a login: " + cost;
        } else if (value.size() > db::kImportPasswordColumnBytes ||
                   sourceName.size() > db::kImportPasswordColumnBytes) {
            why = "the stored value or the account name is longer than the " +
                  std::to_string(db::kImportPasswordColumnBytes) + " bytes endl_import_passwords holds";
        }
        if (!why.empty()) {
            issue("password_reset_required", "accounts", key, "password_hash",
                  why + "; set a password with verity-dbtool set-password");
            ++report_.passwords["reset_required"];
            return;
        }
        ImportedPassword p;
        p.ident = ident;
        p.scheme = security::kSchemeReoservArgon2id;
        p.salt = sourceName; // REOSERV hashes the name it stored, as it is (password_hash.rs)
        p.stored = tools::Trim(stored);
        p.source = p.stored;
        ++report_.passwords[p.scheme];
        out_.passwords.push_back(std::move(p));
    }

    // -- bans (1.6). REOSERV reads only the newest ban of an account or an address (get_account_ban_duration.sql,
    // get_ban_duration.sql: ORDER BY created_at DESC); a duration of NULL or 0 is permanent, any other is minutes
    // from created_at (account_banned.rs).
    void bans()
    {
        Count& count = report_.counts["bans"];
        const Table* t = source_.table("bans");
        if (t == nullptr) {
            return;
        }
        std::map<long long, std::size_t> newestByAccount;
        std::map<std::string, std::size_t> newestByIp;
        auto newer = [&](std::size_t a, std::size_t b) {
            return unixTimeOf(toText(get(*t, t->rows[a], "created_at"))) >=
                   unixTimeOf(toText(get(*t, t->rows[b], "created_at")));
        };
        for (std::size_t i = 0; i < t->rows.size(); ++i) {
            const Value account = get(*t, t->rows[i], "account_id");
            const std::string ip = tools::Trim(toText(get(*t, t->rows[i], "ip")));
            if (account && !account->empty()) {
                const auto at = newestByAccount.find(toInt(account));
                if (at == newestByAccount.end() || newer(i, at->second)) {
                    newestByAccount[toInt(account)] = i;
                }
            }
            if (!ip.empty()) {
                const auto at = newestByIp.find(ip);
                if (at == newestByIp.end() || newer(i, at->second)) {
                    newestByIp[ip] = i;
                }
            }
        }
        for (std::size_t i = 0; i < t->rows.size(); ++i) {
            const Row& r = t->rows[i];
            ++count.read;
            const Value accountValue = get(*t, r, "account_id");
            const bool hasAccount = accountValue && !accountValue->empty();
            const long long accountId = toInt(accountValue);
            const std::string ip = tools::Trim(toText(get(*t, r, "ip")));
            std::string key;
            if (hasAccount) {
                const auto name = accountName_.find(accountId);
                key = "account=" + (name != accountName_.end() ? name->second : "#" + std::to_string(accountId));
            }
            if (!ip.empty()) {
                key += std::string(key.empty() ? "" : " ") + "ip=" + ip;
            }
            const bool newestForAccount = hasAccount && newestByAccount[accountId] == i;
            const bool newestForIp = !ip.empty() && newestByIp[ip] == i;
            if (!newestForAccount && !newestForIp) {
                issue("ban_expired_skipped", "bans", key, "created_at",
                      "no longer in force: REOSERV reads only the newest ban of an account or an address");
                ++count.skipped;
                continue;
            }
            const long long minutes = intOf(*t, r, "duration");
            if (minutes != 0) {
                const long long ends = unixTimeOf(toText(get(*t, r, "created_at"))) + (minutes * 60);
                if (ends <= options_.now) {
                    issue("ban_expired_skipped", "bans", key, "duration", "ran out before the import");
                } else {
                    issue("ban_timed_not_carried", "bans", key, "duration",
                          "runs until Unix time " + std::to_string(ends) +
                              "; the original's ban rows have no end date (ban again by hand if wanted)");
                }
                ++count.skipped;
                continue;
            }
            bool carried = false;
            if (newestForAccount && accountName_.count(accountId) != 0) {
                bannedAccounts_.insert(accountId);
                carried = true;
            }
            if (newestForIp) {
                TargetRow row;
                row.emplace_back("ident", number(static_cast<long long>(out_.banlist.size()) + 1));
                row.emplace_back("bandate", date(options_.now));
                row.emplace_back("permanent", number(1));
                row.emplace_back("executor", text("")); // REOSERV keeps no setter
                row.emplace_back("ipaddress", text(fit(ip, 15, "bans", key, "ip")));
                row.emplace_back("serial_h", text(""));
                row.emplace_back("reason", text(""));
                out_.banlist.push_back(std::move(row));
                carried = true;
            }
            if (carried) {
                ++count.written;
            } else {
                ++count.skipped;
            }
        }
        for (auto& row : out_.accounts) {
            const Value& id = row[0].second; // accounts() writes the id first, always given
            if (id && bannedAccounts_.count(std::stoll(*id)) != 0) {
                for (auto& [column, value] : row) {
                    if (column == "banned") {
                        value = number(1);
                    }
                }
            }
        }
    }

    // -- the characters' lists: character_inventory, character_bank, character_spells, character_quest_progress
    void children()
    {
        auto entries = [&](const char* table, const char* idColumn, const char* amountColumn,
                           std::map<long long, std::vector<std::pair<long long, long long>>>& out) {
            const Table* t = source_.table(table);
            if (t == nullptr) {
                return;
            }
            for (const auto& r : t->rows) {
                out[intOf(*t, r, "character_id")].emplace_back(intOf(*t, r, idColumn), intOf(*t, r, amountColumn));
            }
        };
        entries("character_inventory", "item_id", "quantity", inventory_);
        entries("character_bank", "item_id", "quantity", bank_);
        entries("character_spells", "spell_id", "level", spells_);
        if (const Table* t = source_.table("character_quest_progress"); t != nullptr) {
            for (const auto& r : t->rows) {
                Progress p;
                p.questId = intOf(*t, r, "quest_id");
                p.state = intOf(*t, r, "state");
                p.npcKills = toText(get(*t, r, "npc_kills"));
                p.playerKills = intOf(*t, r, "player_kills");
                p.done = !tools::Trim(toText(get(*t, r, "done_at"))).empty();
                p.completions = intOf(*t, r, "completions");
                quests_[intOf(*t, r, "character_id")].push_back(std::move(p));
            }
        }
    }

    // -- boards (1.7, D4): board_posts into the original's eight boards, newest first. REOSERV's board_id 1 to 8 is
    // the board its Board1 to Board8 tile opens, as the original's are numbered.
    void boards()
    {
        Count& count = report_.counts["board_posts"];
        const Table* t = source_.table("board_posts");
        if (t == nullptr) {
            return;
        }
        std::map<long long, std::string> posterOf; // a character's id: its name as the characters were written
        for (const TargetRow& row : out_.characters) {
            long long ident = 0;
            std::string name;
            for (const auto& [column, value] : row) {
                if (column == "ident") {
                    ident = toInt(value);
                } else if (column == "name") {
                    name = toText(value);
                }
            }
            posterOf[ident] = name;
        }
        const Table* characters = source_.table("characters");
        std::map<long long, std::size_t> sourceCharacter;
        for (std::size_t i = 0; characters != nullptr && i < characters->rows.size(); ++i) {
            sourceCharacter[intOf(*characters, characters->rows[i], "id")] = i;
        }
        std::map<long long, std::size_t> outside; // board_id: posts on no board of the original's
        std::size_t onAdminBoard = 0;
        std::array<std::size_t, kBoardCount> overLimit{};
        std::vector<const Row*> rows = ordered(*t, {"id"});
        std::reverse(rows.begin(), rows.end()); // newest first, as REOSERV lists them (get_board_posts.sql)
        for (const Row* r : rows) {
            ++count.read;
            const long long board = intOf(*t, *r, "board_id");
            if (board < 1 || board > static_cast<long long>(kBoardCount)) {
                ++outside[board];
                ++count.skipped;
                continue;
            }
            if (board == options_.adminBoard) {
                ++onAdminBoard;
                ++count.skipped;
                continue;
            }
            auto& posts = out_.boards[static_cast<std::size_t>(board - 1)];
            if (posts.size() >= kBoardPostsKept) {
                ++overLimit[static_cast<std::size_t>(board - 1)];
                ++count.skipped;
                continue;
            }
            const std::string key = "post=" + toText(get(*t, *r, "id"));
            const long long characterId = intOf(*t, *r, "character_id");
            BoardPost post;
            if (const auto it = posterOf.find(characterId); it != posterOf.end()) {
                post.poster = it->second;
            } else if (const auto at = sourceCharacter.find(characterId); at != sourceCharacter.end()) {
                // a character the import did not write: the post keeps the name it was made under
                post.poster = fit(OriginalSanitize(clientText(get(*characters, characters->rows[at->second], "name"),
                                                              "board_posts", key, "poster")),
                                  16, "board_posts", key, "poster");
            }
            post.subject = fit(boardText(get(*t, *r, "subject"), key, "subject"), kBoardSubjectLength, "board_posts",
                               key, "subject");
            post.message =
                fit(boardText(get(*t, *r, "body"), key, "body"), kBoardMessageLength, "board_posts", key, "body");
            posts.push_back(std::move(post));
            ++count.written;
        }
        for (const auto& [board, posts] : outside) {
            issue("board_post_dropped", "board_posts", "board=" + std::to_string(board), "board_id",
                  std::to_string(posts) + " post(s): the original has boards 1 to 8 only");
        }
        if (onAdminBoard > 0) {
            issue("board_post_dropped", "board_posts", "board=" + std::to_string(options_.adminBoard), "board_id",
                  std::to_string(onAdminBoard) + " post(s) on REOSERV's admin board (" +
                      (options_.adminBoardFrom.empty() ? std::string("REOSERV's default 5; no --source-dir")
                                                       : "admin_board in " + options_.adminBoardFrom) +
                      "), its staff-only reports and requests: not carried, for privacy, as any player can read "
                      "every board of the original's");
        }
        for (std::size_t b = 0; b < kBoardCount; ++b) {
            if (overLimit[b] > 0) {
                issue("board_post_dropped", "board_posts", "board=" + std::to_string(b + 1), "",
                      std::to_string(overLimit[b]) + " older post(s): the original keeps a board's newest " +
                          std::to_string(kBoardPostsKept));
            }
        }
    }

    // A post's text in the client's code page. The original saves its boards through a C string and lists them
    // between break bytes (255), so a NUL or a 255 would cut a board short: each becomes '?'.
    std::string boardText(const Value& v, const std::string& key, const char* field)
    {
        std::string s = clientText(v, "board_posts", key, field);
        bool replaced = false;
        for (char& c : s) {
            if (c == '\0' || c == static_cast<char>(255)) {
                c = '?';
                replaced = true;
            }
        }
        if (replaced) {
            issue("text_unmappable", "board_posts", key, field,
                  "a NUL or a byte 255 (y with diaeresis) became '?': the original's boards cannot hold them");
        }
        return s;
    }

    // -- characters (1.3)
    void characters()
    {
        Count& count = report_.counts["characters"];
        const Table* t = source_.table("characters");
        TakenNames seen;
        std::map<long long, int> perAccount;
        for (const auto& r : t->rows) {
            ++count.read;
            const std::string sourceName = toText(get(*t, r, "name"));
            const std::string key = "name=" + sourceName;
            const long long id = intOf(*t, r, "id");
            const std::string name = OriginalSanitize(clientText(get(*t, r, "name"), "characters", key, "name"));
            const long long accountId = intOf(*t, r, "account_id");
            if (accountName_.count(accountId) == 0) {
                issue("character_orphaned", "characters", key, "account_id",
                      "its account " + std::to_string(accountId) + " is not in accounts");
                ++count.skipped;
                continue;
            }
            if (!takeCharacterName(seen, perAccount, accountId, name, sourceName, key, "account_id", count)) {
                continue;
            }
            TargetRow row;
            row.emplace_back("ident", number(id));
            row.emplace_back("ident_account", number(accountId));
            character(*t, r, id, key, row);
            row.emplace_back("name", text(fit(name, kNameWidth, "characters", key, "name")));
            row.emplace_back("signup", date(unixTimeOf(toText(get(*t, r, "created_at")))));
            row.emplace_back("online", number(0));
            out_.characters.push_back(std::move(row));
            ++count.written;
        }
        reportBaseStats(count.written);
    }

    // REOSERV's names of the columns EOSERV keeps alike
    static constexpr CharacterColumns kColumns{
        "admin_level", "experience",   "hair_style",
        "hair_color",  "gold_bank",    "bank_level",
        "stat_points", "skill_points", {"strength", "wisdom", "intelligence", "agility", "constitution", "charisma"}};

    void character(const Table& t, const Row& r, long long id, const std::string& key, TargetRow& row)
    {
        const char* table = "characters";
        auto put = [&](const char* column, Value v) { row.emplace_back(column, std::move(v)); };
        auto intOf = [&](const char* column) { return this->intOf(t, r, column); };
        // guild (1.3, 1.4)
        std::string guildTag;
        std::string guildName;
        std::string rankName;
        long long rank = 0;
        if (const Value guildId = get(t, r, "guild_id"); guildId && !guildId->empty()) {
            const auto g = guildById_.find(toInt(guildId));
            if (g == guildById_.end()) {
                issue("guild_missing", table, key, "guild_id", "the guild " + *guildId + " is not in guilds: left out");
            } else {
                guildTag = g->second.tag;
                guildName = g->second.name;
                // REOSERV's ranks are the original's: 1 the leader to 9 a new member (finish_guild_creation.rs)
                rank = clamp(intOf("guild_rank"), 1, 9, table, key, "guild_rank");
                rankName = fit(clientText(get(t, r, "guild_rank_string"), table, key, "guild_rank_string"), 16, table,
                               key, "guild_rank_string");
            }
        }
        put("ident_guild", text(guildTag));
        put("ident_rank", number(rank));
        putClassAndPrivilege(t, r, key, kColumns, row);
        put("citizenship", number(home(t, r, key)));
        put("partner", text(fit(OriginalSanitize(tools::Trim(clientText(get(t, r, "partner"), table, key, "partner"))),
                                16, table, key, "partner")));
        put("title", text(fit(clientText(get(t, r, "title"), table, key, "title"), 16, table, key, "title")));
        put("guild", text(guildName));
        put("rank", text(rankName));
        putLevelAndStats(t, r, key, kColumns, row);
        paperdoll(t, r, key, row);
        const auto [inv1, inv2] = blob(items(inventory_[id], key, "inventory", true), key, "inventory");
        put("invblob", text(inv1));
        put("invblob2", text(inv2));
        const auto [bank1, bank2] = blob(items(bank_[id], key, "bank", false), key, "bank");
        put("invblob3", text(bank1));
        put("invblob4", text(bank2));
        const auto [skill1, skill2] = blob(spells(spells_[id], key), key, "spells");
        put("skillblob", text(skill1));
        put("skillblob2", text(skill2));
        put("skillblob3", text(""));
        const QuestColumns columns = quests(questProgress(quests_[id], key), key, "quest");
        put("questblob", text(columns.history1));
        put("questblob2", text(columns.history2));
        put("questcache", text(columns.cache));
        put("sitting", number(clamp(intOf("sitting"), 0, 2, table, key, "sitting")));
        reportFianceAndHidden(t, r, key);
    }

    long long home(const Table& t, const Row& r, const std::string& key)
    {
        // an inn's name (get_spawn_coords.rs), which world-map.json maps to its index in din001.eid
        const std::string name = tools::Lower(tools::Trim(clientText(get(t, r, "home"), "characters", key, "home")));
        if (name.empty()) {
            return options_.world.defaultHome;
        }
        const auto it = options_.world.homes.find(name);
        if (it == options_.world.homes.end()) {
            issue("home_unknown", "characters", key, "home",
                  "the home " + tools::Lower(tools::Trim(toText(get(t, r, "home")))) + " is not in world-map.json" +
                      (options_.world.given ? "" : " (none given)") + ": the default inn " +
                      std::to_string(options_.world.defaultHome));
            return options_.world.defaultHome;
        }
        return clamp(it->second, 0, 127, "characters", key, "home");
    }

    void paperdoll(const Table& t, const Row& r, const std::string& key, TargetRow& row)
    {
        // REOSERV's columns in EOSERV's paperdoll order; the accessory is the original's eq_pants
        static const std::pair<const char*, const char*> slots[15] = {
            {"boots", "eq_boots"},      {"accessory", "eq_pants"}, {"gloves", "eq_gloves"},
            {"belt", "eq_belt"},        {"armor", "eq_armor"},     {"necklace", "eq_necklage"},
            {"hat", "eq_hat"},          {"shield", "eq_shield"},   {"weapon", "eq_weapon"},
            {"ring", "eq_ring_l"},      {"ring2", "eq_ring_r"},    {"armlet", "eq_armlet_l"},
            {"armlet2", "eq_armlet_r"}, {"bracer", "eq_bracer_l"}, {"bracer2", "eq_bracer_r"}};
        for (const auto& [source, column] : slots) {
            long long item = intOf(t, r, source);
            if (item < 0 || item > 65535) {
                item = clamp(item, 0, 65535, "characters", key, source);
            }
            checkId(item, "eif", key, source);
            row.emplace_back(column, number(item));
        }
    }

    // character_inventory and character_bank rows: an id outside 1..65535 or an amount under 1 is left out, as
    // EOSERV's lists leave it; gold in the inventory is held to the original's 2000000.
    Entries items(const Entries& rows, const std::string& key, const char* field, bool inventory)
    {
        Entries out;
        for (auto [item, amount] : rows) {
            if (item < 1 || item > 65535 || amount < 1) {
                continue;
            }
            checkId(item, "eif", key, field);
            if (inventory && item == 1 && amount > 2000000) {
                amount = clamp(amount, 1, 2000000, "characters", key, std::string(field) + " gold");
            }
            out.emplace_back(item, clamp(amount, 1, 2147483647, "characters", key, field));
        }
        return out;
    }

    // character_spells rows: a spell's level starts at 0 in REOSERV (create_spell.sql), and the original keeps any
    // skill id above 0 with its level (Players.cpp's save).
    Entries spells(const Entries& rows, const std::string& key)
    {
        Entries out;
        for (const auto& [spell, level] : rows) {
            if (spell < 1 || spell > 65535) {
                continue;
            }
            checkId(spell, "esf", key, "spells");
            out.emplace_back(spell, clamp(level, 0, 2147483647, "characters", key, "spells"));
        }
        return out;
    }

    // 6.3: REOSERV's character_quest_progress as the quests ConverterBase::quests writes.
    //
    // REOSERV keeps a quest's row after it ends: End sets done_at and leaves the state; ResetDaily sets done_at,
    // counts a completion and goes back to state 0; Reset goes back to state 0 (src/character.rs). The original puts a
    // quest in its history only at End, and a quest in its history never starts again; ResetDaily and Reset drop the
    // quest, and talking to its NPC starts it at state 0 when it is neither active nor in the history (Packets.cpp,
    // the quest NPC's talk). So: done_at with state 0 after a completion (ResetDaily) is neither active nor in the
    // history, and the original starts it again; any other done_at is an ended quest, in the history; no done_at is
    // an active quest at its state, which REOSERV keeps as an index into the quest file's states (source_states).
    std::vector<QuestProgress> questProgress(const std::vector<Progress>& rows, const std::string& key)
    {
        std::vector<QuestProgress> out;
        for (const Progress& p : rows) {
            QuestProgress q;
            q.questId = p.questId;
            if (p.done) {
                q.kind = p.state == 0 && p.completions > 0 ? QuestProgress::Kind::Restarts : QuestProgress::Kind::Ended;
                out.push_back(std::move(q));
                continue;
            }
            const auto quest = options_.world.questMap.find(p.questId);
            if (quest == options_.world.questMap.end()) {
                out.push_back(std::move(q)); // not translated: quests() says so
                continue;
            }
            const std::vector<std::string>& states = quest->second.sourceStates;
            if (!quest->second.hasSourceStates) {
                q.unnamed = "world-map.json gives no source_states, so REOSERV's state index " +
                            std::to_string(p.state) + " names no state";
            } else if (p.state < 0 || p.state >= static_cast<long long>(states.size())) {
                q.unnamed = "state index " + std::to_string(p.state) + " is past the source quest's " +
                            std::to_string(states.size()) + " states";
            } else {
                q.stateName = states[static_cast<std::size_t>(p.state)];
                if (quest->second.states.count(q.stateName) != 0) {
                    q.npcKills = npcKills(p, key, "quest " + std::to_string(p.questId));
                    q.playerKills = p.playerKills;
                }
            }
            out.push_back(std::move(q));
        }
        return out;
    }

    // The kills npc_kills holds ({"npc id": kills, ...}, update.rs) when it names one NPC; -1 for more than one, 0 for
    // none.
    long long npcKills(const Progress& p, const std::string& key, const std::string& where)
    {
        if (tools::Trim(p.npcKills).empty()) {
            return 0;
        }
        JsonValue kills;
        try {
            kills = ParseJson(p.npcKills);
        } catch (const JsonError&) {
            issue("quest_counter_reset", "characters", key, "quest",
                  where + ": its npc_kills is not JSON: counts start at 0");
            return 0;
        }
        if (kills.kind != JsonValue::Kind::Object || kills.members.empty()) {
            return 0;
        }
        if (kills.members.size() > 1) {
            return -1;
        }
        const JsonValue& n = kills.members.begin()->second;
        return n.kind == JsonValue::Kind::Number ? std::max<long long>(0, n.number) : 0;
    }

    std::map<long long, Guild> guildById_;
    std::map<long long, std::string> accountName_; // REOSERV account id -> its name as the source has it
    std::set<long long> bannedAccounts_;
    std::map<long long, Entries> inventory_;
    std::map<long long, Entries> bank_;
    std::map<long long, Entries> spells_;
    std::map<long long, std::vector<Progress>> quests_;
};

} // namespace

} // namespace detail

Converted ConvertReoserv(const Source& source, const Options& options, Report& report)
{
    return detail::ReoservConverter(source, options, report).run();
}

} // namespace verity::import
