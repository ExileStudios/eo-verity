#include "world/World.h"

#include "world/Protocol.h"
#include "world/WorldData.h"

#include "MainForm.h"
#include "Mysqlcontrols.h"
#include "Mysqltask.h"
#include "Mysqlthread.h"
#include "Packets.h"
#include "Playercommand.h"
#include "PortNpcTalk.h"
#include "PortResume.h"
#include "PortVersions.h"
#include "app/MainFormLoader.h"
#include "db/Database.h"
#include "security/Password.h"

#include <ExtCtrls.hpp>
#include <ScktComp.hpp>

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/post.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <future>
#include <mutex>
#include <thread>

extern const char* const kVeritySqliteSchema;

namespace verity::test {

namespace {

namespace asio = boost::asio;
namespace fs = std::filesystem;

// The world's clock, in microseconds since 2007-01-01 10:00 (a morning: no test crosses midnight).
std::atomic<long long> gClockMicros{0};
constexpr long long kTickMicros = 15625; // the game timer's period, 64 Hz (Settings.h tickMs, S-TIMER)

void worldClock(int& year, int& month, int& day, int& hour, int& min, int& sec, int& msec)
{
    const long long ms = gClockMicros.load() / 1000;
    year = 2007;
    month = 1;
    day = 1 + static_cast<int>(ms / 86400000LL);
    const long long inDay = ms % 86400000LL;
    hour = 10 + static_cast<int>(inDay / 3600000LL);
    min = static_cast<int>(inDay / 60000LL % 60);
    sec = static_cast<int>(inDay / 1000LL % 60);
    msec = static_cast<int>(inDay % 1000LL);
}

std::mutex gLogLock;

} // namespace

long long WorldClockMs()
{
    return gClockMicros.load() / 1000;
}

struct World::Loop {
    asio::io_context io;
    std::atomic<bool> stopping{false};
    std::atomic<long long> longestCallbackMicros{0}; // the longest one database result's callback held the loop
    std::vector<std::string> log;
    void add(const std::string& line)
    {
        const std::lock_guard<std::mutex> hold(gLogLock);
        log.push_back(line);
    }
};

// --- FakeConnection ---------------------------------------------------------------------------------------------

void FakeConnection::send(std::string bytes)
{
    if (!closed_) {
        received += bytes;
    }
}

void FakeConnection::deliver(const std::string& bytes)
{
    if (!closed_ && handlers_.onData) {
        handlers_.onData(bytes);
    }
}

void FakeConnection::peerClosed()
{
    if (!closed_ && handlers_.onPeerClosed) {
        handlers_.onPeerClosed();
    }
}

// --- Client -----------------------------------------------------------------------------------------------------

std::optional<std::string> Client::rawPacket()
{
    std::string& in = connection_->received;
    if (in.size() < 2) {
        return std::nullopt;
    }
    const std::size_t n = eo::DecodeNumber(in.substr(0, 2));
    if (in.size() < 2 + n) {
        return std::nullopt;
    }
    std::string packet = in.substr(2, n);
    in.erase(0, 2 + n);
    return packet;
}

std::string Client::hello(int major, int minor, int patch, const std::string& hdid)
{
    connection_->deliver(eo::InitPacket(major, minor, patch, hdid));
    for (int i = 0; i < 50; ++i) {
        if (auto raw = rawPacket()) {
            return *raw;
        }
        if (connection_->closed()) {
            break;
        }
        world_.tick();
    }
    return {};
}

std::string Client::init(int major, int minor, int patch, const std::string& hdid)
{
    const std::string reply = hello(major, minor, patch, hdid);
    if (reply.size() < 9 || static_cast<unsigned char>(reply[2]) != 2) {
        ADD_FAILURE() << "init refused or missing: " << eo::Hex(reply);
        return reply;
    }
    const int seq1 = static_cast<unsigned char>(reply[3]);
    const int seq2 = static_cast<unsigned char>(reply[4]);
    seqStart_ = seq1 * 7 + seq2 - 13;
    serverMultiple_ = static_cast<unsigned char>(reply[5]);
    clientMultiple_ = static_cast<unsigned char>(reply[6]);
    playerId = static_cast<int>(eo::DecodeNumber(reply.substr(7, 2)));
    // The accept: both multiples and the player id back (Packets.cpp, OP_SECURITY / AC_CONFIRM).
    send(OP_SECURITY, AC_CONFIRM,
         eo::EncodeNumber(clientMultiple_, 2) + eo::EncodeNumber(serverMultiple_, 2) + eo::EncodeNumber(playerId, 2));
    world_.tick();
    return reply;
}

void Client::send(int family, int action, const std::string& data)
{
    // The database thread sleeps 25 ms of real time after each query, and a query of the same player and kind that
    // comes in that time is dropped (S-DBDEDUPE). A reply reaches the test before that sleep ends, so a request sent at
    // once (a second login) was dropped or not by the host's timing; each request waits for the thread to be idle.
    world_.settle();
    sendAtOnce(family, action, data);
}

void Client::sendAtOnce(int family, int action, const std::string& data)
{
    count_ = (count_ + 1) % 10;
    std::string plain;
    plain += static_cast<char>(action);
    plain += static_cast<char>(family);
    plain += eo::EncodeNumber(static_cast<unsigned long>(seqStart_) + static_cast<unsigned long>(count_), 1);
    plain += data;
    const std::string payload = eo::Flip(eo::Interleave(clientMultiple_, plain));
    connection_->deliver(eo::EncodeNumber(payload.size(), 2) + payload);
}

std::optional<Packet> Client::decoded()
{
    auto raw = rawPacket();
    if (!raw) {
        return std::nullopt;
    }
    const std::string plain = eo::Deinterleave(serverMultiple_, eo::Flip(*raw));
    if (plain.size() < 2) {
        return std::nullopt;
    }
    Packet p{static_cast<unsigned char>(plain[1]), static_cast<unsigned char>(plain[0]), plain.substr(2)};
    if (answerPings && p.family == OP_SECURITY && p.action == AC_SET && p.data.size() >= 3) {
        // The ping (Connection_Ping): value + offset and the offset start the sequence from now on; SYN1 answers.
        seqStart_ = static_cast<int>(eo::DecodeNumber(p.data.substr(0, 2))) -
                    static_cast<int>(eo::DecodeNumber(p.data.substr(2, 1)));
        send(OP_SECURITY, AC_SYN1, "k");
    }
    return p;
}

std::optional<std::string> Client::nextRaw(int ticks)
{
    for (int i = 0;; ++i) {
        world_.runPending();
        if (auto raw = rawPacket()) {
            return raw;
        }
        if (i >= ticks) {
            return std::nullopt;
        }
        world_.tick();
    }
}

std::optional<Packet> Client::next(int ticks)
{
    for (int i = 0;; ++i) {
        world_.runPending();
        if (auto p = decoded()) {
            return p;
        }
        if (i >= ticks) {
            return std::nullopt;
        }
        world_.tick();
    }
}

Packet Client::expect(int family, int action, int ticks)
{
    for (int i = 0; i <= ticks; ++i) {
        auto p = next(0);
        while (p) {
            if (p->family == family && p->action == action) {
                return *p;
            }
            skipped.push_back(*p);
            p = next(0);
        }
        world_.tick();
    }
    ADD_FAILURE() << "no packet " << family << "/" << action << " within " << ticks << " ticks";
    return {};
}

std::vector<Packet> Client::during(int ticks)
{
    std::vector<Packet> got;
    for (int i = 0; i <= ticks; ++i) {
        while (auto p = next(0)) {
            got.push_back(*p);
        }
        if (i < ticks) {
            world_.tick();
        }
    }
    return got;
}

// --- World ------------------------------------------------------------------------------------------------------

World::World() : World(Options{}) {}

World::World(const Options& options) : loop_(std::make_unique<Loop>())
{
    static std::atomic<int> serial{0};
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    const std::string name = info != nullptr ? std::string(info->test_suite_name()) + "." + info->name() : "world";
    // Under the folder the test runs in (ctest: the build folder), so a run leaves nothing outside the build.
    root_ = fs::current_path() / "world-roots" /
            ("verity_world_" + std::to_string(std::hash<std::string>{}(name) % 1000000007U) + "_" +
             std::to_string(++serial));
    fs::remove_all(root_);
    // logs/ and cache/ as main.cpp makes them (A-FOLDERS): QuestCounters::Load reads cache/ with opendir and readdir,
    // and POSIX's readdir(NULL), unlike the Windows build's, faults when the folder is not there.
    fs::create_directories(root_ / "logs");
    fs::create_directories(root_ / "cache");
    fs::create_directories(root_ / "data");
    fs::create_directories(root_ / "config");
    // The pub files, from the test's own records (WorldData.h); a missing one would make its loader try the next
    // file number for ever (Itemvalues.cpp Load and its three twins).
    WritePubFiles(root_, options.data);
    database_ = root_ / "data" / "world.sqlite";
    db::CreateSqliteDatabase(database_.string(), kVeritySqliteSchema);
    if (options.prepareDatabase) {
        options.prepareDatabase(database_);
    }
    if (options.prepareFolder) {
        options.prepareFolder(root_);
    }
    previousCwd_ = fs::current_path();
    fs::current_path(root_); // the units open their files relative to the server folder

    gClockMicros = 0;
    Sysutils::SetLocalClock(&worldClock);
    Sysutils::SetClockResolution(0);

    port::SetLicenceRequired(false);
    port::SetRefusedStepRefresh(options.refusedStepRefresh);
    port::SetViewEdgeUpdates(options.viewEdgeUpdates);
    sln::Configure(options.slnEnabled, options.slnBotAccounts);
    port::SetIgnoreWarpLevels(options.ignoreWarpLevels);
    port::SetCountLevelUpKills(options.countLevelUpKills);
    port::SetRestoreHpOnRespawn(options.restoreHpOnRespawn);
    port::SetDropStaleTrades(options.dropStaleTrades);
    port::SetActionTimerCountsDate(options.actionTimerCountsDate);
    port::SetGuildCreateAllMembers(options.guildCreateAllMembers);
    port::SetNpcTalkSettings(options.npcTalk);
    port::SetServedClients(options.clients);
    port::SetV03Settings(options.v03);
    port::SetResumeService(nullptr);
    Loop* loop = loop_.get();
    port::SetDatabaseErrorLog([loop](const std::string& line) { loop->add(line); }, [] { return WorldClockMs(); });
    port::SetActivityLog({});
    if (options.activityLog) {
        // the time of day of the world's clock (from midnight), so a line's stamp is the test's, never the host's
        port::SetActivityLog([loop](const std::string& line) { loop->add("activity: " + line); },
                             [] {
                                 const long long seconds = WorldClockMs() / 1000 % 86400;
                                 std::tm at{};
                                 at.tm_hour = static_cast<int>(seconds / 3600);
                                 at.tm_min = static_cast<int>(seconds / 60 % 60);
                                 at.tm_sec = static_cast<int>(seconds % 60);
                                 return at;
                             });
    }
    db::Config config;
    config.sqlitePath = database_.string();
    db::SetConfig(config);
    security::SetPolicy(security::PasswordPolicy{});
    Application->Terminated = false;
    Application->ExeName = AnsiString((root_.string() + "\\GameServer.exe").c_str());
    Application->onTerminate = [loop] { loop->add("application terminated"); };
    Application->onUnhandled = [loop](const AnsiString& message) {
        loop->add("unhandled exception: " + message.str());
    };
    Dialogs::SetMessageDlgSink(
        [loop](Dialogs::TMsgDlgType, const AnsiString& message) { loop->add("message box: " + message.str()); });

    Classes::TThread::SetThreadStartHook({});
    Classes::TThread::SetStartScheduler(
        [loop](Classes::TThread::Call start) { asio::post(loop->io, std::move(start)); });
    Classes::TThread::SetSynchronizeHandler([loop](const Classes::TThread::Call& call) {
        auto done = std::make_shared<std::promise<void>>();
        auto future = done->get_future();
        asio::post(loop->io, [call, done, loop] {
            try {
                const auto start = std::chrono::steady_clock::now();
                call();
                const long long micros =
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start)
                        .count();
                if (micros > loop->longestCallbackMicros.load()) {
                    loop->longestCallbackMicros = micros;
                }
                done->set_value();
            } catch (...) {
                done->set_exception(std::current_exception());
            }
        });
        while (future.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready) {
            if (loop->stopping) {
                throw Sysutils::Exception("Synchronize: the world is gone");
            }
        }
        future.get();
    });
    Extctrls::TTimer::SetScheduler({[](Extctrls::TTimer*, int) {}, [](Extctrls::TTimer*) {}}); // tick() fires it

    GUI = new TGUI(Application);
    app::LoadMainForm(GUI);
    GUI->server->attachInProcess([loop](std::function<void()> f) { asio::post(loop->io, std::move(f)); });
    try {
        GUI->FormCreate(GUI);
    } catch (...) {
        Application->HandleException(GUI);
    }
    runPending();
    if (Application->Terminated && !options.startupMayStop) {
        ADD_FAILURE() << "the server stopped during start-up";
    }
}

// gtest's failure message is a stringstream that never turns on exceptions(), so the ADD_FAILURE below cannot throw.
World::~World() // NOLINT(bugprone-exception-escape): see above
{
    loop_->stopping = true;
    if (GUI != nullptr && GUI->mysql_controls != nullptr && GUI->mysql_controls->worker_thread != nullptr) {
        GUI->mysql_controls->worker_thread->Terminate();
        GUI->mysql_controls->worker_thread->Resume();
    }
    if (GUI != nullptr) {
        GUI->server->Active = false;
    }
    try {
        loop_->io.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(60)); // the database thread sees Terminated and ends
        loop_->io.poll();
    } catch (const std::exception& e) {
        ADD_FAILURE() << "the loop's last handlers: " << e.what();
    }
    clients_.clear();
    if (GUI != nullptr && GUI->mysql != nullptr) {
        // The form is never freed, so its TDatabase stays registered: closed and unnamed, the next World's queries
        // find that World's own database, and this one's file can be removed.
        GUI->mysql->Connected = false;
        GUI->mysql->DatabaseName = "";
    }
    Sysutils::SetLocalClock(nullptr);
    port::SetDatabaseErrorLog({});
    port::SetActivityLog({});
    port::SetViewEdgeUpdates(false);
    sln::Configure(false, "");
    GUI = nullptr; // the original server frees no controller; the next World makes its own
    std::error_code ignored;
    fs::current_path(previousCwd_, ignored);
    fs::remove_all(root_, ignored);
}

Client& World::connect(const std::string& address, bool websocket)
{
    auto connection = std::make_shared<FakeConnection>(address, websocket);
    GUI->server->acceptInProcess(connection);
    clients_.push_back(std::make_unique<Client>(*this, connection));
    runPending();
    return *clients_.back();
}

void World::post(std::function<void()> call)
{
    asio::post(loop_->io, std::move(call));
}

double World::takeLongestCallbackMs()
{
    return static_cast<double>(loop_->longestCallbackMicros.exchange(0)) / 1000.0;
}

void World::runPending()
{
    loop_->io.restart();
    loop_->io.poll();
}

void World::tick(int fires)
{
    for (int i = 0; i < fires; ++i) {
        settle();
        gClockMicros += kTickMicros;
        GUI->timer->fire();
        runPending();
    }
}

void World::settle()
{
    // The database thread suspends itself when its queue is empty; until then its results come through Synchronize.
    // The limit only catches a thread that never finishes: on a host busy with ctest -j and idle priority, a query
    // and the thread's 25 ms sleep have taken over 2 s.
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (std::chrono::steady_clock::now() < end) {
        runPending();
        const bool idle =
            GUI->mysql_controls->Db_GetQueuedQueryCount() == 0 && GUI->mysql_controls->worker_thread->Suspended;
        if (idle) {
            return;
        }
        // Wait up to 1 ms for the next posted call and run it as it comes, as the server's loop does: a sleep would
        // hold a posted call for the host's timer granularity (15.6 ms on Windows).
        const auto guard = asio::make_work_guard(loop_->io);
        loop_->io.restart();
        loop_->io.run_for(std::chrono::milliseconds(1));
    }
    ADD_FAILURE() << "the database thread did not finish within 30 s";
}

const std::vector<std::string>& World::log() const
{
    return loop_->log;
}

TGUI& World::gui()
{
    return *GUI;
}

} // namespace verity::test
