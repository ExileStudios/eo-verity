// A verity-server under test, as every flow starts one: `--root FOLDER --forbid-port 8078 [--config FILE]`, the
// settings given through VERITY_* environment overrides (this process's own VERITY_* variables are left out, but for
// VERITY_DB_PASSWORD), no console window, and at BelowNormal priority on Windows, as the play watchdog starts the play
// server, while the flow driving it stays at Idle. At Idle a busy machine starves the server: its replies come seconds
// late and a flow's waits fail for no fault of the code. BelowNormal still yields to every normal program; elsewhere
// the server keeps the driver's niceness, which an unprivileged process cannot lower.
//
// Its stderr is its log (WaitFor reads it), its stdin and stdout its console (Command). Stop ends it through the
// console (shutdown), or kills it by its own handle when it does not end within a minute.
//
// BelowNormal is still starved when programs at Normal and above take every core (a game, a browser): the start-up
// (about 1.5 s of CPU in a Debug build, nearly all of it in FormCreate, which logs nothing) then gets a few ms a
// second and takes minutes. WaitForListening waits for it while it works, so only a start-up that stops working, or
// one that runs too long, fails.
#pragma once

#include "Net.h"

#include "verity/tools/Child.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::flows {

class Server {
public:
    // Throws std::runtime_error when it cannot be started.
    Server(const std::filesystem::path& exe, const std::filesystem::path& root,
           const std::map<std::string, std::string>& env, const std::optional<std::filesystem::path>& config = {});

    // Reads its log until a line holds `text`: true then, false when the log ends or `timeout` passes first.
    bool WaitFor(std::string_view text, Seconds timeout = Seconds(60));
    // WaitFor("listening:"), but past each `slice` without it the wait goes on while the server used a 600th of it
    // in CPU time (0.1 s a minute: it is starved, not stuck), up to ten slices in all. Where its CPU time cannot be
    // read, one slice.
    bool WaitForListening(Seconds slice = Seconds(60));
    // One console command and the line it answers (empty when it answers nothing within `timeout`).
    std::string Command(std::string_view line, Seconds timeout = Seconds(60));
    // "shutdown" on the console, its stdin closed; its exit code (killed after `timeout`). log() then holds every
    // line it wrote.
    int Stop(Seconds timeout = Seconds(60));
    // Its exit code and the rest of its log (the lines WaitFor had not read, each ended with LF), once it ends by
    // itself (killed after `timeout`). log() then holds every line it wrote.
    std::pair<int, std::string> Finish(Seconds timeout = Seconds(60));
    // Reads the log lines it has written so far, without waiting for more; log() then holds them.
    void Drain();
    // The next line on its console (stdout) without sending anything, as a command's second line; empty when none
    // comes within `timeout`.
    std::string ConsoleLine(Seconds timeout = Seconds(60));
    // Its exit code once it has ended (a crash, say), without waiting; none while it runs.
    std::optional<int> Exited();

    // Its log lines read so far (by WaitFor and Drain, and all of them once it has ended), without their ends.
    const std::vector<std::string>& log() const { return log_; }
    long long pid() const { return child_.pid(); }

private:
    enum class Found { Line, Ended, Timeout };
    Found ReadUntil(std::string_view text, Seconds timeout);
    std::pair<int, std::string> Ended(Seconds timeout);

    tools::ChildProcess child_;
    std::vector<std::string> log_;
};

// The environment a server under test runs with: this process's, without its VERITY_* variables but
// VERITY_DB_PASSWORD, then `overrides`.
tools::Environment ServerEnvironment(const std::map<std::string, std::string>& overrides);

} // namespace verity::flows
