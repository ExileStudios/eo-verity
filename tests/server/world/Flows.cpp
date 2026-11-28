#include "world/Flows.h"

#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

namespace verity::test {

namespace {
std::string brk()
{
    return std::string(1, static_cast<char>(eo::kBreak));
}
} // namespace

int CreateAccount(World& world, Client& c, const AccountForm& form)
{
    c.send(OP_ACCOUNT, AC_REQUEST, form.name);
    const Packet check = c.expect(OP_ACCOUNT, AC_RESULT);
    if (check.data.size() >= 2 && check.data.substr(check.data.size() - 2) == "NO") {
        return static_cast<int>(eo::DecodeNumber(check.data.substr(0, 2)));
    }
    const auto session = eo::DecodeNumber(check.data.substr(0, 2));
    // The request set account_create_cooldown to 6; the create's result is dropped while it is above 4.
    world.tick(3 * kTicksPerSecond);
    c.send(OP_ACCOUNT, AC_NEW,
           eo::EncodeNumber(session, 2) + brk() +
               eo::Fields({form.name, form.password, form.realName, form.location, form.email, "serialc", "serialh"}));
    const Packet created = c.expect(OP_ACCOUNT, AC_RESULT);
    return static_cast<int>(eo::DecodeNumber(created.data.substr(0, 2)));
}

LoginResult Login(Client& c, const std::string& name, const std::string& password)
{
    c.send(OP_LOGIN, AC_REQUEST, eo::Fields({name, password}));
    const Packet reply = c.expect(OP_LOGIN, AC_RESULT);
    return {static_cast<int>(eo::DecodeNumber(reply.data.substr(0, 2))), reply.data};
}

std::optional<int> IdInList(const std::string& data, const std::string& name)
{
    const auto at = data.find(name + brk());
    if (at == std::string::npos || at + name.size() + 1 + 4 > data.size()) {
        return std::nullopt;
    }
    return static_cast<int>(eo::DecodeNumber(data.substr(at + name.size() + 1, 4)));
}

CharacterResult CreateCharacter(World& world, Client& c, const CharacterForm& form)
{
    c.send(OP_CHARACTER, AC_REQUEST, "NEW");
    const Packet asked = c.expect(OP_CHARACTER, AC_RESULT);
    const auto session = eo::DecodeNumber(asked.data.substr(0, 2));
    world.tick(3 * kTicksPerSecond); // the cooldown the account's create left
    c.send(OP_CHARACTER, AC_NEW,
           eo::EncodeNumber(session, 2) + eo::EncodeNumber(static_cast<unsigned long>(form.gender), 2) +
               eo::EncodeNumber(static_cast<unsigned long>(form.hairStyle), 2) +
               eo::EncodeNumber(static_cast<unsigned long>(form.hairColor), 2) +
               eo::EncodeNumber(static_cast<unsigned long>(form.skin), 2) + brk() + form.name + brk());
    CharacterResult result;
    for (int i = 0; i < 300 && !result.reply; ++i) {
        auto p = c.next(0);
        while (p && !(p->family == OP_CHARACTER && p->action == AC_RESULT)) {
            c.skipped.push_back(*p);
            p = c.next(0);
        }
        if (p) {
            result.reply = p;
        } else {
            world.tick();
        }
    }
    if (result.reply) {
        result.code = static_cast<int>(eo::DecodeNumber(result.reply->data.substr(0, 2)));
        result.id = IdInList(result.reply->data, form.name);
    }
    return result;
}

NewPlayerResult NewPlayer(World& world, const std::string& account, const std::string& character,
                          const std::string& address, int major, int minor, int patch)
{
    Client& c = world.connect(address);
    c.init(major, minor, patch);
    EXPECT_EQ(CreateAccount(world, c, {account}), AccountReply_Created) << account;
    EXPECT_EQ(Login(c, account, "secret1").code, LoginReply_Ok) << account;
    const CharacterResult made = CreateCharacter(world, c, {character});
    EXPECT_TRUE(made.id.has_value()) << character << ": " << (made.reply ? eo::Hex(made.reply->data) : "no reply");
    return {&c, made.id.value_or(0)};
}

} // namespace verity::test
