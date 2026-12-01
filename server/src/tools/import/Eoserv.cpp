#include "tools/import/Eoserv.h"

#include "db/ImportTables.h"
#include "db/PasswordStore.h"
#include "security/ImportedPassword.h"
#include "tools/import/Convert.h"
#include "verity/tools/Fingerprint.h"
#include "verity/tools/Json.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace verity::import {

using tools::JsonError;
using tools::JsonValue;
using tools::ParseJson;

namespace {

using detail::ConverterBase;
using detail::date;
using detail::kNameWidth;
using detail::nameKey;
using detail::number;
using detail::QuestProgress;
using detail::text;
using detail::toInt;
using detail::toText;

// ---- the conversion: EOSERV and etheos ---------------------------------------------------------------------------

class Converter : ConverterBase {
public:
    Converter(const Source& source, const Options& options, Report& report)
        : ConverterBase(source, options, report, source.textEncoding == "utf-8")
    {
    }

    Converted run()
    {
        if (options_.seoseCompat) {
            // EOSERV hashes seose_str_hash(password) in place of the password (extra/seose_compat.cpp): no source
            // value can be checked against what a player types to the original, so none is carried (2.4)
            issue("password_reset_required", "", "", "SeoseCompat",
                  "the source's server.ini sets SeoseCompat = yes: its passwords are stored in the Seose-compatible "
                  "form, which 1.3.0 does not carry, so every account needs a new password (verity-dbtool "
                  "set-password)");
        }
        guilds();
        accounts();
        bans();
        characters();
        notCarriedTables({"accounts", "characters", "guilds", "bans"});
        return std::move(out_);
    }

private:
    // -- guilds (1.4)
    void guilds()
    {
        Count& count = report_.counts["guilds"];
        const Table* t = source_.table("guilds");
        if (t == nullptr) {
            return;
        }
        long long ident = 0;
        TakenNames takenTags;
        TakenNames takenNames;
        for (const Row* sourceRow : ordered(*t, {"created", "tag"})) {
            const Row& r = *sourceRow;
            ++count.read;
            const std::string tag = tools::Trim(toText(get(*t, r, "tag")));
            const std::string key = "tag=" + tag;
            std::string name = clientText(get(*t, r, "name"), "guilds", key, "name");
            const auto tagTaken = nameTaken(takenTags, tag, 3);
            const auto nameTakenWhy = tagTaken ? std::nullopt : nameTaken(takenNames, name, 24);
            if (tagTaken || nameTakenWhy) {
                issue("duplicate_name", "guilds", key, tagTaken ? "tag" : "name", tagTaken ? *tagTaken : *nameTakenWhy);
                ++count.skipped;
                continue;
            }
            takeName(takenTags, tag, 3, tag);
            takeName(takenNames, name, 24, toText(get(*t, r, "name")));
            guildNames_[nameKey(tag)] = fit(name, 24, "guilds", key, "name");
            TargetRow row;
            row.emplace_back("ident", number(++ident));
            row.emplace_back("tag", text(fit(tag, 3, "guilds", key, "tag")));
            row.emplace_back("name", text(guildNames_[nameKey(tag)]));
            row.emplace_back("description",
                             text(fit(clientText(get(*t, r, "description"), "guilds", key, "description"), 240,
                                      "guilds", key, "description")));
            row.emplace_back("money", number(clamp(intOf(*t, r, "bank"), 0, 2147483647, "guilds", key, "bank")));
            row.emplace_back("signup", date(intOf(*t, r, "created")));
            // EOSERV src/guild.cpp: "r1,r2,...,r9," (the ranks after the founder's)
            std::vector<std::string> ranks;
            std::istringstream parts(clientText(get(*t, r, "ranks"), "guilds", key, "ranks"));
            std::string rank;
            while (std::getline(parts, rank, ',')) {
                ranks.push_back(rank);
            }
            for (int i = 0; i < 9; ++i) {
                const std::string column = "rank" + std::to_string(i + 1);
                const std::string value =
                    static_cast<std::size_t>(i) < ranks.size() ? ranks[static_cast<std::size_t>(i)] : std::string();
                row.emplace_back(column, text(fit(value, 16, "guilds", key, column)));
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
        if (t == nullptr) {
            return;
        }
        TakenNames seen;
        long long ident = 0;
        for (const Row* sourceRow : ordered(*t, {"created", "username"})) {
            const Row& r = *sourceRow;
            ++count.read;
            const std::string username = toText(get(*t, r, "username"));
            const std::string key = "name=" + username;
            const std::string account =
                OriginalSanitize(clientText(get(*t, r, "username"), "accounts", key, "username"));
            const std::string k = nameKey(account);
            if (const auto taken = nameTaken(seen, account, kNameWidth)) {
                issue("duplicate_name", "accounts", key, "username", *taken);
                ++count.skipped;
                continue;
            }
            takeName(seen, account, kNameWidth, username);
            ++ident;
            accountIdent_[k] = ident;
            accountCreated_[ident] = intOf(*t, r, "created");
            TargetRow row;
            row.emplace_back("ident", number(ident));
            const std::string stored = fit(account, kNameWidth, "accounts", key, "username");
            row.emplace_back("account", text(stored));
            row.emplace_back("password", text(""));
            row.emplace_back("realname",
                             text(fit(OriginalSanitize(clientText(get(*t, r, "fullname"), "accounts", key, "fullname")),
                                      64, "accounts", key, "fullname")));
            row.emplace_back("location",
                             text(fit(OriginalSanitize(clientText(get(*t, r, "location"), "accounts", key, "location")),
                                      64, "accounts", key, "location")));
            row.emplace_back("email",
                             text(fit(OriginalSanitize(clientText(get(*t, r, "email"), "accounts", key, "email")), 64,
                                      "accounts", key, "email")));
            row.emplace_back("type", text(""));
            row.emplace_back("signup", date(intOf(*t, r, "created")));
            row.emplace_back("lastvisit", date(intOf(*t, r, "lastused")));
            row.emplace_back("serial_c",
                             text(fit(OriginalSanitize(clientText(get(*t, r, "computer"), "accounts", key, "computer")),
                                      32, "accounts", key, "computer")));
            const std::string hdid = tools::Trim(toText(get(*t, r, "hdid")));
            row.emplace_back("serial_h", text(fit(hdid, 32, "accounts", key, "hdid")));
            accountsByHdid_[hdid].push_back(account);
            std::string ip = tools::Trim(toText(get(*t, r, "lastip")));
            if (ip.empty()) {
                ip = tools::Trim(toText(get(*t, r, "regip")));
            }
            row.emplace_back("ipaddress", text(fit(ip, 15, "accounts", key, "lastip")));
            row.emplace_back("banned", number(0));
            out_.accounts.push_back(std::move(row));
            ++count.written;
            password(ident, stored, clientText(get(*t, r, "username"), "accounts", key, "username"), key, *t, r);
        }
    }

    // `account` is the name the account is stored under, which a player logs in with; `hashed` the name the source
    // server hashed the password over, as the client sent it (EOSERV World::LoginCheck, etheos SaltPassword).
    void password(long long ident, const std::string& account, const std::string& hashed, const std::string& key,
                  const Table& t, const Row& r)
    {
        const std::string stored = tools::Trim(toText(get(t, r, "password")));
        const long long version = t.has("password_version") ? intOf(t, r, "password_version", 1) : 1;
        // etheos HashFunc: 1 is SHA-256 (EOSERV's only kind), 2 is bcrypt.
        constexpr long long kSha256 = 1;
        constexpr long long kBcrypt = 2;
        std::string why;
        if (tools::Lower(account) != tools::Lower(hashed)) {
            why = "the account is stored as " + reportText(account) +
                  ", not as the source server hashed its password over, so the carried value can never match";
        } else if (options_.seoseCompat) {
            why = "the password was stored in the Seose-compatible form (SeoseCompat = yes), which 1.3.0 does not "
                  "carry";
        } else if (version == kSha256) {
            if (!security::IsSha256Hex(stored)) {
                why = "the stored value is not a SHA-256 hex digest";
            }
        } else if (version == kBcrypt) {
            if (!security::IsBcrypt(stored)) {
                why = "the stored value is not a bcrypt hash ($2a$, $2b$ or $2y$)";
            } else if (!security::BcryptCarries(options_.salt, account)) {
                why = "PasswordSalt and the account name fill the 72 bytes bcrypt reads, so the source server accepted "
                      "any password for this account";
            } else if (const std::string cost = security::CarriedCostTooHigh(stored); !cost.empty()) {
                why = "the stored value asks too much of a login: " + cost;
            }
        } else {
            why = "etheos password_version " + std::to_string(version) + " is not a kind etheos makes";
        }
        if (why.empty() && options_.salt.size() > db::kImportPasswordColumnBytes) {
            why = "PasswordSalt is " + std::to_string(options_.salt.size()) + " bytes, more than the " +
                  std::to_string(db::kImportPasswordColumnBytes) + " endl_import_passwords.salt holds";
        }
        if (!why.empty()) {
            issue("password_reset_required", "accounts", key, "password",
                  why + "; set a password with verity-dbtool set-password");
            ++report_.passwords["reset_required"];
            return;
        }
        ImportedPassword p;
        p.ident = ident;
        p.salt = options_.salt;
        p.source = stored;
        if (version == kBcrypt) {
            // Slow and salted already: kept as it is (security/ImportedPassword.h).
            p.scheme = security::kSchemeEtheosBcrypt;
            p.stored = stored;
        } else {
            p.scheme = security::kSchemeEoservSha256;
            switch (options_.passwordValues) {
            case PasswordValues::Wrapped:
                p.stored = security::WrapEoservSha256(stored, options_.policy);
                break;
            case PasswordValues::Placeholder:
                p.stored = security::EoservSha256Placeholder(options_.policy);
                break;
            case PasswordValues::Counted:
                break;
            }
        }
        ++report_.passwords[p.scheme];
        out_.passwords.push_back(std::move(p));
    }

    // -- bans (1.6)
    void bans()
    {
        Count& count = report_.counts["bans"];
        const Table* t = source_.table("bans");
        if (t == nullptr) {
            return;
        }
        long long ident = 0;
        for (const Row* sourceRow : ordered(*t, {"username", "ip", "hdid", "expires"})) {
            const Row& r = *sourceRow;
            ++count.read;
            const long long ip = intOf(*t, r, "ip");
            const Value hdidValue = get(*t, r, "hdid");
            const std::string username = tools::Trim(toText(get(*t, r, "username")));
            const std::string setter = tools::Trim(toText(get(*t, r, "setter")));
            const long long expires = intOf(*t, r, "expires");
            const bool hasIp = ip != 0;
            const bool hasHdid = intOf(*t, r, "hdid") != 0;
            std::string key = username.empty() ? std::string() : "username=" + username;
            if (hasIp) {
                key += std::string(key.empty() ? "" : " ") + "ip=" + dotted(ip);
            }
            if (hasHdid) {
                key += std::string(key.empty() ? "" : " ") + "hdid=" + tools::Trim(*hdidValue);
            }
            if (expires != 0) {
                if (expires <= options_.now) {
                    issue("ban_expired_skipped", "bans", key, "expires", "ran out before the import");
                } else {
                    issue("ban_timed_not_carried", "bans", key, "expires",
                          "runs until Unix time " + std::to_string(expires) +
                              "; the original's ban rows have no end date (ban again by hand if wanted)");
                }
                ++count.skipped;
                continue;
            }
            bool carried = false;
            if (!username.empty()) {
                const auto at = accountIdent_.find(nameKey(OriginalSanitize(username)));
                if (at != accountIdent_.end()) {
                    bannedAccounts_.insert(at->second);
                    carried = true;
                }
            }
            if (hasIp) {
                TargetRow row;
                row.emplace_back("ident", number(++ident));
                row.emplace_back("bandate", date(options_.now));
                row.emplace_back("permanent", number(1));
                row.emplace_back("executor", text(fit(OriginalSanitize(setter), 16, "bans", key, "setter")));
                row.emplace_back("ipaddress", text(dotted(ip)));
                row.emplace_back("serial_h",
                                 text(hasHdid ? fit(tools::Trim(*hdidValue), 32, "bans", key, "hdid") : ""));
                row.emplace_back("reason", text(""));
                out_.banlist.push_back(std::move(row));
                carried = true;
            } else if (hasHdid) {
                const std::string hdid = tools::Trim(*hdidValue);
                std::string detail = "hdid " + hdid + ", set by " +
                                     (setter.empty() ? std::string("(nobody named)") : setter) +
                                     ": the original's ban rows need an ip; accounts made from that hdid: ";
                const auto& matching = accountsByHdid_[hdid];
                if (matching.empty()) {
                    detail += "none";
                }
                for (std::size_t i = 0; i < matching.size(); ++i) {
                    detail += (i > 0 ? ", " : "") + matching[i];
                }
                issue("ban_hdid_not_carried", "bans", key, "hdid", detail);
            }
            if (carried) {
                ++count.written;
            } else {
                ++count.skipped;
            }
        }
        for (auto& row : out_.accounts) {
            if (bannedAccounts_.count(std::stoll(*row[0].second)) != 0) {
                for (auto& [column, value] : row) {
                    if (column == "banned") {
                        value = number(1);
                    }
                }
            }
        }
    }

    // EOSERV packs an ip with its first part in the high byte (src/socket.cpp).
    static std::string dotted(long long packed)
    {
        const auto u = static_cast<std::uint32_t>(packed);
        return std::to_string((u >> 24U) & 0xFFU) + "." + std::to_string((u >> 16U) & 0xFFU) + "." +
               std::to_string((u >> 8U) & 0xFFU) + "." + std::to_string(u & 0xFFU);
    }

    // -- characters (1.3)
    void characters()
    {
        Count& count = report_.counts["characters"];
        const Table* t = source_.table("characters");
        if (t == nullptr) {
            return;
        }
        TakenNames seen;
        std::map<long long, int> perAccount;
        long long ident = 0;
        for (const Row* sourceRow : ordered(*t, {"created", "name"})) {
            const Row& r = *sourceRow;
            ++count.read;
            const std::string sourceName = toText(get(*t, r, "name"));
            const std::string key = "name=" + sourceName;
            const std::string name = OriginalSanitize(clientText(get(*t, r, "name"), "characters", key, "name"));
            const Value accountValue = get(*t, r, "account");
            const auto owner =
                accountValue ? accountIdent_.find(nameKey(OriginalSanitize(*accountValue))) : accountIdent_.end();
            if (owner == accountIdent_.end()) {
                issue("character_orphaned", "characters", key, "account",
                      accountValue ? "its account " + *accountValue + " is not in accounts" : "its account is NULL");
                ++count.skipped;
                continue;
            }
            if (!takeCharacterName(seen, perAccount, owner->second, name, sourceName, key, "account", count)) {
                continue;
            }
            TargetRow row;
            row.emplace_back("ident", number(++ident));
            row.emplace_back("ident_account", number(owner->second));
            character(*t, r, key, row);
            row.emplace_back("name", text(fit(name, kNameWidth, "characters", key, "name")));
            row.emplace_back("signup", date(accountCreated_[owner->second]));
            row.emplace_back("online", number(0));
            out_.characters.push_back(std::move(row));
            ++count.written;
        }
        reportBaseStats(count.written);
    }

    // EOSERV's and etheos's names of the columns REOSERV keeps alike
    static constexpr CharacterColumns kColumns{"admin",      "exp",         "hairstyle",
                                               "haircolor",  "goldbank",    "bankmax",
                                               "statpoints", "skillpoints", {"str", "wis", "int", "agi", "con", "cha"}};

    void character(const Table& t, const Row& r, const std::string& key, TargetRow& row)
    {
        const char* table = "characters";
        auto put = [&](const char* column, Value v) { row.emplace_back(column, std::move(v)); };
        auto intOf = [&](const char* column) { return this->intOf(t, r, column); };
        // guild (1.3, 1.4)
        const std::string tag = tools::Trim(toText(get(t, r, "guild")));
        std::string guildName;
        long long rank = 0;
        std::string rankName;
        std::string guildTag;
        if (!tag.empty()) {
            const auto g = guildNames_.find(nameKey(tag));
            if (g == guildNames_.end()) {
                issue("guild_missing", table, key, "guild", "the guild " + tag + " is not in guilds: left out");
            } else {
                guildTag = tag;
                guildName = g->second;
                rank = intOf("guild_rank");
                if (rank == 0) {
                    rank = 1; // EOSERV's founder is rank 0, the original's leader rank 1
                }
                rank = clamp(rank, 1, 9, table, key, "guild_rank");
                rankName = fit(clientText(get(t, r, "guild_rank_string"), table, key, "guild_rank_string"), 16, table,
                               key, "guild_rank_string");
            }
        }
        put("ident_guild", text(guildTag));
        put("ident_rank", number(rank));
        putClassAndPrivilege(t, r, key, kColumns, row);
        put("citizenship", number(home(t, r, key)));
        put("partner",
            text(fit(OriginalSanitize(tools::Trim(toText(get(t, r, "partner")))), 16, table, key, "partner")));
        put("title", text(fit(clientText(get(t, r, "title"), table, key, "title"), 16, table, key, "title")));
        put("guild", text(guildName));
        put("rank", text(rankName));
        putLevelAndStats(t, r, key, kColumns, row);
        paperdoll(t, r, key, row);
        const auto [inv1, inv2] = blob(list(t, r, key, "inventory", true, "eif"), key, "inventory");
        put("invblob", text(inv1));
        put("invblob2", text(inv2));
        const auto [bank1, bank2] = blob(list(t, r, key, "bank", false, "eif"), key, "bank");
        put("invblob3", text(bank1));
        put("invblob4", text(bank2));
        const auto [skill1, skill2] = blob(list(t, r, key, "spells", false, "esf"), key, "spells");
        put("skillblob", text(skill1));
        put("skillblob2", text(skill2));
        put("skillblob3", text(""));
        const QuestColumns columns = quests(questProgress(toText(get(t, r, "quest"))), key, "quest");
        put("questblob", text(columns.history1));
        put("questblob2", text(columns.history2));
        put("questcache", text(columns.cache));
        put("sitting", number(clamp(intOf("sitting"), 0, 2, table, key, "sitting")));
        // what the original has no place for (13)
        reportFianceAndHidden(t, r, key);
        if (intOf("nointeract") != 0) {
            issue("field_dropped", table, key, "nointeract", "the original has no no-interact flag");
        }
        if (!tools::Trim(toText(get(t, r, "vars"))).empty()) {
            issue("field_dropped", table, key, "vars", "the original has no quest variables");
        }
    }

    // 6.3: EOSERV's quest column as the quests ConverterBase::quests writes. EOSERV and etheos write each quest as
    // "id,state,{key=value,...};" (QuestSerialize, character.cpp), the state by its name, lower case; an older save
    // has "id,state;" or a progress that is not "{...}", which they read as no progress (QuestUnserialize).
    //
    // End sets the state "end": an ended quest, the original's history. Reset with a daily count and ResetDaily set
    // "done" (Quest_Context::DoAction, quest.cpp): finished but not ended, which EOSERV starts again, and so does the
    // original, as the quest is neither active nor in its history. Any other state is an active quest. Its progress
    // counts "killednpcs/ID" (the original's KilledNpcs counter), "killedplayers", and "useditem/ID", "usedspell/ID",
    // "r", "c" and "d", which the original has no counter for.
    static std::vector<QuestProgress> questProgress(const std::string& column)
    {
        std::vector<QuestProgress> out;
        std::stringstream parts(column);
        std::string part;
        while (std::getline(parts, part, ';')) {
            const std::size_t comma = part.find(',');
            if (comma == std::string::npos) {
                continue; // QuestUnserialize skips it too
            }
            QuestProgress q;
            q.questId = toInt(tools::Trim(part.substr(0, comma)));
            const std::size_t next = part.find(',', comma + 1);
            const std::string state = tools::Lower(
                tools::Trim(part.substr(comma + 1, next == std::string::npos ? std::string::npos : next - comma - 1)));
            const std::string progress = next == std::string::npos ? "" : tools::Trim(part.substr(next + 1));
            if (state == "end") {
                q.kind = QuestProgress::Kind::Ended;
            } else if (state == "done") {
                q.kind = QuestProgress::Kind::Restarts;
            } else if (state.empty()) {
                q.unnamed = "it has no state";
            } else {
                q.stateName = state;
                readProgress(progress, q);
            }
            out.push_back(std::move(q));
        }
        return out;
    }

    // Quest_Context::SerializeProgress's "{key=value,...}" into the counts the original keeps.
    static void readProgress(const std::string& progress, QuestProgress& q)
    {
        if (progress.size() < 2 || progress.front() != '{' || progress.back() != '}') {
            return;
        }
        std::stringstream pairs(progress.substr(1, progress.size() - 2));
        std::string pair;
        int npcs = 0;
        while (std::getline(pairs, pair, ',')) {
            const std::size_t equals = pair.find('=');
            if (equals == std::string::npos) {
                continue;
            }
            const std::string name = tools::Trim(pair.substr(0, equals));
            const long long value = toInt(tools::Trim(pair.substr(equals + 1)));
            if (value == 0) {
                continue;
            }
            if (name.rfind("killednpcs/", 0) == 0) {
                q.npcKills = ++npcs > 1 ? -1 : value;
            } else if (name == "killedplayers") {
                q.playerKills = value;
            } else {
                q.otherProgress.push_back(name + "=" + std::to_string(value));
            }
        }
    }

    long long home(const Table& t, const Row& r, const std::string& key)
    {
        const std::string name = tools::Lower(tools::Trim(toText(get(t, r, "home"))));
        if (name.empty()) {
            return options_.world.defaultHome;
        }
        const auto it = options_.world.homes.find(name);
        if (it == options_.world.homes.end()) {
            issue("home_unknown", "characters", key, "home",
                  "the home " + name + " is not in world-map.json" + (options_.world.given ? "" : " (none given)") +
                      ": the default inn " + std::to_string(options_.world.defaultHome));
            return options_.world.defaultHome;
        }
        return clamp(it->second, 0, 127, "characters", key, "home");
    }

    void paperdoll(const Table& t, const Row& r, const std::string& key, TargetRow& row)
    {
        // EOSERV Character::EquipLocation order; the accessory is the original's eq_pants (Packets.cpp character load)
        static const char* const columns[15] = {"eq_boots",    "eq_pants",    "eq_gloves",  "eq_belt",
                                                "eq_armor",    "eq_necklage", "eq_hat",     "eq_shield",
                                                "eq_weapon",   "eq_ring_l",   "eq_ring_r",  "eq_armlet_l",
                                                "eq_armlet_r", "eq_bracer_l", "eq_bracer_r"};
        long long ids[15] = {};
        std::istringstream parts(toText(get(t, r, "paperdoll")));
        std::string part;
        std::size_t i = 0;
        while (i < 15 && std::getline(parts, part, ',')) {
            const long long id = toInt(Value(tools::Trim(part)));
            // EOSERV DollUnserialize discards an id outside 0..65535 and moves on
            ids[i] = id >= 0 && id <= 65535 ? id : 0;
            ++i;
        }
        for (std::size_t k = 0; k < 15; ++k) {
            checkId(ids[k], "eif", key, "paperdoll");
            row.emplace_back(columns[k], number(ids[k]));
        }
    }

    // EOSERV ItemUnserialize / SpellUnserialize: "id,n;" each; an entry EOSERV itself discards (an id outside
    // 1..65535, an amount under 1) is left out the same way.
    std::vector<std::pair<long long, long long>> list(const Table& t, const Row& r, const std::string& key,
                                                      const char* field, bool inventory, const char* pub)
    {
        std::vector<std::pair<long long, long long>> entries;
        std::istringstream parts(toText(get(t, r, field)));
        std::string part;
        while (std::getline(parts, part, ';')) {
            const std::size_t comma = part.find(',');
            if (comma == std::string::npos) {
                continue;
            }
            const long long id = toInt(Value(tools::Trim(part.substr(0, comma))));
            long long n = toInt(Value(tools::Trim(part.substr(comma + 1))));
            if (id < 1 || id > 65535 || n < 1) {
                continue;
            }
            checkId(id, pub, key, field);
            if (inventory && id == 1 && n > 2000000) {
                // the original's load holds a stack of gold to 2000000 (Packets.cpp, the welcome's inventory)
                n = clamp(n, 1, 2000000, "characters", key, std::string(field) + " gold");
            }
            n = clamp(n, 1, 2147483647, "characters", key, field);
            entries.emplace_back(id, n);
        }
        return entries;
    }

    std::map<std::string, std::string> guildNames_; // tag key -> the name written
    std::map<std::string, long long> accountIdent_; // name key -> ident
    std::map<long long, long long> accountCreated_; // ident -> created
    std::map<std::string, std::vector<std::string>> accountsByHdid_;
    std::set<long long> bannedAccounts_;
};

} // namespace

// ---- public ------------------------------------------------------------------------------------------------------

namespace {

// One entry of world-map.json's quests (14.1): {"id", "version", "states", "counters"[, "source_states"]}.
WorldQuest readQuest(const std::string& path, const std::string& where, const JsonValue& entry)
{
    auto bad = [&](const std::string& what) { return SourceError(path + ": " + where + what); };
    if (entry.kind != JsonValue::Kind::Object) {
        throw bad(" is not an object");
    }
    WorldQuest quest;
    auto numberOf = [&](const char* key, long long& out) {
        const JsonValue* v = entry.find(key);
        if (v == nullptr || v->kind != JsonValue::Kind::Number) {
            throw bad(std::string(".") + key + " is not a number");
        }
        out = v->number;
    };
    numberOf("id", quest.id);
    numberOf("version", quest.version);
    auto indexes = [&](const char* key, std::map<std::string, int>& out) {
        const JsonValue* v = entry.find(key);
        if (v == nullptr) {
            return;
        }
        if (v->kind != JsonValue::Kind::Object) {
            throw bad(std::string(".") + key + " is not an object");
        }
        for (const auto& [name, index] : v->members) {
            if (index.kind != JsonValue::Kind::Number) {
                throw bad(std::string(".") + key + "." + name + " is not a number");
            }
            out[tools::Lower(name)] = static_cast<int>(index.number);
        }
    };
    indexes("states", quest.states);
    indexes("counters", quest.counters);
    if (const JsonValue* order = entry.find("source_states"); order != nullptr) {
        if (order->kind != JsonValue::Kind::Array) {
            throw bad(".source_states is not a list");
        }
        quest.hasSourceStates = true;
        for (const JsonValue& name : order->items) {
            if (name.kind != JsonValue::Kind::String) {
                throw bad(".source_states holds something other than a state name");
            }
            quest.sourceStates.push_back(tools::Lower(name.text));
        }
    }
    return quest;
}

} // namespace

WorldMap ReadWorldMap(const std::string& path)
{
    std::string text;
    try {
        text = tools::ReadFile(path);
    } catch (const std::runtime_error&) {
        throw SourceError("cannot read the world map " + path);
    }
    JsonValue doc;
    try {
        doc = ParseJson(text);
    } catch (const JsonError& e) {
        throw SourceError(path + ": " + e.what());
    }
    const JsonValue* format = doc.find("format");
    if (format == nullptr || format->kind != JsonValue::Kind::Number || format->number != 1) {
        throw SourceError(path + ": not a world-map.json of format 1 (14.1)");
    }
    WorldMap map;
    map.given = true;
    if (const JsonValue* d = doc.find("default_home"); d != nullptr && d->kind == JsonValue::Kind::Number) {
        map.defaultHome = static_cast<int>(d->number);
    }
    if (const JsonValue* homes = doc.find("homes"); homes != nullptr && homes->kind == JsonValue::Kind::Object) {
        for (const auto& [name, index] : homes->members) {
            if (index.kind != JsonValue::Kind::Number) {
                std::string problem = path;
                problem.append(": homes.").append(name).append(" is not a number");
                throw SourceError(problem);
            }
            map.homes[tools::Lower(name)] = static_cast<int>(index.number);
        }
    }
    if (const JsonValue* quests = doc.find("quests"); quests != nullptr && quests->kind == JsonValue::Kind::Object) {
        map.quests = quests->members.size();
        for (const auto& [sourceId, entry] : quests->members) {
            long long id = 0;
            try {
                std::size_t used = 0;
                id = std::stoll(sourceId, &used);
                if (used != sourceId.size()) {
                    throw std::invalid_argument(sourceId);
                }
            } catch (const std::exception&) {
                std::string problem = path;
                problem.append(": quests.").append(sourceId).append(" is not a quest id");
                throw SourceError(problem);
            }
            map.questMap[id] = readQuest(path, "quests." + sourceId, entry);
        }
    }
    if (const JsonValue* pubs = doc.find("pub_counts"); pubs != nullptr && pubs->kind == JsonValue::Kind::Object) {
        for (const auto& [kind, n] : pubs->members) {
            if (n.kind == JsonValue::Kind::Number) {
                map.pubCounts[kind] = n.number;
            }
        }
    }
    return map;
}

bool DetectSchema(const Source& source, const std::string& requestedKind, Report& report)
{
    const Table* accounts = source.table("accounts");
    const Table* characters = source.table("characters");
    if (source.table("account") != nullptr ||
        (accounts != nullptr && (accounts->has("password_hash") || accounts->has("name")))) {
        return detail::DetectReoserv(source, requestedKind, report);
    }
    if (accounts == nullptr || characters == nullptr) {
        report.add(Issue{"schema_unknown",
                         "",
                         "",
                         "",
                         "no accounts and characters tables: not an EOSERV or etheos "
                         "database",
                         {}});
        return false;
    }
    // A table read from an empty CSV file has no rows and no known columns: nothing of it to check.
    auto lacks = [](const Table* table, const char* column) { return !table->columns.empty() && !table->has(column); };
    for (const char* column :
         {"username", "password", "fullname", "location", "email", "computer", "hdid", "regip", "created"}) {
        if (lacks(accounts, column)) {
            report.add(Issue{
                "schema_unknown", "accounts", "", column, "the accounts table has no " + std::string(column), {}});
            return false;
        }
    }
    for (const char* column :
         {"name",       "account",     "title",  "home",    "admin",     "class",     "gender", "race",
          "hairstyle",  "haircolor",   "map",    "x",       "y",         "direction", "level",  "exp",
          "hp",         "tp",          "str",    "int",     "wis",       "agi",       "con",    "cha",
          "statpoints", "skillpoints", "karma",  "sitting", "bankmax",   "goldbank",  "usage",  "inventory",
          "bank",       "paperdoll",   "spells", "guild",   "guild_rank"}) {
        if (lacks(characters, column)) {
            report.add(Issue{
                "schema_unknown", "characters", "", column, "the characters table has no " + std::string(column), {}});
            return false;
        }
    }
    const bool etheos = accounts->has("password_version") || (accounts->columns.empty() && requestedKind == "etheos");
    const std::string kind = etheos ? "etheos" : "eoserv";
    if (!requestedKind.empty() && requestedKind != kind) {
        report.sourceKind = kind;
        report.note = "--source " + requestedKind + " was given, but this is an " + kind + " database";
        return false;
    }
    report.sourceKind = kind;
    if (etheos) {
        report.sourceSchema = "etheos-0.7.1";
    } else if (characters->has("hidden")) {
        report.sourceSchema = "eoserv-0.7.0";
    } else if (characters->has("quest")) {
        report.sourceSchema = "eoserv-0.5.3";
    } else {
        report.sourceSchema = "eoserv-0.5.2";
    }
    return true;
}

Converted Convert(const Source& source, const Options& options, Report& report)
{
    // a source whose accounts table is there but empty (a dump made with --no-data, an export that lost its rows)
    // imports nothing: a loss the operator accepts, never a quiet success
    if (const Table* accounts = source.table("accounts");
        accounts != nullptr && !accounts->columns.empty() && accounts->rows.empty()) {
        report.add(Issue{"source_empty",
                         "accounts",
                         "",
                         "",
                         "the source's accounts table has no rows: the import would write none (a dump made with "
                         "--no-data, or of another database?)",
                         {}});
    }
    if (report.sourceKind == "reoserv") {
        return ConvertReoserv(source, options, report);
    }
    return Converter(source, options, report).run();
}

std::string Fingerprint(const Source& source, const std::string& options)
{
    tools::Fingerprint fingerprint;
    for (const auto& [name, table] : source.tables) {
        fingerprint.table(name);
        for (const auto& c : table.columns) {
            fingerprint.column(c);
        }
        for (const auto& row : table.rows) {
            fingerprint.row();
            for (const auto& v : row) {
                fingerprint.value(v);
            }
        }
    }
    return fingerprint.finish(options);
}

std::string OriginalSanitize(const std::string& text)
{
    static const std::string removed = "'%[*](,)&{#}\":;=/\\";
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (removed.find(c) != std::string::npos || u == 0xC8 || u == 0xFF) {
            continue;
        }
        out += static_cast<char>(std::tolower(u));
    }
    return out;
}

BaseStats LevelBase(int level)
{
    BaseStats b{10, 10, 20};
    for (int l = 1; l <= level; ++l) {
        const int randomPart = l % 2 == 0 ? 1 : 0; // random(2), 0 or 1: 1 on every second level
        b.hp = std::min(64000, b.hp + 2 + randomPart + l / 10);
        b.tp = std::min(64000, b.tp + 2 + randomPart);
        b.sp = std::min(64000, b.sp + 1 + l / 20);
    }
    return b;
}

std::pair<std::string, std::string> OriginalBlob(const std::vector<std::pair<long long, long long>>& entries,
                                                 std::vector<std::pair<long long, long long>>& lost)
{
    std::string blob;
    std::size_t kept = 0;
    for (; kept < entries.size(); ++kept) {
        const std::string entry =
            std::to_string(entries[kept].first) + ":" + std::to_string(entries[kept].second) + ":";
        if (blob.size() + entry.size() + 3 > 510) {
            break;
        }
        blob += entry;
    }
    for (std::size_t i = kept; i < entries.size(); ++i) {
        lost.push_back(entries[i]);
    }
    blob += "EOF";
    if (blob.size() <= 255) {
        return {blob, ""};
    }
    return {blob.substr(0, 255), blob.substr(255)};
}

void WriteConverted(db::Connection& target, const Converted& rows)
{
    auto insert = [&](const char* table, const std::vector<TargetRow>& list) {
        for (const auto& row : list) {
            std::string columns;
            std::string values;
            for (const auto& [column, value] : row) {
                columns += (columns.empty() ? "" : ",") + column;
                values += (values.empty() ? "" : ",") + db::MysqlLiteral(value, db::FieldKind::Text);
            }
            std::string sql = "INSERT INTO ";
            sql.append(table).append(" (").append(columns).append(") VALUES (").append(values).append(")");
            target.exec(sql);
        }
    };
    insert("endl_guilds", rows.guilds);
    insert("endl_accounts", rows.accounts);
    insert("endl_characters", rows.characters);
    insert("endl_banlist", rows.banlist);
    for (const auto& p : rows.passwords) {
        target.exec("INSERT INTO endl_import_passwords (ident_account, scheme, salt, stored) VALUES (" +
                    std::to_string(p.ident) + "," + db::MysqlLiteral(p.scheme, db::FieldKind::Text) + "," +
                    db::MysqlLiteral(p.salt, db::FieldKind::Text) + "," +
                    db::MysqlLiteral(p.stored, db::FieldKind::Text) + ")");
    }
}

} // namespace verity::import
