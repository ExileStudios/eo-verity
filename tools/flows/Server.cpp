#include "Server.h"

namespace verity::flows {

namespace fs = std::filesystem;
using Status = tools::ChildProcess::Read::Status;
using Stream = tools::ChildProcess::Stream;

namespace {

std::string Utf8(const fs::path& p)
{
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

std::vector<std::string> Arguments(const fs::path& exe, const fs::path& root, const std::optional<fs::path>& config)
{
    std::vector<std::string> args{Utf8(exe), "--root", Utf8(root), "--forbid-port", std::to_string(kForbiddenPort)};
    if (config) {
        args.insert(args.end(), {"--config", Utf8(*config)});
    }
    return args;
}

tools::ChildOptions Options(const tools::Environment& env)
{
    tools::ChildOptions options;
    options.environment = &env;
    options.priority = tools::ChildPriority::BelowNormal;
    return options;
}

} // namespace

tools::Environment ServerEnvironment(const std::map<std::string, std::string>& overrides)
{
    tools::Environment env;
    for (const auto& [name, value] : tools::CurrentEnvironment()) {
        if (name.rfind("VERITY_", 0) != 0 || name == "VERITY_DB_PASSWORD") {
            env[name] = value;
        }
    }
    for (const auto& [name, value] : overrides) {
        env[name] = value;
    }
    return env;
}

Server::Server(const fs::path& exe, const fs::path& root, const std::map<std::string, std::string>& env,
               const std::optional<fs::path>& config)
    : child_(Arguments(exe, root, config), Options(ServerEnvironment(env)))
{
}

Server::Found Server::ReadUntil(std::string_view text, Seconds timeout)
{
    const auto end = Clock::now() + std::chrono::duration_cast<Clock::duration>(timeout);
    for (;;) {
        const Seconds left = std::chrono::duration_cast<Seconds>(end - Clock::now());
        if (left <= Seconds(0)) {
            return Found::Timeout;
        }
        const auto read = child_.ReadLine(Stream::Err, left);
        if (read.status != Status::Line) {
            return read.status == Status::Ended ? Found::Ended : Found::Timeout;
        }
        log_.push_back(read.line);
        if (read.line.find(text) != std::string::npos) {
            return Found::Line;
        }
    }
}

bool Server::WaitFor(std::string_view text, Seconds timeout)
{
    return ReadUntil(text, timeout) == Found::Line;
}

bool Server::WaitForListening(Seconds slice)
{
    constexpr int kSlices = 10;
    const Seconds working = slice / 600; // 0.1 s a minute
    auto before = child_.CpuTime();
    for (int i = 0; i < kSlices; ++i) {
        const Found found = ReadUntil("listening:", slice);
        if (found != Found::Timeout) {
            return found == Found::Line;
        }
        const auto now = child_.CpuTime();
        if (!before || !now || *now - *before < working) {
            return false;
        }
        before = now;
    }
    return false;
}

std::string Server::Command(std::string_view line, Seconds timeout)
{
    child_.Write(std::string(line) + "\n");
    return ConsoleLine(timeout);
}

std::string Server::ConsoleLine(Seconds timeout)
{
    const auto read = child_.ReadLine(Stream::Out, timeout);
    std::string answer = read.status == Status::Line ? read.line : std::string();
    while (!answer.empty() && (answer.back() == ' ' || answer.back() == '\t')) {
        answer.pop_back();
    }
    return answer;
}

std::pair<int, std::string> Server::Ended(Seconds timeout)
{
    std::optional<int> code = child_.Wait(timeout);
    if (!code) {
        child_.Kill(); // this server only, by its own handle
        code = child_.Wait(Seconds(60));
    }
    const std::string rest = child_.Rest(Stream::Err);
    for (std::size_t at = 0; at < rest.size();) {
        const std::size_t end = rest.find('\n', at);
        log_.push_back(rest.substr(at, end - at));
        at = end + 1;
    }
    return {code.value_or(-1), rest};
}

int Server::Stop(Seconds timeout)
{
    child_.Write("shutdown\n");
    child_.CloseInput();
    return Ended(timeout).first;
}

void Server::Drain()
{
    for (auto read = child_.ReadLine(Stream::Err, Seconds(0)); read.status == Status::Line;
         read = child_.ReadLine(Stream::Err, Seconds(0))) {
        log_.push_back(read.line);
    }
}

std::optional<int> Server::Exited()
{
    return child_.Wait(Seconds(0));
}

std::pair<int, std::string> Server::Finish(Seconds timeout)
{
    return Ended(timeout);
}

} // namespace verity::flows
