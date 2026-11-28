#include "WalkFlow.h"

#include "Flow.h"
#include "Walk.h"

namespace verity::flows::walk {

namespace fs = std::filesystem;

namespace {

std::string Tile(long long x, long long y)
{
    return "(" + std::to_string(x) + ", " + std::to_string(y) + ")";
}

struct Options {
    fs::path exe;
    fs::path dbtool;
    fs::path root;
};

// Runs `hunt` on the game until it returns true (it made its check) or the deadline passes; prints the server's last
// log lines when it throws, and stops the server and removes its database whatever happened.
template <class Hunt> void Play(Game& game, Checks& check, const std::string& missed, Hunt&& hunt)
{
    Finally(
        [&] {
            try {
                const auto deadline = std::chrono::steady_clock::now() +
                                      std::chrono::duration_cast<std::chrono::steady_clock::duration>(kDeadline);
                while (std::chrono::steady_clock::now() < deadline) {
                    if (hunt()) {
                        return;
                    }
                }
                check(false, missed);
            } catch (...) {
                Checks::Line(LastLog(*game.started.server));
                throw;
            }
        },
        [&] {
            game.started.server->Stop();
            Remove(game.db);
        });
}

void RefusedStep(const Options& o, bool refresh, Checks& check)
{
    const std::string label = refresh ? "on" : "off";
    const auto [mapId, npcX, npcY] = SlowSpawn(o.root / "maps");
    Game game = NewGame(o.exe, o.dbtool, o.root, label, {{"VERITY_SERVER_REFUSED_STEP_REFRESH", label}},
                        {{"nav_map", Value(mapId)}, {"nav_x", Value(npcX - 1)}, {"nav_y", Value(npcY)}});
    Client& c = *game.client;
    Play(game, check, label + ": no step onto a standing npc's tile in 90 s", [&] {
        const View view = c.Look();
        const auto near = Beside(view, std::nullopt);
        if (!near) {
            Towards(c, view, std::nullopt);
            return false;
        }
        const auto [direction, index] = *near;
        const std::vector<Packet> answers = c.Step(direction, view.x, view.y);
        if (!Has(answers, OP_MOVE, {AC_RESULT}).empty()) {
            return false; // the npc stepped away first: the step was taken
        }
        const std::vector<std::string> refreshes = Has(answers, OP_REFRESH, {AC_RESULT});
        const View after = c.Look();
        const Npc npc = *view.Find(index);
        const std::string at = "npc " + std::to_string(index) + "'s tile at " + Tile(npc.x, npc.y);
        if (refresh) {
            std::optional<View> got;
            if (!refreshes.empty()) {
                got = ParseRefresh(refreshes.front(), c.name);
            }
            check(got && got->x == view.x && got->y == view.y,
                  "on: a step onto " + at + " from " + std::to_string(view.x) + "," + std::to_string(view.y) +
                      " is answered with a refresh of the player's own tile (" + (got ? Tile(got->x, got->y) : "None") +
                      ")");
        } else {
            const Npc* moved = after.Find(index);
            if (moved == nullptr || moved->x != npc.x || moved->y != npc.y) {
                return false; // the npc moved on since: whether it stood there for the step is not known
            }
            check(refreshes.empty(), "off: a step onto " + at + " gets no answer, as in the original (" +
                                         std::to_string(refreshes.size()) + " refresh(es))");
        }
        check(after.x == view.x && after.y == view.y,
              label + ": the server keeps the player on " + std::to_string(view.x) + "," + std::to_string(view.y) +
                  " (" + std::to_string(after.x) + "," + std::to_string(after.y) + ")");
        return true;
    });
}

void FirstSwing(const Options& o, Checks& check)
{
    Columns columns{{"nav_map", Value(1LL)}, {"nav_x", Value(12LL)}, {"nav_y", Value(9LL)}};
    for (auto& column : Fighter()) {
        columns.push_back(column);
    }
    Game game = NewGame(o.exe, o.dbtool, o.root, "swing", {}, columns);
    Client& c = *game.client;
    const std::set<long long> snakes{kSnake};
    Play(game, check, "no swing at a snake beside the player in 90 s", [&] {
        const View view = c.Look();
        const auto near = Beside(view, snakes);
        if (!near) {
            Towards(c, view, snakes);
            return false;
        }
        const auto [direction, index] = *near;
        const std::vector<Packet> answers = c.Swing(direction);
        const std::vector<std::string> answered = Has(answers, OP_NPC, {AC_RESULT, AC_CONFIRM, AC_HIT});
        // A swing at an empty tile gets no answer (Attack_Execute finds no npc there) [code]. The snake wanders on its
        // own clock, and the swing goes out kActionGap after the view: it may step off before the swing reaches the
        // server and back before the next view. Every step it takes in range is an NPC SET [code], so a snake that
        // moved since the view is a new try, and one that did not must be hit.
        const auto moved = NpcMoves(answers, index);
        if (answered.empty()) {
            if (!moved.empty()) {
                return false;
            }
            const View again = c.Look();
            const Npc* now = again.Find(index);
            const Npc* then = view.Find(index);
            if (now == nullptr || now->x != then->x || now->y != then->y) {
                return false;
            }
        }
        std::string steps;
        for (const auto& [x, y] : moved) {
            steps += (steps.empty() ? "" : ", ") + Tile(x, y);
        }
        check(!answered.empty(), "the first swing at snake " + std::to_string(index) +
                                     " beside the player is answered (" + std::to_string(answered.size()) +
                                     " answer(s); its steps meanwhile: [" + steps + "])");
        return true;
    });
}

} // namespace

int WalkFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--dbtool", "--root"}, {});
    if (a.help) {
        Checks::Line("usage: verity-flow walk --exe EXE --dbtool DBTOOL --root ROOT");
        return 0;
    }
    const Options o{a.RequiredPath("--exe"), a.RequiredPath("--dbtool"), a.RequiredPath("--root")};
    Checks check;
    RefusedStep(o, true, check);
    RefusedStep(o, false, check);
    FirstSwing(o, check);
    const std::size_t failed = check.failures().size();
    Checks::Line("walk flow: " + (failed == 0 ? std::string("OK") : std::to_string(failed) + " check(s) failed"));
    return failed == 0 ? 0 : 1;
}

} // namespace verity::flows::walk
