// A child process the tools talk to while it runs (a server under test): pipes on its stdin, stdout and stderr, its
// output read line by line with a deadline, its exit waited for with one. Two threads read its output as it comes,
// so a child that writes much is never blocked on a full pipe.
#pragma once

#include "verity/tools/Process.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::tools {

enum class ChildPriority {
    Idle,        // the lowest (nice 19 elsewhere)
    BelowNormal, // Windows' BelowNormal; elsewhere the parent's niceness, which an unprivileged process cannot lower
};

struct ChildOptions {
    std::filesystem::path folder;             // where it runs; empty: this process's folder
    const Environment* environment = nullptr; // null: this process's
    ChildPriority priority = ChildPriority::Idle;
};

class ChildProcess {
public:
    enum class Stream { Out, Err };
    struct Read {
        enum class Status { Line, Timeout, Ended } status;
        std::string line; // without its end (LF or CRLF); the last line of a stream may have none
    };

    // Starts `arguments` (the program, looked up as RunProcess looks it up, then its arguments), with no console
    // window on Windows; throws std::runtime_error when it cannot be started.
    ChildProcess(const std::vector<std::string>& arguments, const ChildOptions& options);
    // Kills the child if it still runs (only this child, by its own handle), then waits for it.
    ~ChildProcess();
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    // The next line of `stream`, waiting at most `timeout`.
    Read ReadLine(Stream stream, std::chrono::duration<double> timeout);
    // What `stream` holds that was not read yet, once the child has ended and the stream with it: its lines, each
    // ended with LF. Waits for the stream to end.
    std::string Rest(Stream stream);
    // Writes to its stdin; false when the child no longer reads it.
    bool Write(std::string_view bytes);
    void CloseInput();
    // Its exit code once it has ended within `timeout` (on POSIX, minus the signal's number when a signal ended it).
    std::optional<int> Wait(std::chrono::duration<double> timeout);
    // Ends it at once (TerminateProcess, SIGKILL).
    void Kill();
    // The CPU time it has used so far, user and kernel, on all its threads (Windows, Linux's /proc, macOS's
    // proc_pid_rusage); none where the system does not say (a BSD) or once it has been waited for there.
    std::optional<std::chrono::duration<double>> CpuTime() const;
    long long pid() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace verity::tools
