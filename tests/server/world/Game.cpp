#include "world/Game.h"

#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"
#include "db/Database.h"

#include <gtest/gtest.h>

namespace verity::test {

namespace {

std::string brk()
{
    return std::string(1, static_cast<char>(eo::kBreak));
}

int number(const std::string& data, std::size_t at, std::size_t width)
{
    return at + width <= data.size() ? static_cast<int>(eo::DecodeNumber(data.substr(at, width))) : -1;
}

// A statement on the world's database through the port's own SQLite connection, which registers the collation and
// the MySQL functions the schema's triggers call (src/db/Sqlite.cpp).
void exec(World& world, const std::string& sql)
{
    try {
        auto db = db::MakeSqliteConnection(world.database().string());
        db->open();
        db->exec(sql);
    } catch (const std::exception& e) {
        ADD_FAILURE() << sql << ": " << e.what();
    }
}

// A MySQL string literal (the port reads the MySQL dialect: a backslash and a quote are escaped, as SqlText does).
std::string quoted(const std::string& value)
{
    std::string out = "'";
    for (char ch : value) {
        if (ch == '\\' || ch == '\'') {
            out += '\\';
        }
        out += ch;
    }
    return out + "'";
}

// Each joined player its own address: the original takes at most MaxClones (2) connections from one.
std::string nextAddress()
{
    static int n = 0;
    ++n;
    return "10.7." + std::to_string(n / 250) + "." + std::to_string(n % 250 + 1);
}

} // namespace

void Place(World& world, int characterId, const std::map<std::string, std::string>& columns)
{
    std::string set;
    for (const auto& [column, value] : columns) {
        set += (set.empty() ? "" : ", ") + column + " = " + quoted(value);
    }
    exec(world, "UPDATE endl_characters SET " + set + " WHERE ident = " + std::to_string(characterId));
}

void InsertCharacter(World& world, const std::string& account, const std::map<std::string, std::string>& row)
{
    std::string names = "ident_account";
    std::string values = "(SELECT ident FROM endl_accounts WHERE account = '" + account + "')";
    for (const auto& [column, value] : row) {
        names += ", " + column;
        values += ", " + quoted(value);
    }
    exec(world, "INSERT INTO endl_characters (" + names + ") VALUES (" + values + ")");
}

std::string Column(World& world, int characterId, const std::string& column)
{
    try {
        auto db = db::MakeSqliteConnection(world.database().string());
        db->open();
        const auto result =
            db->query("SELECT " + column + " FROM endl_characters WHERE ident = " + std::to_string(characterId));
        if (!result->rows.empty() && !result->rows[0].empty()) {
            const auto& cell = result->rows[0][0];
            if (cell) {
                return *cell;
            }
        }
    } catch (const std::exception& e) {
        ADD_FAILURE() << column << ": " << e.what();
    }
    return {};
}

bool EnterGame(Client& c, int characterId)
{
    c.send(OP_PLAY, AC_REQUEST, eo::EncodeNumber(static_cast<unsigned long>(characterId), 4));
    const Packet selected = c.expect(OP_PLAY, AC_RESULT);
    if (number(selected.data, 0, 2) != 1) {
        ADD_FAILURE() << "select refused: " << eo::Hex(selected.data);
        return false;
    }
    const int welcome = number(selected.data, 2, 2);
    c.send(OP_PLAY, AC_PLAY,
           eo::EncodeNumber(static_cast<unsigned long>(welcome), 3) +
               eo::EncodeNumber(static_cast<unsigned long>(characterId), 4));
    const Packet entered = c.expect(OP_PLAY, AC_RESULT);
    if (number(entered.data, 0, 2) != 2) {
        ADD_FAILURE() << "enter refused: " << eo::Hex(entered.data);
        return false;
    }
    return true;
}

InGame Join(World& world, const std::string& label, const std::map<std::string, std::string>& columns, int major,
            int minor, int patch)
{
    const std::string account = "walk" + label;
    const std::string name = "walker" + label;
    Client& c = world.connect(nextAddress());
    c.init(major, minor, patch);
    EXPECT_EQ(CreateAccount(world, c, {account}), AccountReply_Created) << account;
    world.settle(); // the account's INSERT is queued: it is in the database once the queue is empty
    // The character is written before the login, which reads the account's characters (verity-flow walk reconnects
    // between two logins, which here would wait out the closed connection's removal): the columns of the server's
    // own INSERT (Packets.cpp, the character create), the test's over them.
    std::map<std::string, std::string> row{
        {"ident_guild", "0"}, {"ident_class", "1"}, {"name", name},     {"signup", "2007-01-01"}, {"gender", "1"},
        {"hairmodal", "2"},   {"haircolor", "1"},   {"skincolor", "1"}, {"nav_map", "1"},         {"nav_x", "1"},
        {"nav_y", "1"},       {"hp_max", "10"},     {"hp_now", "10"},   {"mp_max", "10"},         {"mp_now", "10"},
        {"sp_max", "20"},     {"clientusge", "0"},  {"money_bank", "0"}};
    for (const auto& [column, value] : columns) {
        row[column] = value;
    }
    InsertCharacter(world, account, row);
    const LoginResult login = Login(c, account, "secret1");
    EXPECT_EQ(login.code, LoginReply_Ok) << account;
    const std::optional<int> id = IdInList(login.data, name);
    EXPECT_TRUE(id.has_value()) << name << " is not in the login's list: " << eo::Hex(login.data);
    EXPECT_TRUE(EnterGame(c, id.value_or(0))) << name;
    c.during(kActionGapTicks); // the welcome's packets; entering counts as an action
    return {&c, id.value_or(0), name};
}

std::string ActionClock()
{
    const long long hundredths = (WorldClockMs() / 10) % (24LL * 3600 * 100);
    return eo::EncodeNumber(static_cast<unsigned long>(hundredths), 3);
}

View Refresh(World& world, InGame& p)
{
    p.client->during(1);
    p.client->send(OP_REFRESH, AC_REQUEST, brk());
    const Packet reply = p.client->expect(OP_REFRESH, AC_RESULT);
    const std::string& d = reply.data;
    View view;
    const int count = number(d, 0, 1);
    std::size_t pos = 2;
    for (int i = 0; i < count && pos < d.size(); ++i) {
        const std::size_t end = d.find(static_cast<char>(eo::kBreak), pos);
        if (end == std::string::npos) {
            break;
        }
        const std::string player = d.substr(pos, end - pos);
        pos = end + 1;
        if (player == p.name) {
            view.x = number(d, pos + 4, 2);
            view.y = number(d, pos + 6, 2);
        }
        pos += 47;
    }
    while (pos + 6 <= d.size() && static_cast<unsigned char>(d[pos]) != eo::kBreak) {
        view.npcs[number(d, pos, 1)] = {number(d, pos + 1, 2), number(d, pos + 3, 1), number(d, pos + 4, 1)};
        pos += 6;
    }
    world.tick(kActionGapTicks);
    return view;
}

std::vector<Packet> Step(World& world, InGame& p, int direction, int fromX, int fromY)
{
    const int toX = fromX + kStepX[direction];
    const int toY = fromY + kStepY[direction];
    p.client->send(OP_MOVE, AC_SET,
                   eo::EncodeNumber(static_cast<unsigned long>(direction), 1) + ActionClock() +
                       eo::EncodeNumber(static_cast<unsigned long>(toX), 1) +
                       eo::EncodeNumber(static_cast<unsigned long>(toY), 1));
    (void)world;
    return p.client->during(kActionGapTicks);
}

std::vector<Packet> Swing(World& world, InGame& p, int direction)
{
    p.client->send(OP_ATTACK, AC_DO, eo::EncodeNumber(static_cast<unsigned long>(direction), 1) + ActionClock());
    (void)world;
    return p.client->during(kActionGapTicks);
}

std::vector<Packet> Only(const std::vector<Packet>& packets, int family, int action)
{
    std::vector<Packet> out;
    for (const Packet& p : packets) {
        if (p.family == family && p.action == action) {
            out.push_back(p);
        }
    }
    return out;
}

} // namespace verity::test
