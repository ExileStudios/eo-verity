// ADAPTATIONS.md A-RESUME: the resume service's tokens and grants (docs/server/PROTOCOL-EXT.md), on SQLite.
#include "db/Database.h"
#include "resume/Resume.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

using verity::resume::Content;
using verity::resume::MapIds;
using verity::resume::PubIds;
using verity::resume::Service;

class FakeContent final : public verity::resume::ContentSource {
public:
    Content pubs() const override { return content; }
    std::optional<MapIds> map(int id) const override
    {
        if (id == 5) {
            return map5;
        }
        return std::nullopt;
    }

    Content content{{1, 2, 300}, {3, 4, 50}, {5, 6, 70}, {7, 8, 9}};
    MapIds map5{11, 22, 3333};
};

// What a client that loaded the server's content sends, for map 5.
const char* const kContent = " item=1,2,300 npc=3,4,50 spell=5,6,70 class=7,8,9 map=5,11,22,3333";

class Resume : public ::testing::Test {
protected:
    Resume()
    {
        std::random_device rd;
        path_ = std::filesystem::temp_directory_path() / ("verity_resume_" + std::to_string(rd()) + ".sqlite");
        // the two tables the service reads, with the rows it needs
        verity::db::CreateSqliteDatabase(
            path_.string(),
            "CREATE TABLE endl_accounts (ident INT, account CHAR(16));"
            "CREATE TABLE endl_characters (ident INT, ident_account INT, nav_map INT, name CHAR(16));"
            "INSERT INTO endl_accounts (ident, account) VALUES (1, 'alice');"
            "INSERT INTO endl_accounts (ident, account) VALUES (2, 'bob');"
            "INSERT INTO endl_characters (ident, ident_account, nav_map, name) VALUES (7, 1, 5, 'heroine');");
        service_ = make(verity::resume::Settings{});
    }

    ~Resume() override
    {
        service_.reset();
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
    }

    Resume(const Resume&) = delete;
    Resume& operator=(const Resume&) = delete;
    Resume(Resume&&) = delete;
    Resume& operator=(Resume&&) = delete;

    std::unique_ptr<Service> make(verity::resume::Settings settings)
    {
        auto service = std::make_unique<Service>(
            settings, verity::db::MakeSqliteConnection(path_.string()), content_, [this] { return now_; },
            [this](const std::string& line) { log_.push_back(line); });
        service->start();
        return service;
    }

    std::string reply(Service::Key connection, const std::string& line)
    {
        const auto replies = service_->onText(connection, line);
        return replies.empty() ? std::string() : replies.front();
    }

    // A client in the game on `connection`: hello, then entering; returns its token.
    std::string playing(Service::Key connection, int account = 1, int character = 7)
    {
        reply(connection, "hello ext=1 client=test");
        const auto frame = service_->enteredGame(connection, account, character);
        if (!frame.has_value()) {
            ADD_FAILURE() << "no token frame on entering the game";
            return {};
        }
        const std::string prefix = "token value=";
        EXPECT_EQ(frame->rfind(prefix, 0), 0U) << *frame;
        return frame->substr(prefix.size(), frame->find(' ', prefix.size()) - prefix.size());
    }

    std::string resume(Service::Key connection, const std::string& token, const std::string& content = kContent,
                       const std::string& compat = "verity-0.0.28-r1")
    {
        reply(connection, "hello ext=1 client=test");
        return reply(connection, "resume token=" + token + " compat=" + compat + content);
    }

    std::int64_t now_ = 1'800'000'000;
    FakeContent content_;
    std::filesystem::path path_;
    std::vector<std::string> log_;
    std::unique_ptr<Service> service_;
    int a_ = 0, b_ = 0, c_ = 0; // three connections
    Service::Key A = &a_;
    Service::Key B = &b_;
    Service::Key C = &c_;
};

TEST_F(Resume, HelloAnswersWithTheCompatibilityIdAndTheWindow)
{
    EXPECT_EQ(reply(A, "hello ext=1 client=web-1"), "hello ext=1 compat=verity-0.0.28-r1 resume=on window=30");
}

TEST_F(Resume, OnlyAClientThatSaidHelloGetsAToken)
{
    EXPECT_FALSE(service_->enteredGame(A, 1, 7).has_value());
    const std::string token = playing(B);
    EXPECT_EQ(token.size(), 43U); // 32 bytes, base64url without padding
}

TEST_F(Resume, AnEndedConnectionResumesWithinItsWindow)
{
    const std::string token = playing(A);
    service_->ended(A);
    now_ += 29;
    EXPECT_EQ(resume(B, token), "resume-result ok account=alice character=7");
}

TEST_F(Resume, ATokenExpiresWhenItsWindowHasPassed)
{
    const std::string token = playing(A);
    service_->ended(A);
    now_ += 31;
    EXPECT_EQ(resume(B, token), "resume-result refused reason=expired");
    EXPECT_EQ(resume(C, token), "resume-result refused reason=invalid"); // deleted
}

TEST_F(Resume, ResumingRotatesTheToken)
{
    const std::string first = playing(A);
    service_->ended(A);
    ASSERT_EQ(resume(B, first), "resume-result ok account=alice character=7");
    ASSERT_TRUE(service_->takeGrant(B, 1));
    const auto frame = service_->enteredGame(B, 1, 7);
    if (!frame.has_value()) {
        FAIL() << "no token frame for the resumed connection";
    }
    const std::string second = frame->substr(12, 43);
    EXPECT_NE(second, first);
    service_->ended(B);
    EXPECT_EQ(resume(C, first), "resume-result refused reason=invalid");
    int d = 0;
    EXPECT_EQ(resume(&d, second), "resume-result ok account=alice character=7");
}

// A drop holds the token for the window; the activity log asks, when the window is over, whether it was resumed.
TEST_F(Resume, AnEndedConnectionTellsWhichTokenItHolds)
{
    const std::string token = playing(A);
    const auto held = service_->ended(A);
    if (!held.has_value()) {
        FAIL() << "the ended connection holds no token";
    }
    EXPECT_EQ(held->hash, verity::resume::HashToken(token));
    EXPECT_EQ(held->seconds, 30);
    EXPECT_TRUE(service_->stillHeld(held->hash));
    ASSERT_EQ(resume(B, token), "resume-result ok account=alice character=7");
    EXPECT_FALSE(service_->stillHeld(held->hash)) << "claimed by the resuming connection";
    ASSERT_TRUE(service_->takeGrant(B, 1));
    ASSERT_TRUE(service_->enteredGame(B, 1, 7).has_value());
    EXPECT_FALSE(service_->stillHeld(held->hash)) << "replaced once the resume completed";
    int d = 0;
    EXPECT_FALSE(service_->ended(&d).has_value()) << "never said hello";
    playing(C);
    EXPECT_TRUE(service_->onText(C, "logout").empty());
    EXPECT_FALSE(service_->ended(C).has_value()) << "a logout holds nothing";
}

// A resume accepted whose connection ends before it enters the game (the client closed it, or it dropped): the token
// is not replaced, so it stays held, with the window it had, for another resume; the activity log reports the end as
// held (BACKLOG 1.3.1 item 11: "resume ok", then "closed by the client", and no line after it).
TEST_F(Resume, AResumeThatEndsBeforeTheGameStillHoldsTheToken)
{
    const std::string token = playing(A);
    service_->ended(A);
    now_ += 5;
    ASSERT_EQ(resume(B, token), "resume-result ok account=alice character=7");
    const auto held = service_->ended(B);
    EXPECT_TRUE(held.has_value()) << "the accepted resume's end holds nothing";
    if (held.has_value()) {
        EXPECT_EQ(held->hash, verity::resume::HashToken(token));
        EXPECT_EQ(held->seconds, 25) << "the window it had, not a new one";
    }
    EXPECT_TRUE(service_->stillHeld(verity::resume::HashToken(token)));
    now_ += 20;
    EXPECT_EQ(resume(C, token), "resume-result ok account=alice character=7");
}

// The tokens a stopped process left held are the next process's to report when their window ends: start() lists them
// with whose they are, and what is left of each window.
TEST_F(Resume, TheNextProcessKnowsTheTokensTheLastOneHeld)
{
    const std::string token = playing(A);
    service_->ended(A);
    playing(B, 2, 9); // still in game when the process died: a crash, its window starts at the next start
    service_.reset();
    now_ += 4;
    service_ = make(verity::resume::Settings{});
    auto held = service_->heldAtStart();
    ASSERT_EQ(held.size(), 2U);
    if (held[0].held.hash != verity::resume::HashToken(token)) {
        std::swap(held[0], held[1]);
    }
    EXPECT_EQ(held[0].held.hash, verity::resume::HashToken(token));
    EXPECT_EQ(held[0].held.seconds, 26);
    EXPECT_EQ(held[0].account, "alice");
    EXPECT_EQ(held[0].character, "heroine");
    EXPECT_EQ(held[1].held.seconds, 30);
    EXPECT_EQ(held[1].account, "bob");
    EXPECT_EQ(held[1].character, "") << "no such character";
    service_.reset();
    service_ = make(verity::resume::Settings{false, 30});
    EXPECT_TRUE(service_->heldAtStart().empty()) << "resume off: nothing held";
}

TEST_F(Resume, LogoutEndsTheToken)
{
    const std::string token = playing(A);
    EXPECT_TRUE(service_->onText(A, "logout").empty());
    service_->ended(A);
    EXPECT_EQ(resume(B, token), "resume-result refused reason=invalid");
}

TEST_F(Resume, APasswordChangeEndsTheAccountsTokens)
{
    const std::string token = playing(A);
    service_->passwordChanged(1);
    service_->ended(A);
    EXPECT_EQ(resume(B, token), "resume-result refused reason=invalid");
}

TEST_F(Resume, ChangedContentIsRefused)
{
    const std::string token = playing(A);
    service_->ended(A);
    EXPECT_EQ(resume(B, token, " item=1,2,301 npc=3,4,50 spell=5,6,70 class=7,8,9 map=5,11,22,3333"),
              "resume-result refused reason=content_changed"); // a pub
    EXPECT_EQ(resume(B, token, " item=1,2,300 npc=3,4,50 spell=5,6,70 class=7,8,9 map=6,11,22,3333"),
              "resume-result refused reason=content_changed"); // not the character's map
    EXPECT_EQ(resume(B, token, " item=1,2,300 npc=3,4,50 spell=5,6,70 class=7,8,9 map=5,11,23,3333"),
              "resume-result refused reason=content_changed"); // the map's checksum
    EXPECT_EQ(resume(B, token, kContent, "verity-0.0.28-r0"), "resume-result refused reason=compat");
    // refusals leave the token as it was
    EXPECT_EQ(resume(B, token), "resume-result ok account=alice character=7");
}

TEST_F(Resume, TheServerUpdatingAPubRefusesTheClientsOldOne)
{
    const std::string token = playing(A);
    service_->ended(A);
    content_.content.spell.records = 71;
    EXPECT_EQ(resume(B, token), "resume-result refused reason=content_changed");
}

TEST_F(Resume, ATokenResumesOneConnectionAtATime)
{
    const std::string token = playing(A);
    service_->ended(A);
    EXPECT_EQ(resume(B, token), "resume-result ok account=alice character=7");
    EXPECT_EQ(resume(C, token), "resume-result refused reason=in_use");
    service_->ended(B); // that attempt went away: the token is free again
    EXPECT_EQ(resume(C, token), "resume-result ok account=alice character=7");
}

// The rule: the empty-password LOGIN is a one-shot grant for that connection, that account, and a few
// seconds; every other empty-password LOGIN fails as the original's does.
TEST_F(Resume, TheGrantIsOneShotForThatAccountOnThatConnection)
{
    const std::string token = playing(A);
    service_->ended(A);
    EXPECT_FALSE(service_->takeGrant(B, 1)); // no resume on B yet
    ASSERT_EQ(resume(B, token), "resume-result ok account=alice character=7");
    EXPECT_FALSE(service_->takeGrant(C, 1)); // another connection
    EXPECT_TRUE(service_->takeGrant(B, 1));
    EXPECT_FALSE(service_->takeGrant(B, 1)); // used up
}

TEST_F(Resume, AGrantForAnotherAccountIsUsedUpAndRefused)
{
    const std::string token = playing(A);
    service_->ended(A);
    ASSERT_EQ(resume(B, token), "resume-result ok account=alice character=7");
    EXPECT_FALSE(service_->takeGrant(B, 2)); // bob: not the token's account
    EXPECT_FALSE(service_->takeGrant(B, 1)); // and the one LOGIN it covered is gone
}

TEST_F(Resume, AGrantLastsAFewSeconds)
{
    const std::string token = playing(A);
    service_->ended(A);
    ASSERT_EQ(resume(B, token), "resume-result ok account=alice character=7");
    now_ += verity::resume::kGrantSeconds + 1;
    EXPECT_FALSE(service_->takeGrant(B, 1));
}

TEST_F(Resume, ACrashGivesLiveTokensTheirWindowAtTheNextStart)
{
    const std::string token = playing(A); // never ended: the process died
    service_.reset();
    now_ += 600;
    service_ = make(verity::resume::Settings{});
    now_ += 29;
    EXPECT_EQ(resume(B, token), "resume-result ok account=alice character=7");
    now_ += 2;
    EXPECT_EQ(resume(C, token), "resume-result refused reason=expired");
}

TEST_F(Resume, AShutdownRefusesResumesAndTheNextProcessHonoursTheToken)
{
    const std::string token = playing(A);
    service_->ended(A);
    service_->shuttingDown();
    EXPECT_EQ(resume(B, token), "resume-result refused reason=shutting_down");
    EXPECT_FALSE(service_->takeGrant(B, 1));
    service_.reset();
    now_ += 5;
    service_ = make(verity::resume::Settings{});
    EXPECT_EQ(resume(C, token), "resume-result ok account=alice character=7");
}

TEST_F(Resume, TurnedOffItRefusesAndForgetsEveryToken)
{
    const std::string token = playing(A);
    service_->ended(A);
    service_.reset();
    service_ = make(verity::resume::Settings{false, 30});
    EXPECT_EQ(reply(B, "hello ext=1 client=test"), "hello ext=1 compat=verity-0.0.28-r1 resume=off window=30");
    EXPECT_EQ(resume(B, token), "resume-result refused reason=disabled");
    EXPECT_FALSE(service_->enteredGame(C, 1, 7).has_value());
    service_.reset();
    service_ = make(verity::resume::Settings{});
    EXPECT_EQ(resume(C, token), "resume-result refused reason=invalid");
}

TEST_F(Resume, MalformedLinesAreAnswered)
{
    EXPECT_EQ(reply(A, "hello  ext=1"), "error reason=bad_message");
    EXPECT_EQ(reply(A, "Hello"), "error reason=bad_message");
    EXPECT_EQ(reply(A, "resume token=a'b"), "error reason=bad_message");
    EXPECT_EQ(reply(A, "dance"), "error reason=bad_message");
    EXPECT_EQ(reply(A, "resume token=abc compat=x"), "resume-result refused reason=bad_message");
}

TEST(ResumeMessage, ParsesVerbAndFields)
{
    const auto m = verity::resume::ParseMessage("resume token=A-b_c map=1,2,3,4");
    if (!m.has_value()) {
        FAIL() << "the message did not parse";
    }
    EXPECT_EQ(m->verb, "resume");
    EXPECT_EQ(m->fields.at("token"), "A-b_c");
    EXPECT_EQ(m->fields.at("map"), "1,2,3,4");
    EXPECT_FALSE(verity::resume::ParseMessage("").has_value());
    EXPECT_FALSE(verity::resume::ParseMessage("resume =x").has_value());
}

TEST(ResumeToken, IsStoredAsItsSha256)
{
    EXPECT_EQ(verity::resume::HashToken("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

// A connection whose user may not run DDL, as the user verity-dbtool setup --mysql makes (SELECT, INSERT, UPDATE and
// DELETE only): every CREATE fails, as MariaDB refuses one even with IF NOT EXISTS.
class NoDdl final : public verity::db::Connection {
public:
    explicit NoDdl(std::unique_ptr<verity::db::Connection> inner) : inner_(std::move(inner)) {}
    void open() override { inner_->open(); }
    void close() override { inner_->close(); }
    bool isOpen() const override { return inner_->isOpen(); }
    std::unique_ptr<verity::db::ResultSet> query(const std::string& sql) override { return inner_->query(sql); }
    long long exec(const std::string& sql) override
    {
        if (sql.rfind("CREATE", 0) == 0) {
            throw verity::db::Error("CREATE command denied to user");
        }
        return inner_->exec(sql);
    }

private:
    std::unique_ptr<verity::db::Connection> inner_;
};

TEST_F(Resume, StartsWithoutTheCreateRightWhenTheTableIsThere)
{
    service_.reset(); // the fixture's start made the table
    Service service(
        verity::resume::Settings{}, std::make_unique<NoDdl>(verity::db::MakeSqliteConnection(path_.string())), content_,
        [this] { return now_; }, [this](const std::string& line) { log_.push_back(line); });
    EXPECT_NO_THROW(service.start());
}

} // namespace
