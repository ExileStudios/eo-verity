#include "app/TestHooks.h"

#if defined(VERITY_TEST_HOOKS)

#include "app/Timers.h"
#include "net/IdAllocator.h"

#include <compat/BorlandRandom.h>
#include <compat/SysUtils.h>
#include <compat/TestHooks.h>

#include <ScktComp.hpp>

#include "MainForm.h"
#include "Mysqlcontrols.h"
#include "Mysqltask.h"
#include "Mysqlthread.h"
#include "Npccontrol.h"
#include "Packets.h"
#include "Player.h"
#include "Players.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

namespace verity::app::test {

namespace {

struct Held {
    Classes::TThread::Call call;
    std::shared_ptr<std::promise<void>> done;
};

struct State {
    TimerService* timers = nullptr;
    Scktcomp::TServerSocket* server = nullptr;
    std::mutex lock; // seeds and held results: the worker thread and the loop thread
    std::deque<std::uint32_t> seeds;
    std::deque<Held> held;
    // the form's map loading: each map file's trace ms (VERITY_TEST_MAPLOAD), and the RNG state when it opened
    std::map<int, long long> mapLoadMs;
    std::map<int, std::pair<std::uint32_t, std::uint32_t>> mapLoadRng;
    std::atomic<bool> booted{false}; // the first test.* command: the form has loaded (it is up before "listening:")
    // The original's own Now() readings, read in order on the main thread (the form, the timer and the console run
    // there; the database worker does not):
    std::thread::id mainThread;
    // .. each Npc constructor's, while the form loads its maps (VERITY_TEST_NPCNOW_FILE: one trace ms a line)
    bool mapOpened = false;
    std::deque<long long> npcNow;
    long long npcNowTaken = 0;
    // .. the respawn checks of one NpcController::Tick (test.npcclock): [check number, trace ms] at each step,
    // counted from the first Now() after the firing's act_counter++
    std::vector<std::pair<long long, long long>> npcSteps;
    bool npcArmed = false;
    int npcActAtArm = 0;
    long long npcReads = 0;
};

State& state()
{
    static State s;
    return s;
}

// The trace's clock: Now() reads the original's local start time plus the trace's ms of the current record, so
// what the game derives from the clock (an npc's respawn after its spawn time in seconds) happens at the same tick.
struct TraceClock {
    std::tm start{};
    int startMs = 0;
    std::atomic<long long> offsetMs{0};
};

TraceClock& traceClock()
{
    static TraceClock c;
    return c;
}

// The trace ms this Now() reads: a scripted reading of the original's when one is due, else the trace's clock.
long long currentOffset()
{
    State& s = state();
    if (std::this_thread::get_id() == s.mainThread) {
        if (!s.booted && s.mapOpened && !s.npcNow.empty()) {
            const long long value = s.npcNow.front();
            s.npcNow.pop_front();
            ++s.npcNowTaken;
            return value;
        }
        if (s.npcArmed && GUI != nullptr && GUI->npc_control != nullptr &&
            GUI->npc_control->act_counter != s.npcActAtArm) {
            ++s.npcReads;
            const std::pair<long long, long long>* due = nullptr;
            for (const auto& step : s.npcSteps) {
                if (step.first <= s.npcReads) {
                    due = &step;
                }
            }
            if (due != nullptr) {
                return due->second;
            }
        }
    }
    return traceClock().offsetMs.load();
}

void readTraceClock(int& year, int& month, int& day, int& hour, int& min, int& sec, int& msec)
{
    TraceClock& c = traceClock();
    const long long total = c.startMs + currentOffset();
    std::tm t = c.start;
    t.tm_sec += static_cast<int>(total / 1000);
    t.tm_isdst = -1;
    const std::time_t when = std::mktime(&t); // normalizes the fields in local time
    std::tm out{};
#if defined(_WIN32)
    localtime_s(&out, &when);
#else
    localtime_r(&when, &out);
#endif
    year = out.tm_year + 1900;
    month = out.tm_mon + 1;
    day = out.tm_mday;
    hour = out.tm_hour;
    min = out.tm_min;
    sec = out.tm_sec;
    msec = static_cast<int>(total % 1000);
}

long long argument(const std::string& command)
{
    const auto space = command.find(' ');
    return space == std::string::npos ? -1 : std::atoll(command.c_str() + space + 1);
}

std::string describe()
{
    State& s = state();
    std::ostringstream out;
    std::scoped_lock guard(s.lock);
    out << "ok tick " << (GUI != nullptr ? GUI->tick_counter : 0) << " accepted "
        << (s.server != nullptr ? s.server->testAccepted : 0) << " bytes "
        << (s.server != nullptr ? s.server->testBytesHandled : 0) << " clients "
        << (s.server != nullptr ? s.server->clientCount() : 0) << " held " << s.held.size() << " seeds "
        << s.seeds.size() << " draws " << compat::test::DrawsSinceSeed() << " seed " << compat::test::LastSeed()
        << " lo " << compat::borland::ThreadState().lo() << " hi " << compat::borland::ThreadState().hi()
        << " npcnow_taken " << s.npcNowTaken << " npcnow_left " << s.npcNow.size() << " npc_reads " << s.npcReads;
    if (GUI != nullptr) {
        out << " last_family " << GUI->last_family << " last_action " << GUI->last_action;
        if (Packets* server = GUI->Mainform_GetServer(); server != nullptr) {
            out << " ping0 " << server->ping_history[0] << " ping1 " << server->ping_history[1] << " ping2 "
                << server->ping_history[2];
        }
        if (GUI->players != nullptr) {
            for (const Player* p : GUI->players->players) {
                out << " p" << p->player_id << "_packets " << p->packet_count << " p" << p->player_id << "_seq "
                    << p->sequence << " p" << p->player_id << "_flags "
                    << (p->account_logged_in ? 1 : 0) * 100 + (p->logged_in ? 1 : 0) * 10 + (p->removing ? 1 : 0);
            }
        }
    }
    if (GUI != nullptr && GUI->mysql_controls != nullptr && GUI->mysql_controls->task_queue != nullptr) {
        out << " queued " << GUI->mysql_controls->task_queue->job_queue.size() << " worker_suspended "
            << (GUI->mysql_controls->worker_thread != nullptr && GUI->mysql_controls->worker_thread->Suspended ? 1 : 0);
    }
    return out.str();
}

} // namespace

bool LockstepRequested()
{
    const char* value = std::getenv("VERITY_TEST_LOCKSTEP");
    return value != nullptr && std::string(value) == "1";
}

void Install(TimerService& timers, boost::asio::io_context& /*io*/)
{
    State& s = state();
    s.timers = &timers;
    s.mainThread = std::this_thread::get_id();
    timers.setManual(true);
    if (const char* path = std::getenv("VERITY_TEST_NPCNOW_FILE"); path != nullptr) {
        std::ifstream in(path);
        long long value = 0;
        while (in >> value) {
            s.npcNow.push_back(value);
        }
    }
    // The first randomize() runs in the form's constructor, before any console command: the trace's seeds come
    // from VERITY_TEST_SEEDS (a comma list), read here; test.seed can add more later.
    // VERITY_TEST_CLOCK="YYYY-MM-DD HH:MM:SS.mmm": Now() runs on the trace's clock from there (test.clock MS)
    if (const char* start = std::getenv("VERITY_TEST_CLOCK"); start != nullptr) {
        TraceClock& c = traceClock();
        int year = 0;
        int month = 0;
        int ms = 0;
        char sep[6] = {};
        std::istringstream in(start);
        in >> year >> sep[0] >> month >> sep[1] >> c.start.tm_mday >> c.start.tm_hour >> sep[2] >> c.start.tm_min >>
            sep[3] >> c.start.tm_sec >> sep[4] >> ms;
        if (in && sep[0] == '-' && sep[1] == '-' && sep[2] == ':' && sep[3] == ':' && sep[4] == '.') {
            c.start.tm_year = year - 1900;
            c.start.tm_mon = month - 1;
            c.startMs = ms;
            // VERITY_TEST_CLOCK_MS: the trace's ms while the form loads (the maps stamp their npcs then)
            if (const char* boot = std::getenv("VERITY_TEST_CLOCK_MS"); boot != nullptr) {
                c.offsetMs = std::atoll(boot);
            }
            Sysutils::SetLocalClock(readTraceClock);
        }
    }
    if (const char* list = std::getenv("VERITY_TEST_SEEDS"); list != nullptr) {
        std::istringstream in(list);
        std::string item;
        std::scoped_lock guard(s.lock);
        while (std::getline(in, item, ',')) {
            if (!item.empty()) {
                s.seeds.push_back(static_cast<std::uint32_t>(std::strtoul(item.c_str(), nullptr, 10)));
            }
        }
    }
    compat::test::SetSeedSource([]() -> std::optional<std::uint32_t> {
        State& st = state();
        std::scoped_lock guard(st.lock);
        if (st.seeds.empty()) {
            return std::nullopt;
        }
        const std::uint32_t seed = st.seeds.front();
        st.seeds.pop_front();
        return seed;
    });
    // VERITY_TEST_MAPLOAD="map:ms,...": while the form loads, opening ./maps/NNNNN.emf moves the trace's clock to the
    // ms the original began that map (its npcs are stamped with it) and notes the RNG state there (test.boot_rng)
    if (const char* list = std::getenv("VERITY_TEST_MAPLOAD"); list != nullptr) {
        std::istringstream in(list);
        std::string item;
        while (std::getline(in, item, ',')) {
            const auto colon = item.find(':');
            if (colon != std::string::npos) {
                s.mapLoadMs[std::atoi(item.c_str())] = std::atoll(item.c_str() + colon + 1);
            }
        }
    }
    compat::test::SetFileOpenObserver([](const char* fileName) {
        State& st = state();
        if (st.booted) {
            return; // the replay has begun: later reloads are play, not boot
        }
        const std::string name(fileName);
        const auto slash = name.find_last_of("/\\");
        const std::string base = name.substr(slash == std::string::npos ? 0 : slash + 1);
        if (base.size() != 9 || base.compare(5, 4, ".emf") != 0) {
            return;
        }
        const int map = std::atoi(base.c_str());
        st.mapOpened = true;
        if (const auto at = st.mapLoadMs.find(map); at != st.mapLoadMs.end()) {
            traceClock().offsetMs = at->second;
        }
        const auto& rng = compat::borland::ThreadState();
        st.mapLoadRng.emplace(map, std::make_pair(rng.lo(), rng.hi()));
    });
}

Classes::TThread::SyncHandler HoldingSynchronize(const std::atomic<bool>& stopping)
{
    return [&stopping](const Classes::TThread::Call& call) {
        auto done = std::make_shared<std::promise<void>>();
        auto future = done->get_future();
        {
            State& s = state();
            std::scoped_lock guard(s.lock);
            s.held.push_back({call, done});
        }
        while (future.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
            if (stopping) {
                throw Sysutils::Exception("Synchronize: the server is stopping");
            }
        }
        future.get();
    };
}

void AttachServer(Scktcomp::TServerSocket* server)
{
    state().server = server;
}

std::optional<std::string> Run(const std::string& command)
{
    if (command.rfind("test.", 0) != 0) {
        return std::nullopt;
    }
    State& s = state();
    s.booted = true;
    const long long value = argument(command);
    if (command.rfind("test.state", 0) == 0) {
        return describe();
    }
    if (command.rfind("test.set_tick ", 0) == 0 && value >= 0 && GUI != nullptr) {
        GUI->tick_counter = static_cast<int>(value);
        return describe();
    }
    if (command.rfind("test.tick ", 0) == 0 && value >= 0 && s.timers != nullptr) {
        if (s.npcArmed && GUI != nullptr && GUI->npc_control != nullptr) {
            s.npcActAtArm = GUI->npc_control->act_counter;
            s.npcReads = 0;
        }
        s.timers->fireMain(static_cast<int>(value));
        s.npcArmed = false;
        return describe();
    }
    // test.npcclock CHECK:MS,...: in the next test.tick, the respawn checks read the original's Now() steps
    if (command.rfind("test.npcclock ", 0) == 0) {
        s.npcSteps.clear();
        std::istringstream in(command.substr(command.find(' ') + 1));
        std::string item;
        while (std::getline(in, item, ',')) {
            if (const auto colon = item.find(':'); colon != std::string::npos) {
                s.npcSteps.emplace_back(std::atoll(item.c_str()), std::atoll(item.c_str() + colon + 1));
            }
        }
        s.npcArmed = !s.npcSteps.empty();
        return std::string("ok");
    }
    if (command.rfind("test.boot_rng ", 0) == 0) {
        const auto at = s.mapLoadRng.find(static_cast<int>(value));
        if (at == s.mapLoadRng.end()) {
            return std::string("error: map ") + std::to_string(value) + " was not loaded";
        }
        return "ok lo " + std::to_string(at->second.first) + " hi " + std::to_string(at->second.second);
    }
    if (command.rfind("test.clock ", 0) == 0 && value >= 0) {
        traceClock().offsetMs = value;
        return std::string("ok");
    }
    if (command.rfind("test.seed ", 0) == 0 && value >= 0) {
        std::scoped_lock guard(s.lock);
        s.seeds.push_back(static_cast<std::uint32_t>(value));
        return std::string("ok");
    }
    if (command.rfind("test.id ", 0) == 0 && value > 0 && s.server != nullptr) {
        s.server->testIds().forceNext(static_cast<int>(value));
        return std::string("ok");
    }
    if (command == "test.db_release") {
        Held next;
        {
            std::scoped_lock guard(s.lock);
            if (s.held.empty()) {
                return std::string("error: no database result is waiting");
            }
            next = std::move(s.held.front());
            s.held.pop_front();
        }
        try {
            next.call();
            next.done->set_value();
        } catch (...) {
            next.done->set_exception(std::current_exception());
        }
        return describe();
    }
    return "error: unknown test command '" + command + "'";
}

} // namespace verity::app::test

#endif
