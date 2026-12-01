#include "verity/tools/Process.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <cwchar>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "Win32Support.h"
#else
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif
#ifdef __APPLE__
#include <climits>
#include <mach-o/dyld.h>
#endif

namespace verity::tools {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
using namespace win32;

constexpr char kPathSeparator = ';';
#else
constexpr char kPathSeparator = ':';
#endif

std::vector<std::string> SplitAt(const std::string& text, char separator)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = text.find(separator, start);
        parts.push_back(text.substr(start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos) {
            return parts;
        }
        start = at + 1;
    }
}

#ifdef _WIN32
std::string Utf8Of(const fs::path& p)
{
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

#endif

} // namespace

bool EnvironmentNameLess::operator()(const std::string& a, const std::string& b) const
{
#ifdef _WIN32
    return Upper(a) < Upper(b);
#else
    return a < b;
#endif
}

Environment CurrentEnvironment()
{
    Environment env;
#ifdef _WIN32
    wchar_t* block = GetEnvironmentStringsW();
    if (block == nullptr) {
        return env;
    }
    for (const wchar_t* p = block; *p != L'\0'; p += std::wcslen(p) + 1) {
        const std::string entry = Narrow(p);
        const std::size_t eq = entry.find('=', 1); // "=C:=C:\..." are the shell's drive folders, not variables
        if (entry.empty() || entry[0] == '=' || eq == std::string::npos) {
            continue;
        }
        env[entry.substr(0, eq)] = entry.substr(eq + 1);
    }
    FreeEnvironmentStringsW(block);
#else
    for (char** p = environ; *p != nullptr; ++p) {
        const std::string entry = *p;
        const std::size_t eq = entry.find('=');
        if (eq != std::string::npos && eq > 0) {
            env[entry.substr(0, eq)] = entry.substr(eq + 1);
        }
    }
#endif
    return env;
}

std::optional<fs::path> FindProgram(const std::string& name, const Environment& env)
{
    if (name.empty()) {
        return std::nullopt;
    }
    if (name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
        return PathFromUtf8(name);
    }
    const auto path = env.find("PATH");
    if (path == env.end()) {
        return std::nullopt;
    }
    std::vector<std::string> extensions{""};
#ifdef _WIN32
    const auto pathext = env.find("PATHEXT");
    const std::vector<std::string> known =
        SplitAt(pathext == env.end() ? std::string(".COM;.EXE;.BAT;.CMD") : pathext->second, ';');
    const std::string ext = Upper(PathToUtf8(PathFromUtf8(name).extension()));
    const bool hasKnown =
        !ext.empty() && std::any_of(known.begin(), known.end(), [&](const std::string& k) { return Upper(k) == ext; });
    if (!hasKnown) {
        extensions = known;
    }
#endif
    for (const std::string& dir : SplitAt(path->second, kPathSeparator)) {
        if (dir.empty()) {
            continue;
        }
        for (const std::string& extension : extensions) {
            fs::path candidate = PathFromUtf8(dir) / PathFromUtf8(name + extension);
            std::error_code ignored;
            if (!fs::is_regular_file(candidate, ignored)) {
                continue;
            }
#ifndef _WIN32
            if (access(candidate.c_str(), X_OK) != 0) {
                continue;
            }
#endif
            return candidate;
        }
    }
    return std::nullopt;
}

int RunProcess(const std::vector<std::string>& arguments, const RunOptions& options)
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
#ifdef _WIN32
    const std::string extension = Upper(Utf8Of(program->extension()));
    if (!options.windowsCommandLine && (extension == ".BAT" || extension == ".CMD")) {
        throw std::runtime_error(Utf8Of(*program) + ": a batch file runs through cmd /c, with its command line");
    }
    std::wstring commandLine;
    if (options.windowsCommandLine) {
        commandLine = Wide(*options.windowsCommandLine);
    } else {
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            commandLine += (i > 0 ? L" " : L"") + Quoted(Wide(arguments[i]));
        }
    }
    std::wstring block;
    for (const auto& [name, value] : env) {
        block += Wide(name) + L"=" + Wide(value);
        block += L'\0';
    }
    block += L'\0';

    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE readEnd = nullptr;
    HANDLE writeEnd = nullptr;
    if (CreatePipe(&readEnd, &writeEnd, &inherit, 0) == FALSE) {
        throw std::runtime_error("cannot make a pipe: " + SystemMessage(GetLastError()));
    }
    Handle reader(readEnd);
    Handle writer(writeEnd);
    SetHandleInformation(reader.get(), HANDLE_FLAG_INHERIT, 0);
    Handle nul(
        CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr));

    // the child inherits these two handles and no other
    HANDLE inherited[] = {nul.get(), writer.get()};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> attributes(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (InitializeProcThreadAttributeList(list, 1, 0, &size) == FALSE ||
        UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, static_cast<void*>(inherited),
                                  sizeof(inherited), nullptr, nullptr) == FALSE) {
        throw std::runtime_error("cannot set up the child's handles: " + SystemMessage(GetLastError()));
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = nul.get();
    startup.StartupInfo.hStdOutput = writer.get();
    startup.StartupInfo.hStdError = writer.get();
    startup.lpAttributeList = list;
    DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT;
    if (options.lowPriority) {
        flags |= IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW;
    }
    const std::wstring folder = options.folder.empty() ? std::wstring() : options.folder.wstring();
    const std::wstring application = program->wstring();
    PROCESS_INFORMATION info{};
    const BOOL started =
        CreateProcessW(application.c_str(), commandLine.data(), nullptr, nullptr, TRUE, flags, block.data(),
                       folder.empty() ? nullptr : folder.c_str(), &startup.StartupInfo, &info);
    const DWORD startError = GetLastError();
    DeleteProcThreadAttributeList(list);
    if (started == FALSE) {
        throw std::runtime_error("cannot run " + arguments[0] + ": " + SystemMessage(startError));
    }
    Handle process(info.hProcess);
    Handle thread(info.hThread);
    writer.reset(); // the child holds the only write end now: the pipe ends when it does
    std::vector<char> buffer(std::size_t{1} << 16U);
    DWORD got = 0;
    while (::ReadFile(reader.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr) != FALSE &&
           got > 0) {
        if (options.out) {
            options.out(std::string_view(buffer.data(), got));
        }
    }
    WaitForSingleObject(process.get(), INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.get(), &code);
    return static_cast<int>(code);
#else
    int fds[2];
    if (pipe(fds) != 0) {
        throw std::runtime_error(std::string("cannot make a pipe: ") + std::strerror(errno));
    }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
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
    const pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        throw std::runtime_error(std::string("cannot run ") + arguments[0] + ": " + std::strerror(errno));
    }
    if (pid == 0) {
        if (options.lowPriority) {
            (void)setpriority(PRIO_PROCESS, 0, 19);
        }
        const int devNull = open("/dev/null", O_RDONLY);
        if (devNull >= 0) {
            dup2(devNull, 0);
        }
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        if (!folder.empty() && chdir(folder.c_str()) != 0) {
            _exit(127);
        }
        execve(path.c_str(), argv.data(), envp.data());
        _exit(127);
    }
    close(fds[1]);
    char buffer[1 << 16];
    while (true) {
        const ssize_t got = read(fds[0], buffer, sizeof(buffer));
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            break;
        }
        if (options.out) {
            options.out(std::string_view(buffer, static_cast<std::size_t>(got)));
        }
    }
    close(fds[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (WIFSIGNALED(status)) {
        return -WTERMSIG(status);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
#endif
}

ProcessOutput CaptureProcess(const std::vector<std::string>& arguments, RunOptions options)
{
    ProcessOutput result{0, {}};
    options.out = [&](std::string_view piece) { result.output.append(piece); };
    result.code = RunProcess(arguments, options);
    return result;
}

std::string ShownCommand(const std::vector<std::string>& arguments)
{
    std::string text;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        text += (i > 0 ? " " : "") + arguments[i];
    }
    if (text.size() <= 400) {
        return text;
    }
    return text.substr(0, 300) + " ... (" + std::to_string(arguments.size()) + " arguments)";
}

Environment VcvarsEnvironment(const fs::path& vcvars, Environment env)
{
#ifdef _WIN32
    RunOptions options;
    options.environment = &env;
    // cmd /u: the variables come as UTF-16, whatever the code page
    options.windowsCommandLine = "cmd /u /d /c \"\"" + Utf8Of(vcvars) + "\" >nul && set\"";
    const ProcessOutput dump = CaptureProcess({"cmd"}, options);
    if (dump.code != 0) {
        throw std::runtime_error(Utf8Of(vcvars.filename()) + " failed (" + std::to_string(dump.code) + ")");
    }
    std::wstring wide(dump.output.size() / 2, L'\0');
    std::memcpy(wide.data(), dump.output.data(), wide.size() * sizeof(wchar_t));
    for (const std::string& raw : SplitAt(Narrow(wide), '\n')) {
        const std::string line = raw.empty() || raw.back() != '\r' ? raw : raw.substr(0, raw.size() - 1);
        const std::size_t eq = line.find('=');
        if (eq != std::string::npos && eq > 0) {
            env[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }
#else
    (void)vcvars;
#endif
    return env;
}

fs::path ProgramPath()
{
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(size);
    return fs::path(buffer);
#elif defined(__APPLE__)
    char buffer[PATH_MAX];
    std::uint32_t size = sizeof buffer;
    if (_NSGetExecutablePath(buffer, &size) != 0) {
        throw std::runtime_error("this program's path is not known");
    }
    std::error_code error;
    const fs::path real = fs::canonical(buffer, error);
    return error ? fs::absolute(buffer) : real;
#else
    std::error_code error;
    const fs::path self = fs::read_symlink("/proc/self/exe", error);
    if (error) {
        throw std::runtime_error("this program's path is not known (/proc/self/exe)");
    }
    return self;
#endif
}

void LowerOwnPriority()
{
#ifdef _WIN32
    SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
#else
    errno = 0;
    (void)!nice(19);
#endif
}

Environment WithMsvcEnvironment(Environment env)
{
#ifdef _WIN32
    if (env.count("VCINSTALLDIR") > 0) {
        return env;
    }
    const auto programFiles = env.find("ProgramFiles(x86)");
    const fs::path vswhere =
        PathFromUtf8(programFiles == env.end() ? std::string("C:/Program Files (x86)") : programFiles->second) /
        "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
    if (!fs::exists(vswhere)) {
        throw std::runtime_error("Visual Studio not found (vswhere.exe missing)");
    }
    RunOptions options;
    options.environment = &env;
    const ProcessOutput found =
        CaptureProcess({Utf8Of(vswhere), "-latest", "-products", "*", "-property", "installationPath"}, options);
    const std::string install = Trim(found.output);
    if (found.code != 0 || install.empty()) {
        throw std::runtime_error("Visual Studio not found (vswhere found no installation)");
    }
    return VcvarsEnvironment(PathFromUtf8(install) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat", std::move(env));
#else
    return env;
#endif
}

} // namespace verity::tools
