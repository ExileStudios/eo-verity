// The server process (ADAPTATIONS.md A-APP): what GameServer.cpp's WinMain and the VCL message loop did.
//
//   verity-server [--root DIR] [--config FILE] [--forbid-port N]... | --version
//
// DIR is the server's folder (the original's exe folder: config/, data files, logs/); default the current folder.
// FILE is the port's own settings (default DIR/port.ini). One thread runs the event loop: sockets, the game timer,
// the DB worker's Synchronize calls and console commands, as the VCL's message loop ran them all on the main thread.
#include "app/Console.h"
#include "app/MainFormLoader.h"
#include "app/Seh.h"
#include "app/Settings.h"
#include "app/TestHooks.h"
#include "app/Timers.h"
#include "db/Database.h"
#include "db/ImportTables.h"
#include "db/PasswordStore.h"
#include "net/Endpoint.h"
#include "resume/Resume.h"
#include "security/Password.h"
#include "sln/Sln.h"

#include <AppEvnts.hpp>
#include <Dialogs.hpp>
#include <ExtCtrls.hpp>
#include <Forms.hpp>
#include <ScktComp.hpp>
#include <compat/BorlandRandom.h>
#include <compat/SysUtils.h>
#include <verity_port.h>

#include "Classvalues.h"
#include "Itemvalues.h"
#include "MainForm.h"
#include "Mapcontrol.h"
#include "Npcvalues.h"
#include "PortNpcTalk.h"
#include "PortResume.h"
#include "PortVersions.h"
#include "Skillvalues.h"

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/steady_timer.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace asio = boost::asio;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

void log(const std::string& line)
{
    std::fprintf(stderr, "[verity-server] %s\n", line.c_str());
    std::fflush(stderr);
}

struct Options {
    fs::path root = fs::current_path();
    fs::path config; // default: config/verity.ini under the root (optional); given: must exist
    std::vector<int> forbiddenPorts;
};

Options parseArgs(int argc, char** argv)
{
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error(std::string("missing value after ") + name);
            }
            return argv[++i];
        };
        if (a == "--root") {
            o.root = value("--root");
        } else if (a == "--config") {
            o.config = value("--config");
        } else if (a == "--forbid-port") {
            o.forbiddenPorts.push_back(std::stoi(value("--forbid-port")));
        } else if (a == "--version") {
            std::printf("verity-server %s\n", VERITY_VERSION);
            std::exit(0);
        } else if (a == "--help" || a == "-h") {
            std::printf("usage: verity-server [--root DIR] [--config FILE] [--forbid-port N]... | --version\n"
                        "  --root DIR       the server folder (config/, maps/, pub/ ...); default: the current folder\n"
                        "  --config FILE    the settings file; default: config/verity.ini (docs/server/CONFIG.md)\n"
                        "  --forbid-port N  never listen on port N (adds to [network] forbid_ports)\n");
            std::exit(0);
        } else {
            throw std::runtime_error("unknown argument " + a);
        }
    }
    return o;
}

// A-RESUME: what the game has loaded, as the original's WELCOME REQUEST reply describes it.
class GameContent final : public verity::resume::ContentSource {
public:
    verity::resume::Content pubs() const override
    {
        const auto ids = [](const auto* values) {
            return verity::resume::PubIds{values->rid[0], values->rid[1], values->num_records};
        };
        return {ids(GUI->item_values), ids(GUI->npc_values), ids(GUI->skill_values), ids(GUI->class_values)};
    }

    std::optional<verity::resume::MapIds> map(int id) const override
    {
        if (id < 1 || static_cast<std::size_t>(id) > GUI->map_control->maps.size()) {
            return std::nullopt;
        }
        const auto& m = GUI->map_control->maps[static_cast<std::size_t>(id) - 1];
        return verity::resume::MapIds{m.checksum_high, m.checksum_low, m.filesize};
    }
};

// Exit codes: 0 stopped, 1 stopped during start-up, 2 bad settings (or a refused pub file), 3 cannot listen (or a
// fatal fault: abort()), 75 a planned restart (the service manager starts the server again; docs/server/CONFIG.md).
constexpr int kExitRestart = 75;

// "C:\srv\eo\GameServer.exe" style: the original cuts the folder off ExeName at its last '\'.
AnsiString exeNameFor(const fs::path& root)
{
    std::string folder = fs::absolute(root).lexically_normal().string();
    while (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\')) {
        folder.pop_back();
    }
    return AnsiString((folder + "\\GameServer.exe").c_str());
}

} // namespace

// What escapes main (the asio context's winsock start-up, a listener that cannot bind) ends the process through the
// crash reporting set up first: logged by the CRT, exit code 3, never a dialog.
int main(int argc, char** argv) // NOLINT(bugprone-exception-escape): the crash reporting above, by design
{
    verity::app::InstallCrashReporting();  // a crash logs and exits, never a dialog
    verity::app::InstallFaultTranslator(); // S-AV
    // S-RAND: the RTL's start-up code ran srand(1) on the main thread (RAND.C boot_srand), so the draws before the
    // first randomize() (each npc's direction, each arena's first countdown) start from lo 22695478
    compat::borland::ThreadState().PrimeAsMainThread();
    Options options;
    verity::app::Settings settings;
    try {
        options = parseArgs(argc, argv);
        if (!options.config.empty()) {
            options.config = fs::absolute(options.config);
            if (!fs::is_regular_file(options.config)) {
                throw std::runtime_error("settings file " + options.config.string() + " does not exist");
            }
        }
        fs::current_path(options.root); // the units open "./config/...", ".\logs\..." relative to their folder
        // The units write logs/ (boot.log first) and cache/ (the kill counts every second or two, the top lists at
        // shut-down) and never make either. Without logs/ the first write faulted, with no message; without cache/
        // the log filled with "Cannot create file ./cache/kills.chk" and the shut-down ended with exit code 1. A fresh
        // server folder has neither, so both are made here (ADAPTATIONS.md A-FOLDERS).
        for (const char* folder : {"logs", "cache"}) {
            std::error_code made;
            fs::create_directories(folder, made);
            if (made || !fs::is_directory(folder)) {
                throw std::runtime_error(std::string("cannot make the ") + folder + " folder " +
                                         fs::absolute(folder).string() + ": " +
                                         (made ? made.message() : "a file of that name is in the way"));
            }
        }
        const fs::path config = options.config.empty() ? fs::path("config/verity.ini") : options.config;
        settings = verity::app::LoadSettings(config.string());
        for (const int p : options.forbiddenPorts) {
            settings.network.forbiddenPorts.insert(p);
        }
        verity::app::ValidateSettings(settings);
        // A-VERSIONS: a mixed server's pub files must be ones the 0.0.28 client reads.
        if (settings.clients.v0028 && settings.clients.v0329) {
            const auto problems = verity::versions::CheckPubParts("pub");
            if (!problems.empty()) {
                throw std::runtime_error("[game] clients serves 0.0.28 and 0.3.29, and the 0.0.28 client cannot read " +
                                         problems.front());
            }
        }
    } catch (const std::exception& e) {
        log(std::string("start-up: ") + e.what());
        return 2;
    }
    log(std::string("EO Verity ") + VERITY_VERSION);
    log("database: " + verity::app::DescribeDatabase(settings.database));
    log("clients: " + verity::versions::Describe(settings.clients));

    verity::port::SetLicenceRequired(settings.licence);
    verity::port::SetRefusedStepRefresh(settings.refusedStepRefresh);
    verity::port::SetViewEdgeUpdates(settings.viewEdgeUpdates);
    verity::port::SetIgnoreWarpLevels(settings.ignoreWarpLevels); // A-WARPLEVELS: before the form loads the maps
    if (settings.ignoreWarpLevels) {
        log("warp levels: ignored ([game] ignore_warp_levels = on): every warp is open to every level");
    }
    verity::port::SetCountLevelUpKills(settings.countLevelUpKills); // A-LEVELUPKILL
    if (settings.countLevelUpKills) {
        log("level-up kills: counted ([game] count_levelup_kills = on): the kill that levels a player up counts for "
            "quests");
    }
    verity::port::SetRestoreHpOnRespawn(settings.restoreHpOnRespawn); // A-RESPAWNHP
    if (settings.restoreHpOnRespawn) {
        log("respawn hp: restored ([game] restore_hp_on_respawn = on): a player who dies respawns with full hp");
    }
    verity::port::SetDropStaleTrades(settings.dropStaleTrades); // A-TRADESTALE
    if (settings.dropStaleTrades) {
        log("stale trades: dropped ([game] drop_stale_trades = on): a trade packet after its trade is over closes the "
            "trade, not the connection");
    }
    verity::port::SetActionTimerCountsDate(settings.actionTimerCountsDate); // A-ACTIONDATE
    if (settings.actionTimerCountsDate) {
        log("action timer: counts the date ([game] action_timer_counts_date = on): a player idle since the day "
            "before acts at once");
    }
    verity::port::SetGuildCreateAllMembers(settings.guildCreateAllMembers); // A-GUILDCREATE
    if (settings.guildCreateAllMembers) {
        log("guild creation: every agreeing player joins ([game] guild_create_all_members = on)");
    }
    verity::port::SetNpcTalkSettings(settings.npcTalk); // A-NPCTALK
    if (!settings.npcTalk.Original()) {
        log(verity::npctalk::Describe(settings.npcTalk));
    }
    verity::port::SetServedClients(settings.clients);
    verity::port::SetV03Settings(settings.v03);
    verity::sln::Configure(settings.sln.enabled, settings.sln.botAccounts);        // A-SLN
    verity::port::SetDatabaseErrorLog([](const std::string& line) { log(line); }); // A-DBERROR
    verity::db::SetConfig(settings.database);
    verity::security::SetPolicy(settings.passwords);
    if (settings.passwords.scheme == verity::security::Scheme::Argon2id) {
        // The hashes live in endl_accounts.password_hash (docs/server/SCHEMA.md); a database without it cannot work.
        bool hasColumn = false;
        try {
            auto check = verity::db::MakeConnection(settings.database);
            check->open();
            hasColumn = verity::db::HasPasswordHashColumn(*check);
        } catch (const std::exception& e) {
            log(std::string("start-up: cannot open the database to check [security]: ") + e.what());
            return 2;
        }
        if (!hasColumn) {
            log("start-up: [security] password_hash = argon2id needs the password_hash column; add it with: "
                "verity-dbtool upgrade-schema (docs/server/CONFIG.md)");
            return 2;
        }
        log("passwords: argon2id (m=" + std::to_string(settings.passwords.memoryKib) +
            " KiB, t=" + std::to_string(settings.passwords.iterations) + ", upgrade_on_login " +
            (settings.passwords.upgradeOnLogin ? "on" : "off") + ")");
        // A-IMPORTPW: the passwords verity-dbtool import-eoserv carried, read once (the import runs with the server
        // stopped); the rows of accounts whose first login is done go first.
        try {
            auto imports = verity::db::MakeConnection(settings.database);
            imports->open();
            std::vector<verity::port::ImportedPassword> carried;
            for (const auto& row : verity::db::TakeImportedPasswords(*imports)) {
                carried.push_back({static_cast<int>(row.ident), row.account, row.scheme, row.salt, row.stored});
            }
            verity::port::SetImportedPasswords(carried);
            if (!carried.empty()) {
                log("passwords: " + std::to_string(carried.size()) +
                    " imported account(s) wait for their first login (docs/server/EOSERV_IMPORT.md)");
            }
        } catch (const std::exception& e) {
            log(std::string("start-up: cannot read the imported passwords: ") + e.what());
            return 2;
        }
    } else {
        log("passwords: legacy (the original's ENCODE)");
    }
    Application->ExeName = exeNameFor(options.root);

    asio::io_context io;
    auto work = asio::make_work_guard(io);
    std::atomic<bool> stopping{false};

    verity::app::TimerService* timerService = nullptr;
    verity::net::Endpoint* listeners = nullptr;
    asio::steady_timer flush(io);
    std::function<void(std::chrono::steady_clock::time_point)> awaitCloses;
    awaitCloses = [&](std::chrono::steady_clock::time_point deadline) {
        const std::size_t open = listeners != nullptr ? listeners->openConnections() : 0;
        if (open == 0 || std::chrono::steady_clock::now() >= deadline) {
            if (open != 0) {
                log("stopping: " + std::to_string(open) + " connection(s) did not finish closing in 5 s");
            }
            io.stop();
            return;
        }
        flush.expires_after(20ms);
        flush.async_wait([&awaitCloses, deadline](const boost::system::error_code&) { awaitCloses(deadline); });
    };
    Application->onTerminate = [&] {
        stopping = true;
        work.reset();
        // No game code runs any more. The sockets the shutdown closed finish sending (a WebSocket's close frame
        // included) before the loop stops, up to 5 s: on a busy machine that takes longer than any fixed pause.
        if (timerService != nullptr) {
            timerService->stopAll();
        }
        if (listeners != nullptr) {
            listeners->stop();
        }
        awaitCloses(std::chrono::steady_clock::now() + 5s);
    };
    Application->onUnhandled = [](const AnsiString& message) { log("unhandled exception: " + message.str()); };
    Dialogs::SetMessageDlgSink(
        [](Dialogs::TMsgDlgType /*type*/, const AnsiString& message) { log("message box: " + message.str()); });

    // TThread: start after the constructors (the VCL's AfterConstruction), Synchronize on the loop thread.
    Classes::TThread::SetThreadStartHook([] { verity::app::InstallFaultTranslator(); }); // S-AV, each worker
    Classes::TThread::SetStartScheduler([&io](Classes::TThread::Call start) { asio::post(io, std::move(start)); });
    Classes::TThread::SetSynchronizeHandler([&io, &stopping](const Classes::TThread::Call& call) {
        auto done = std::make_shared<std::promise<void>>();
        auto future = done->get_future();
        asio::post(io, [call, done] {
            try {
                call();
                done->set_value();
            } catch (...) {
                done->set_exception(std::current_exception());
            }
        });
        while (future.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
            if (stopping) {
                throw Sysutils::Exception("Synchronize: the server is stopping");
            }
        }
        future.get(); // the call's exception is raised in the thread, as TThread.Synchronize did
    });

    verity::app::TimerService timers(io, settings.tickMs);
    timerService = &timers;
    // S-NOW: Now() reads the clock in whole timer steps, as GetLocalTime did on the original's host
    Sysutils::SetClockResolution(settings.tickMs);
#if defined(VERITY_TEST_HOOKS)
    // A lockstep replay build (never a normal one): the replay drives the timer, the seeds, the ids and the results.
    const bool lockstep = verity::app::test::LockstepRequested();
    if (lockstep) {
        log("TEST HOOKS: lockstep replay mode (manual game timer, seeds and ids from test.* commands)");
        verity::app::test::Install(timers, io);
        Classes::TThread::SetSynchronizeHandler(verity::app::test::HoldingSynchronize(stopping));
    }
#endif
    Extctrls::TTimer::SetScheduler({[&timers](Extctrls::TTimer* t, int ms) { timers.start(t, ms); },
                                    [&timers](Extctrls::TTimer* t) { timers.stop(t); }});

    verity::net::Endpoint endpoint(io, settings.network);
    listeners = &endpoint;

    // A-RESUME: the seamless reconnect's tokens, on a connection of their own (docs/server/PROTOCOL-EXT.md).
    GameContent content;
    std::unique_ptr<verity::resume::Service> resume;
    try {
        resume = std::make_unique<verity::resume::Service>(
            settings.resume, verity::db::MakeConnection(settings.database), content,
            [] {
                return static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::seconds>(
                                                     std::chrono::system_clock::now().time_since_epoch())
                                                     .count());
            },
            [](const std::string& line) { log(line); });
        resume->start();
    } catch (const std::exception& e) {
        log(std::string("start-up: resume tokens: ") + e.what());
        return 2;
    }
    verity::port::SetResumeService(resume.get());
    log(std::string("resume: ") +
        (settings.resume.enabled ? "on (window " + std::to_string(settings.resume.windowSeconds) + " s)" : "off"));
    log(std::string("refused step refresh: ") + (settings.refusedStepRefresh ? "on" : "off (the original's silence)"));
    if (settings.viewEdgeUpdates) {
        log("view edge updates: on");
    }

    // Application->CreateForm(__classid(TGUI), &GUI): construct, stream the .dfm, then OnCreate.
    GUI = new TGUI(Application);
    // A-ACTIVITY: a line per connection and session event, with [server] activity_log = on.
    if (settings.activityLog) {
        verity::port::SetActivityLog([](const std::string& line) { log(line); });
        log("activity log: on");
    }
    if (settings.debugLog) {
        endpoint.setDebugLog([](const std::string& line) { log("debug: " + line); });
    }
    verity::app::LoadMainForm(GUI);
    // A-ACTIVITY: a token held for resume is no logout yet. The window's end, with the token unclaimed, is: one line
    // per token, however many connections held it (a drop, then resumes that were accepted and ended before the game).
    std::set<std::string> watched;
    const auto watchWindow = [&io, &resume, &watched](const verity::resume::Held& held, const std::string& who) {
        if (!watched.insert(held.hash).second) {
            return;
        }
        auto window = std::make_shared<asio::steady_timer>(io, std::chrono::seconds(held.seconds + 1));
        window->async_wait([window, &resume, &watched, token = held.hash, who](const boost::system::error_code& ec) {
            if (ec) {
                return;
            }
            watched.erase(token);
            try {
                if (resume && resume->stillHeld(token)) {
                    verity::port::ActivityLine("logout " + who + ", resume window expired");
                }
            } catch (const std::exception& e) {
                log(std::string("resume: ") + e.what());
            }
        });
    };
    // The tokens the last process left held (it was stopped, restarted or crashed within their window): their
    // window's end is this process's to report.
    if (verity::port::ActivityLogOn()) {
        try {
            for (const auto& token : resume->heldAtStart()) {
                watchWindow(token.held, "account=" + token.account + " character=" + token.character);
            }
        } catch (const std::exception& e) {
            log(std::string("resume: ") + e.what());
        }
    }
    GUI->server->attach(&endpoint, [&io](std::function<void()> f) { asio::post(io, std::move(f)); });
    GUI->server->setExtensionHandlers(
        [&resume](TCustomWinSocket* socket, const std::string& text) {
            for (std::string& reply : resume->onText(&socket->connection(), text)) {
                verity::port::ActivityResumeReply(socket, reply);
                socket->connection().sendText(std::move(reply));
            }
        },
        [&resume, &watchWindow](TCustomWinSocket* socket) {
            if (!resume) {
                return;
            }
            const auto held = resume->ended(&socket->connection());
            if (!held || !verity::port::ActivityLogOn()) {
                return;
            }
            socket->activity().heldForResume = true;
            watchWindow(*held, verity::port::ActivityWho(*socket));
        });
    timers.setMainTimer(GUI->timer);
#if defined(VERITY_TEST_HOOKS)
    if (lockstep) {
        verity::app::test::AttachServer(GUI->server);
    }
#endif
    try {
        GUI->FormCreate(GUI);
    } catch (...) {
        Application->HandleException(GUI);
    }
    // A-ARENAS: an arena file the server refuses ends the start-up before the socket opens, as a bad setting does.
    if (const std::string refusal = verity::arenas::Refusal(); !refusal.empty()) {
        log("start-up: " + refusal);
        return 2;
    }
    log("arenas: " + verity::arenas::Describe());
    // A listener that cannot open ends the start-up, as in the original (FormCreate's catch calls Terminate); the
    // reason is printed as well.
    if (!endpoint.lastError().empty()) {
        log("start-up: cannot listen: " + endpoint.lastError());
        return 3;
    }
    if (Application->Terminated) {
        log("stopped during start-up");
        return 1;
    }
    log("listening: " + endpoint.describe() + (GUI->server->Active ? "" : " (closed: no licence)"));
    if (const auto& n = settings.network; !n.trustedProxies.empty()) {
        const auto name = [](verity::net::ProxyProtocol p) {
            return p == verity::net::ProxyProtocol::V1 ? "v1" : p == verity::net::ProxyProtocol::V2 ? "v2" : "off";
        };
        log("trusted proxies: " + n.trustedProxies.describe() + " (PROXY header: tcp " + name(n.tcpProxyProtocol) +
            ", ws " + name(n.wsProxyProtocol) + ")");
    }

    // A-SLN: the Server Link Network check-in, on its own thread, once the game port is open; off by default.
    verity::sln::Facts slnFacts = verity::sln::ClientFacts(settings.clients.v0028, settings.clients.v0329);
    slnFacts.version = VERITY_VERSION;
    slnFacts.port = endpoint.tcpPort();
    const std::unique_ptr<verity::sln::CheckIn> sln =
        verity::sln::Start(settings.sln, slnFacts, [](const std::string& line) { log(line); });
    if (sln) {
        log("sln: on (" + settings.sln.url + ", every " + std::to_string(settings.sln.periodS) + " s, port " +
            std::to_string(settings.sln.port.value_or(slnFacts.port)) +
            (settings.sln.botAccounts.empty() ? std::string() : ", bot accounts " + settings.sln.botAccounts) + ")");
    }

    // Closing the window (Ctrl+C, SIGTERM, the console's shutdown or restart) runs FormClose: the server saves and
    // quits. WebSocket clients learn which (PROTOCOL-EXT.md): 4001 "restarting" means the server comes back and they
    // may resume; 1001 "shutdown" means it does not. The listeners close first, so no connection is accepted while the
    // server saves (a WebSocket handshake already under way is closed with the same code), and a resume asked on a
    // connection that is still open is refused with reason=shutting_down: its token stays good for the next process.
    int exitCode = 0;
    auto close = [&endpoint, &resume] {
        endpoint.stop();
        if (resume) {
            resume->shuttingDown();
        }
        TCloseAction action = caFree;
        try {
            GUI->FormClose(GUI, action);
        } catch (...) {
            Application->HandleException(GUI);
        }
    };
    auto requestClose = [&endpoint, close] {
        endpoint.setCloseReason(1001, "shutdown");
        close();
    };
    auto requestRestart = [&endpoint, &exitCode, close] {
        endpoint.setCloseReason(4001, "restarting");
        exitCode = kExitRestart;
        close();
    };
    // SIGTERM and Ctrl+C come from a service stop or a deployment: the clients may resume (exit code 0).
    auto requestStop = [&endpoint, close] {
        endpoint.setCloseReason(4001, "restarting");
        close();
    };
    asio::signal_set signals(io, SIGINT, SIGTERM);
    std::function<void()> waitSignal;
    waitSignal = [&] {
        signals.async_wait([&](const boost::system::error_code& ec, int /*signal*/) {
            if (ec) {
                return;
            }
            log("shutdown requested");
            requestStop();
            waitSignal();
        });
    };
    waitSignal();

    verity::app::Console console(
        io, requestClose,
        [&endpoint, &settings] {
            return "listening: " + endpoint.describe() +
                   "; database: " + verity::app::DescribeDatabase(settings.database);
        },
        requestRestart);
    console.start();

    // The message loop: an exception a handler lets out goes to Application->HandleException and the loop goes on.
    for (;;) {
        try {
            io.run();
            break;
        } catch (...) {
            Application->HandleException(GUI);
        }
    }
    console.stop();
    if (sln) {
        sln->stop();
    }
    verity::port::SetResumeService(nullptr);
    log(exitCode == kExitRestart ? "stopped for a restart" : "stopped");
    return exitCode;
}
