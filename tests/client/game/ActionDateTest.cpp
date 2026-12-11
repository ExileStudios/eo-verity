// A044 actionTimerCountsDate (client/adapt/ActionDate.h), on each tree's own Client::CanAct and CommitActionTime
// (client_game_tests and client_game_tests_0329k), built with the legacy prelude as in the game. The case is the
// author's on eshost (Dec 8 2026): the page stayed open overnight, the last step came at 20:40 the day before, and the
// next morning every arrow key and click did nothing while chat still went.
#include <vcl.h>

#include "ActionDate.h"
#include "Fixes.h"
#include "Packetcontrols.h"

#include <doctest/doctest.h>

#include <cstring>
#include <new>

namespace {

// The clock Now() reads (compat SetLocalClock): a date and a time of day the test moves.
int g_day = 7;
int g_hour = 0;
int g_min = 0;
int g_sec = 0;
int g_msec = 0;

void TestClock(int& year, int& month, int& day, int& hour, int& min, int& sec, int& msec)
{
    year = 2026;
    month = 12;
    day = g_day;
    hour = g_hour;
    min = g_min;
    sec = g_sec;
    msec = g_msec;
}

void At(int day, int hour, int min, int sec = 0, int msec = 0)
{
    g_day = day;
    g_hour = hour;
    g_min = min;
    g_sec = sec;
    g_msec = msec;
}

// A Client as its constructor leaves the action timer (Packetcontrols.cpp: last_action_tick = 9000000), the rest
// zero-filled: CanAct and CommitActionTime read nothing else.
struct ClientScope {
    Client* client = nullptr;

    explicit ClientScope(bool fix)
    {
        void* raw = ::operator new(sizeof(Client));
        std::memset(raw, 0, sizeof(Client));
        client = static_cast<Client*>(raw);
        client->last_action_tick = 9000000;
        Sysutils::SetLocalClock(&TestClock);
        VerityResetActionDateForTest();
        VeritySetFixForTest(VerityFix::ActionTimerCountsDate, fix);
    }
    ~ClientScope()
    {
        VeritySetFixForTest(VerityFix::ActionTimerCountsDate, false);
        VerityResetActionDateForTest();
        Sysutils::SetLocalClock(nullptr);
        ::operator delete(client);
    }
    ClientScope(const ClientScope&) = delete;
    ClientScope& operator=(const ClientScope&) = delete;

    // A step as the game takes one: CanAct, then the walk sent (Packetoperations.cpp: CommitActionTime).
    bool Step()
    {
        if (!client->CanAct())
            return false;
        client->CommitActionTime();
        return true;
    }
};

} // namespace

TEST_CASE("A044 actionTimerCountsDate: off, a step the next morning after one at 20:40 is refused, as in the original")
{
    ClientScope scope(false);
    At(7, 20, 40);
    CHECK(scope.Step());
    At(8, 8, 54, 32);
    CHECK_FALSE(scope.Step());
    At(8, 9, 30);
    CHECK_FALSE(scope.Step());
    At(8, 20, 39, 59, 990); // still before the last step's time of day
    CHECK_FALSE(scope.Step());
    At(8, 20, 40, 0, 440);
    CHECK(scope.Step());
}

TEST_CASE("A044 actionTimerCountsDate: off, a last step after 20:50 is the original's midnight case and passes")
{
    ClientScope scope(false);
    At(7, 21, 25);
    CHECK(scope.Step());
    At(8, 8, 54, 32);
    CHECK(scope.Step());
}

TEST_CASE("A044 actionTimerCountsDate: on, the step the next morning is taken at once")
{
    ClientScope scope(true);
    At(7, 20, 40);
    CHECK(scope.Step());
    At(8, 8, 54, 32);
    CHECK(scope.Step());
    CHECK(scope.client->last_action_tick == (8 * 3600 + 54 * 60 + 32) * 100);
    // and the steps after it are spaced as on any day: 440 ms between them
    At(8, 8, 54, 32, 430);
    CHECK_FALSE(scope.Step());
    At(8, 8, 54, 32, 440);
    CHECK(scope.Step());
}

TEST_CASE("A044 actionTimerCountsDate: on, across midnight and a week idle the spacing is the time between them")
{
    ClientScope scope(true);
    At(7, 23, 59, 59, 900);
    CHECK(scope.Step());
    At(8, 0, 0, 0, 200); // 300 ms later, the next day
    CHECK_FALSE(scope.Step());
    At(8, 0, 0, 0, 340);
    CHECK(scope.Step());
    At(15, 0, 0, 0, 0); // a week later, at an earlier time of day
    CHECK(scope.Step());
}

TEST_CASE("A044 actionTimerCountsDate: on, the spacing on one day is the original's to the hundredth")
{
    for (const bool fix : {false, true}) {
        ClientScope scope(fix);
        At(8, 10, 0);
        CHECK(scope.Step());
        At(8, 10, 0, 0, 430);
        CHECK_FALSE(scope.Step());
        At(8, 10, 0, 0, 440);
        CHECK(scope.Step());
    }
}

TEST_CASE("A044 actionTimerCountsDate: on, a clock set back counts as long enough; a new client is the original's")
{
    ClientScope scope(true);
    At(8, 12, 0);
    CHECK(scope.client->CanAct()); // the constructor's 9000000: the original's midnight case
    scope.client->CommitActionTime();
    At(8, 11, 0); // the clock set back an hour
    CHECK(scope.Step());
}
