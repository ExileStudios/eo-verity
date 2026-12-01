#include "verity/tools/Child.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#include "Win32Support.h"
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <libproc.h>
#include <mach/kern_return.h>
#include <mach/mach_time.h>
#endif
#endif

namespace verity::tools {

namespace fs = std::filesystem;
using Duration = std::chrono::duration<double>;

namespace {

// One of the child's output streams: the lines its reader thread has split off, and whether it has ended.
struct Pipe {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::string> lines;
    std::string partial;
    bool ended = false;
    std::thread reader;

    void Add(std::string_view piece)
    {
        const std::lock_guard lock(mutex);
        partial.append(piece);
        for (std::size_t end = partial.find('\n'); end != std::string::npos; end = partial.find('\n')) {
            std::string line = partial.substr(0, end);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            lines.push_back(std::move(line));
            partial.erase(0, end + 1);
        }
        changed.notify_all();
    }

    void End()
    {
        const std::lock_guard lock(mutex);
        if (!partial.empty()) {
            lines.push_back(std::move(partial));
            partial.clear();
        }
        ended = true;
        changed.notify_all();
    }
};

std::chrono::milliseconds Milliseconds(Duration d)
{
    return std::chrono::milliseconds(std::llround(std::max(0.0, d.count()) * 1000.0));
}

} // namespace

struct ChildProcess::State {
    Pipe out;
    Pipe err;
    std::optional<int> exitCode;
#ifdef _WIN32
    win32::Handle process;
    win32::Handle input;
    win32::Handle outRead;
    win32::Handle errRead;
#else
    pid_t pid = -1;
    int input = -1;
    int outRead = -1;
    int errRead = -1;
#endif

    Pipe& Of(Stream s) { return s == Stream::Out ? out : err; }
};

#ifdef _WIN32

namespace {

void ReadAll(HANDLE handle, Pipe& pipe)
{
    std::vector<char> buffer(std::size_t{1} << 14U);
    DWORD got = 0;
    while (::ReadFile(handle, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr) != FALSE && got > 0) {
        pipe.Add(std::string_view(buffer.data(), got));
    }
    pipe.End();
}

// A pipe whose `parentEnd` (the read end, or the write end for stdin) the child does not inherit.
void MakePipe(win32::Handle& childEnd, win32::Handle& parentEnd, bool childReads)
{
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE readEnd = nullptr;
    HANDLE writeEnd = nullptr;
    if (CreatePipe(&readEnd, &writeEnd, &inherit, 0) == FALSE) {
        throw std::runtime_error("cannot make a pipe: " + win32::SystemMessage(GetLastError()));
    }
    childEnd.reset(childReads ? readEnd : writeEnd);
    parentEnd.reset(childReads ? writeEnd : readEnd);
    SetHandleInformation(parentEnd.get(), HANDLE_FLAG_INHERIT, 0);
}

} // namespace

ChildProcess::ChildProcess(const std::vector<std::string>& arguments, const ChildOptions& options)
    : state_(std::make_unique<State>())
{
    if (arguments.empty()) {
        throw std::runtime_error("no program to run");
    }
    const Environment current = options.environment == nullptr ? CurrentEnvironment() : Environment{};
    const Environment& env = options.environment == nullptr ? current : *options.environment;
    const auto program = FindProgram(arguments[0], env);
    if (!program) {
        throw std::runtime_error(arguments[0] + " not found on PATH");
    }
    std::wstring commandLine;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        commandLine += (i > 0 ? L" " : L"") + win32::Quoted(win32::Wide(arguments[i]));
    }
    std::wstring block;
    for (const auto& [name, value] : env) {
        block += win32::Wide(name) + L"=" + win32::Wide(value);
        block += L'\0';
    }
    block += L'\0';

    win32::Handle inChild;
    win32::Handle outChild;
    win32::Handle errChild;
    MakePipe(inChild, state_->input, true);
    MakePipe(outChild, state_->outRead, false);
    MakePipe(errChild, state_->errRead, false);
    HANDLE inherited[] = {inChild.get(), outChild.get(), errChild.get()};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> attributes(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (InitializeProcThreadAttributeList(list, 1, 0, &size) == FALSE ||
        UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, static_cast<void*>(inherited),
                                  sizeof(inherited), nullptr, nullptr) == FALSE) {
        throw std::runtime_error("cannot set up the child's handles: " + win32::SystemMessage(GetLastError()));
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = inChild.get();
    startup.StartupInfo.hStdOutput = outChild.get();
    startup.StartupInfo.hStdError = errChild.get();
    startup.lpAttributeList = list;
    const DWORD priority = options.priority == ChildPriority::Idle ? IDLE_PRIORITY_CLASS : BELOW_NORMAL_PRIORITY_CLASS;
    const DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW | priority;
    const std::wstring folder = options.folder.empty() ? std::wstring() : options.folder.wstring();
    const std::wstring application = program->wstring();
    PROCESS_INFORMATION info{};
    const BOOL started =
        CreateProcessW(application.c_str(), commandLine.data(), nullptr, nullptr, TRUE, flags, block.data(),
                       folder.empty() ? nullptr : folder.c_str(), &startup.StartupInfo, &info);
    const DWORD startError = GetLastError();
    DeleteProcThreadAttributeList(list);
    if (started == FALSE) {
        throw std::runtime_error("cannot run " + arguments[0] + ": " + win32::SystemMessage(startError));
    }
    state_->process.reset(info.hProcess);
    CloseHandle(info.hThread);
    // The child holds its ends now: each output pipe ends when it does.
    inChild.reset();
    outChild.reset();
    errChild.reset();
    state_->out.reader = std::thread(ReadAll, state_->outRead.get(), std::ref(state_->out));
    state_->err.reader = std::thread(ReadAll, state_->errRead.get(), std::ref(state_->err));
}

bool ChildProcess::Write(std::string_view bytes)
{
    while (!bytes.empty()) {
        DWORD wrote = 0;
        if (state_->input.get() == nullptr || ::WriteFile(state_->input.get(), bytes.data(),
                                                          static_cast<DWORD>(bytes.size()), &wrote, nullptr) == FALSE) {
            return false;
        }
        bytes.remove_prefix(wrote);
    }
    return true;
}

void ChildProcess::CloseInput()
{
    state_->input.reset();
}

std::optional<int> ChildProcess::Wait(Duration timeout)
{
    if (!state_->exitCode) {
        const auto ms = Milliseconds(timeout).count();
        const DWORD wait = ms > 0x7FFFFFFF ? INFINITE : static_cast<DWORD>(ms);
        if (WaitForSingleObject(state_->process.get(), wait) != WAIT_OBJECT_0) {
            return std::nullopt;
        }
        DWORD code = 1;
        GetExitCodeProcess(state_->process.get(), &code);
        state_->exitCode = static_cast<int>(code);
    }
    return state_->exitCode;
}

void ChildProcess::Kill()
{
    if (!state_->exitCode) {
        TerminateProcess(state_->process.get(), 1);
    }
}

long long ChildProcess::pid() const
{
    return static_cast<long long>(GetProcessId(state_->process.get()));
}

std::optional<Duration> ChildProcess::CpuTime() const
{
    FILETIME created{};
    FILETIME exited{};
    FILETIME kernel{};
    FILETIME user{};
    if (GetProcessTimes(state_->process.get(), &created, &exited, &kernel, &user) == FALSE) {
        return std::nullopt;
    }
    const auto ticks = [](const FILETIME& t) {
        return (static_cast<unsigned long long>(t.dwHighDateTime) << 32U) | t.dwLowDateTime;
    };
    return Duration(static_cast<double>(ticks(kernel) + ticks(user)) / 1e7); // 100 ns ticks
}

#else

namespace {

void ReadAll(int fd, Pipe& pipe)
{
    char buffer[1 << 14];
    for (;;) {
        const ssize_t got = ::read(fd, buffer, sizeof buffer);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            break;
        }
        pipe.Add(std::string_view(buffer, static_cast<std::size_t>(got)));
    }
    pipe.End();
}

void MakePipe(int fds[2])
{
    if (pipe(fds) != 0) {
        throw std::runtime_error(std::string("cannot make a pipe: ") + std::strerror(errno));
    }
}

} // namespace

ChildProcess::ChildProcess(const std::vector<std::string>& arguments, const ChildOptions& options)
    : state_(std::make_unique<State>())
{
    if (arguments.empty()) {
        throw std::runtime_error("no program to run");
    }
    // A write to a child that has gone is an error the caller sees (EPIPE), not a signal that ends this process.
    std::signal(SIGPIPE, SIG_IGN);
    const Environment current = options.environment == nullptr ? CurrentEnvironment() : Environment{};
    const Environment& env = options.environment == nullptr ? current : *options.environment;
    const auto program = FindProgram(arguments[0], env);
    if (!program) {
        throw std::runtime_error(arguments[0] + " not found on PATH");
    }
    std::vector<std::string> entries;
    for (const auto& [name, value] : env) {
        entries.push_back(name + "=" + value);
    }
    std::vector<char*> envp;
    for (std::string& e : entries) {
        envp.push_back(e.data());
    }
    envp.push_back(nullptr);
    std::vector<std::string> args = arguments;
    std::vector<char*> argv;
    for (std::string& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    const std::string path = program->string();
    const std::string folder = options.folder.string();
    int in[2];
    int out[2];
    int err[2];
    MakePipe(in);
    MakePipe(out);
    MakePipe(err);
    for (const int fd : {in[1], out[0], err[0]}) {
        fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
    const pid_t pid = fork();
    if (pid < 0) {
        for (const int fd : {in[0], in[1], out[0], out[1], err[0], err[1]}) {
            close(fd);
        }
        throw std::runtime_error(std::string("cannot run ") + arguments[0] + ": " + std::strerror(errno));
    }
    if (pid == 0) {
        if (options.priority == ChildPriority::Idle) {
            (void)setpriority(PRIO_PROCESS, 0, 19);
        }
        dup2(in[0], 0);
        dup2(out[1], 1);
        dup2(err[1], 2);
        if (!folder.empty() && chdir(folder.c_str()) != 0) {
            _exit(127);
        }
        execve(path.c_str(), argv.data(), envp.data());
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    close(err[1]);
    state_->pid = pid;
    state_->input = in[1];
    state_->outRead = out[0];
    state_->errRead = err[0];
    state_->out.reader = std::thread(ReadAll, state_->outRead, std::ref(state_->out));
    state_->err.reader = std::thread(ReadAll, state_->errRead, std::ref(state_->err));
}

bool ChildProcess::Write(std::string_view bytes)
{
    while (!bytes.empty()) {
        if (state_->input < 0) {
            return false;
        }
        const ssize_t wrote = ::write(state_->input, bytes.data(), bytes.size());
        if (wrote < 0 && errno == EINTR) {
            continue;
        }
        if (wrote <= 0) {
            return false;
        }
        bytes.remove_prefix(static_cast<std::size_t>(wrote));
    }
    return true;
}

void ChildProcess::CloseInput()
{
    if (state_->input >= 0) {
        close(state_->input);
        state_->input = -1;
    }
}

std::optional<int> ChildProcess::Wait(Duration timeout)
{
    const auto end = std::chrono::steady_clock::now() + Milliseconds(timeout);
    while (!state_->exitCode) {
        int status = 0;
        const pid_t done = waitpid(state_->pid, &status, WNOHANG);
        if (done == state_->pid) {
            state_->exitCode = WIFSIGNALED(status) ? -WTERMSIG(status) : WIFEXITED(status) ? WEXITSTATUS(status) : 1;
            break;
        }
        if (done < 0 && errno != EINTR) {
            state_->exitCode = 1;
            break;
        }
        if (std::chrono::steady_clock::now() >= end) {
            return std::nullopt;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return state_->exitCode;
}

void ChildProcess::Kill()
{
    if (!state_->exitCode) {
        ::kill(state_->pid, SIGKILL);
    }
}

long long ChildProcess::pid() const
{
    return static_cast<long long>(state_->pid);
}

#if defined(__APPLE__)
// proc_pid_rusage's user and system times, in Mach absolute time units (nanoseconds on Intel, not on Apple
// Silicon): mach_timebase_info's ratio makes them nanoseconds.
std::optional<Duration> ChildProcess::CpuTime() const
{
    if (state_->exitCode) {
        return std::nullopt;
    }
    rusage_info_v2 usage{};
    if (proc_pid_rusage(state_->pid, RUSAGE_INFO_V2, reinterpret_cast<rusage_info_t*>(&usage)) != 0) {
        return std::nullopt;
    }
    mach_timebase_info_data_t timebase{};
    if (mach_timebase_info(&timebase) != KERN_SUCCESS || timebase.denom == 0) {
        return std::nullopt;
    }
    const double ticks = static_cast<double>(usage.ri_user_time) + static_cast<double>(usage.ri_system_time);
    return Duration(ticks * static_cast<double>(timebase.numer) / static_cast<double>(timebase.denom) / 1e9);
}
#else
// /proc/PID/stat: utime and stime, the 14th and 15th fields, in clock ticks; the 2nd field, the program's name in
// parentheses, may hold blanks, so the count starts after its closing parenthesis. A system without /proc (a BSD)
// gives none.
std::optional<Duration> ChildProcess::CpuTime() const
{
    if (state_->exitCode) {
        return std::nullopt;
    }
    std::ifstream in("/proc/" + std::to_string(state_->pid) + "/stat");
    const std::string stat{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const std::size_t name = stat.rfind(')');
    const long hz = sysconf(_SC_CLK_TCK);
    if (name == std::string::npos || hz <= 0) {
        return std::nullopt;
    }
    std::istringstream fields(stat.substr(name + 1));
    std::string field;
    for (int i = 3; i < 14 && fields >> field; ++i) {
    }
    unsigned long long user = 0;
    unsigned long long system = 0;
    if (!(fields >> user >> system)) {
        return std::nullopt;
    }
    return Duration(static_cast<double>(user + system) / static_cast<double>(hz));
}
#endif

#endif

ChildProcess::~ChildProcess()
{
    CloseInput();
    if (!Wait(Duration(0))) {
        Kill();
        (void)Wait(Duration(3600));
    }
    for (Pipe* pipe : {&state_->out, &state_->err}) {
        if (pipe->reader.joinable()) {
            pipe->reader.join();
        }
    }
#ifndef _WIN32
    for (const int fd : {state_->outRead, state_->errRead}) {
        if (fd >= 0) {
            close(fd);
        }
    }
#endif
}

ChildProcess::Read ChildProcess::ReadLine(Stream stream, Duration timeout)
{
    Pipe& pipe = state_->Of(stream);
    std::unique_lock lock(pipe.mutex);
    const bool ready =
        pipe.changed.wait_for(lock, Milliseconds(timeout), [&] { return !pipe.lines.empty() || pipe.ended; });
    if (!pipe.lines.empty()) {
        Read read{Read::Status::Line, std::move(pipe.lines.front())};
        pipe.lines.pop_front();
        return read;
    }
    return {ready ? Read::Status::Ended : Read::Status::Timeout, {}};
}

std::string ChildProcess::Rest(Stream stream)
{
    Pipe& pipe = state_->Of(stream);
    std::unique_lock lock(pipe.mutex);
    pipe.changed.wait(lock, [&] { return pipe.ended; });
    std::string text;
    for (std::string& line : pipe.lines) {
        text += line + "\n";
    }
    pipe.lines.clear();
    return text;
}

} // namespace verity::tools
