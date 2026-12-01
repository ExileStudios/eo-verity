#include "Flow.h"

#include "verity/tools/Child.h"
#include "verity/tools/Process.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <random>
#include <stdexcept>
#include <system_error>
#include <thread>

namespace verity::flows {

namespace fs = std::filesystem;

Arguments::Arguments(const std::vector<std::string>& args, const std::set<std::string>& values,
                     const std::set<std::string>& flags)
{
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--help" || arg == "-h") {
            help = true;
            continue;
        }
        const std::size_t eq = arg.find('=');
        const std::string name = arg.substr(0, eq);
        if (values.count(name) != 0) {
            if (eq != std::string::npos) {
                values_[name] = arg.substr(eq + 1);
            } else if (i + 1 < args.size()) {
                values_[name] = args[++i];
            } else {
                throw std::invalid_argument(name + " needs a value");
            }
        } else if (flags.count(arg) != 0) {
            flags_.insert(arg);
        } else {
            throw std::invalid_argument("unknown argument " + arg);
        }
    }
}

bool Arguments::Flag(const std::string& name) const
{
    return flags_.count(name) != 0;
}

std::optional<std::string> Arguments::Value(const std::string& name) const
{
    const auto it = values_.find(name);
    return it == values_.end() ? std::nullopt : std::optional<std::string>(it->second);
}

std::string Arguments::Value(const std::string& name, const std::string& fallback) const
{
    return Value(name).value_or(fallback);
}

std::string Arguments::Required(const std::string& name) const
{
    const auto value = Value(name);
    if (!value) {
        throw std::invalid_argument("the following argument is required: " + name);
    }
    return *value;
}

fs::path Arguments::RequiredPath(const std::string& name) const
{
    return fs::absolute(PathOf(Required(name)));
}

std::optional<fs::path> Arguments::Path(const std::string& name) const
{
    const auto value = Value(name);
    return value ? std::optional<fs::path>(fs::absolute(PathOf(*value))) : std::nullopt;
}

std::string Utf8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

fs::path PathOf(const std::string& utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

void Sleep(Seconds seconds)
{
    std::this_thread::sleep_for(seconds);
}

std::string Latin1(std::string_view bytes)
{
    std::string out;
    for (const char c : bytes) {
        const auto b = static_cast<unsigned char>(c);
        if (b < 0x80) {
            out += c;
        } else {
            out += static_cast<char>(0xC0U | (static_cast<unsigned>(b) >> 6U));
            out += static_cast<char>(0x80U | (b & 0x3FU));
        }
    }
    return out;
}

std::string Hex(std::string_view bytes)
{
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::string out;
    for (const char c : bytes) {
        const auto b = static_cast<unsigned char>(c);
        out += kDigits[b >> 4U];
        out += kDigits[b & 15U];
    }
    return out;
}

std::string ResultText(const Json& value)
{
    tools::JsonWriting writing;
    writing.indent = 2;
    writing.sortKeys = true;
    return tools::WriteJson(value, writing);
}

bool SameResult(const Json& a, const Json& b)
{
    return ResultText(a) == ResultText(b);
}

Json Object(std::vector<std::pair<std::string, Json>> members)
{
    Json object = Json::Object();
    for (auto& [name, value] : members) {
        object.set(name, std::move(value));
    }
    return object;
}

void Dbtool(const fs::path& dbtool, const std::vector<std::string>& args)
{
    std::vector<std::string> command{Utf8(dbtool)};
    command.insert(command.end(), args.begin(), args.end());
    const tools::ProcessOutput done = tools::CaptureProcess(command);
    if (done.code != 0) {
        throw FlowError("dbtool " + args.front() + ": " + done.output);
    }
}

ToolRun RunTool(const std::vector<std::string>& args, const ToolOptions& options)
{
    tools::ChildOptions childOptions;
    childOptions.environment = options.environment;
    childOptions.folder = options.folder;
    tools::ChildProcess child(args, childOptions);
    if (!options.input.empty()) {
        child.Write(options.input);
    }
    child.CloseInput();
    const std::optional<int> code = child.Wait(options.timeout);
    if (!code) {
        child.Kill();
        throw FlowError(args.front() + " did not end within " +
                        std::to_string(static_cast<long long>(options.timeout.count())) + " s");
    }
    std::string out = child.Rest(tools::ChildProcess::Stream::Out);
    return {*code, std::move(out), child.Rest(tools::ChildProcess::Stream::Err)};
}

void Remove(const fs::path& path)
{
    std::error_code ignored;
    tools::RemoveAll(path, ignored);
}

fs::path TemporaryFolder(const std::string& prefix)
{
    std::random_device device;
    for (;;) {
        const fs::path folder = fs::temp_directory_path() / PathOf(prefix + std::to_string(device()));
        if (fs::create_directory(folder)) {
            return folder;
        }
    }
}

void CopyFolder(const fs::path& from, const fs::path& to, const std::function<bool(const std::string&)>& skip)
{
    fs::create_directories(to);
    for (const auto& entry : fs::directory_iterator(from)) {
        if (skip(Utf8(entry.path().filename()))) {
            continue;
        }
        if (entry.is_directory()) {
            CopyFolder(entry.path(), to / entry.path().filename(), skip);
        } else {
            fs::copy_file(entry.path(), to / entry.path().filename());
        }
    }
}

bool Checks::operator()(bool ok, const std::string& what)
{
    Line((ok ? "PASS " : "FAIL ") + what);
    if (!ok) {
        failures_.push_back(what);
    }
    return ok;
}

void Checks::Line(const std::string& text)
{
    const std::string line = text + "\n";
    std::fwrite(line.data(), 1, line.size(), stdout);
    std::fflush(stdout);
}

} // namespace verity::flows
