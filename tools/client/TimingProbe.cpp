#include "TimingProbe.h"

#include "Arguments.h"

#include "verity/tools/Process.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <optional>
#include <stdexcept>

namespace verity::clientdev::timing {

namespace fs = std::filesystem;

namespace {

// The model (SEMANTICS.md #13): XP's clock interrupt is 64 Hz (15.625 ms) by default and 1024 Hz (0.9765625 ms)
// while a process holds timeBeginPeriod(1), as timeSetEvent does. The multimedia timer keeps its own 12 ms schedule;
// WM_TIMER fires on the first interrupt at or after its due time; Sleep(n) wakes on the first interrupt at or after n.
const std::map<std::pair<std::string, std::string>, std::string>& TimingModel()
{
    static const std::map<std::pair<std::string, std::string>, std::string> timingModel = {
        {{"ttimer", "ttimer"}, "15.625 (1 interrupt of 15.625 ms)"},
        {{"mm", "mm"}, "12.000"},
        {{"client", "mm"}, "12.000"},
        {{"client", "ttimer"}, "12.695 (13 interrupts of 0.9765625 ms)"},
        {{"client", "sleep1"}, "1 to 2 (0.977 to 1.953)"},
        {{"intro", "mm"}, "12.000"},
        {{"intro", "sleep10"}, "10 to 11 (10.742 typical: 11 interrupts)"},
    };
    return timingModel;
}

// printf formatting into a string (the summary's columns are printf's). MinGW's "printf" archetype is the Microsoft
// runtime's, which has no %zu; its libstdc++ builds with __USE_MINGW_ANSI_STDIO, whose vsnprintf is C99's (gnu_printf).
#if defined(__MINGW32__)
__attribute__((format(gnu_printf, 1, 2)))
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
std::string Format(const char* format, ...)
{
    std::va_list values{};
    va_start(values, format);
    std::va_list again{};
    va_copy(again, values);
    const int size = std::vsnprintf(nullptr, 0, format, values);
    va_end(values);
    std::string text(static_cast<std::size_t>(std::max(size, 0)) + 1, '\0');
    std::vsnprintf(text.data(), text.size(), format, again);
    va_end(again);
    text.pop_back();
    return text;
}

// The value at `fraction` of the sorted values, by the nearest rank (ties to even).
double Percentile(std::vector<double> values, double fraction)
{
    std::sort(values.begin(), values.end());
    const double rank = std::nearbyint(fraction * static_cast<double>(values.size() - 1));
    const auto index = static_cast<std::size_t>(std::clamp(rank, 0.0, static_cast<double>(values.size() - 1)));
    return values[index];
}

double Mean(const std::vector<double>& values)
{
    return ExactSum(values) / static_cast<double>(values.size());
}

double Median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    const std::size_t middle = values.size() / 2;
    return values.size() % 2 == 1 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

struct Row {
    std::string phase;
    std::string source;
    std::size_t n;
    double mean;
    double median;
    double p1;
    double p99;
    std::optional<double> rate;
    std::string model;
};

// n is the events' count: for a timer one more than its intervals, for a sleep its durations.
Row RowOf(const std::string& phase, const std::string& source, std::size_t n, const std::vector<double>& values,
          std::optional<double> rate)
{
    const auto model = TimingModel().find({phase, source});
    return {phase,
            source,
            n,
            Mean(values),
            Median(values),
            Percentile(values, 0.01),
            Percentile(values, 0.99),
            rate,
            model == TimingModel().end() ? std::string() : model->second};
}

void Run(const std::vector<std::string>& command, const fs::path& folder, const std::optional<std::string>& line = {})
{
    std::string shown = "+";
    if (line) {
        shown += " " + *line;
    } else {
        for (const std::string& argument : command) {
            shown += " " + argument;
        }
    }
    std::printf("%s\n", shown.c_str());
    std::fflush(stdout);
    tools::RunOptions options;
    options.folder = folder;
    options.windowsCommandLine = line;
    const tools::ProcessOutput result = tools::CaptureProcess(command, options);
    std::fwrite(result.output.data(), 1, result.output.size(), stdout);
    std::fflush(stdout);
    if (result.code != 0) {
        throw std::runtime_error("command failed with exit code " + std::to_string(result.code));
    }
}

std::string Native(const fs::path& path)
{
    const std::u8string text = fs::path(path).make_preferred().u8string();
    return std::string(text.begin(), text.end());
}

int Build(const std::vector<std::string>& args, const fs::path& repo)
{
    const Arguments parsed(args, {{"--bcb", true}, {"--out", true}}, 0);
    const fs::path bcb = fs::path(parsed.value("--bcb").value_or("C:/Borland/CBuilder5UP1")).lexically_normal();
    const std::optional<std::string> outOption = parsed.value("--out");
    const fs::path out = fs::absolute(outOption.has_value() ? fs::path(*outOption) : repo / "out" / "timing_probe");
    fs::create_directories(out);
    const std::string include = Native(bcb / "include") + ";" + Native(bcb / "include" / "vcl");
    const std::string libraries =
        Native(bcb / "lib" / "obj") + ";" + Native(bcb / "lib") + ";" + Native(bcb / "lib" / "release");
    const std::string source = Native(fs::absolute(repo) / "client" / "tools" / "timing_probe" / "TimingProbe.cpp");
    Run({Native(bcb / "bin" / "bcc32.exe"), "-O2", "-vi", "-tWM", "-c", "-DNO_STRICT", "-w-8057", "-I" + include,
         "-n" + Native(out), source},
        out);
    // ilink32 reads one line: objects, exe, map, libraries, def, resources (comma separated, as make passes it).
    const std::string ilink = Native(bcb / "bin" / "ilink32.exe");
    Run({ilink}, out,
        "\"" + ilink + "\" -Tpe -aa -c -Gn -L" + libraries +
            " c0w32.obj memmgr.lib sysinit.obj TimingProbe.obj, TimingProbe.exe, TimingProbe.map, vcl50.lib "
            "cp32mt.lib import32.lib, , ");
    std::printf("%s\n", Native(out / "TimingProbe.exe").c_str());
    return 0;
}

int Analyze(const std::vector<std::string>& args)
{
    const Arguments parsed(args, {{"--markdown"}}, 1000);
    if (parsed.positional().empty()) {
        throw UsageError("give at least one probe output file");
    }
    for (const std::string& path : parsed.positional()) {
        const std::string summary = Summary(path, tools::ReadFile(path), parsed.has("--markdown"));
        std::fwrite(summary.data(), 1, summary.size(), stdout);
    }
    return 0;
}

} // namespace

double ExactSum(const std::vector<double>& values)
{
    std::vector<double> partials;
    for (double x : values) {
        std::size_t kept = 0;
        for (double y : partials) {
            if (std::fabs(x) < std::fabs(y)) {
                std::swap(x, y);
            }
            const double hi = x + y;
            const double lo = y - (hi - x);
            if (lo != 0.0) {
                partials[kept++] = lo;
            }
            x = hi;
        }
        partials.resize(kept);
        partials.push_back(x);
    }
    std::size_t n = partials.size();
    if (n == 0) {
        return 0.0;
    }
    double hi = partials[--n];
    double lo = 0.0;
    while (n > 0) {
        const double x = hi;
        const double y = partials[--n];
        hi = x + y;
        lo = y - (hi - x);
        if (lo != 0.0) {
            break;
        }
    }
    // the half-way case: round to even as the exact sum would
    if (n > 0 && ((lo < 0 && partials[n - 1] < 0) || (lo > 0 && partials[n - 1] > 0))) {
        const double y = lo * 2;
        const double x = hi + y;
        if (y == x - hi) {
            hi = x;
        }
    }
    return hi;
}

std::string Summary(const std::string& path, const std::string& text, bool markdown)
{
    std::vector<std::pair<std::string, std::string>> header;
    std::map<std::pair<std::string, std::string>, std::vector<long long>> events;
    for (const std::string& line : tools::SplitLines(text)) {
        if (line.starts_with('#')) {
            const std::string body = tools::StripBlanks(line.size() > 2 ? line.substr(2) : std::string());
            const std::size_t space = body.find(' ');
            const std::string key = body.substr(0, space);
            const std::string value = space == std::string::npos ? std::string() : body.substr(space + 1);
            const auto known =
                std::find_if(header.begin(), header.end(), [&](const auto& kv) { return kv.first == key; });
            if (known == header.end()) {
                header.emplace_back(key, value);
            } else {
                known->second = value;
            }
            continue;
        }
        std::vector<std::string> words;
        for (std::size_t at = 0; at < line.size();) {
            while (at < line.size() && tools::IsBlank(static_cast<unsigned char>(line[at]))) {
                ++at;
            }
            const std::size_t start = at;
            while (at < line.size() && !tools::IsBlank(static_cast<unsigned char>(line[at]))) {
                ++at;
            }
            if (at > start) {
                words.push_back(line.substr(start, at - start));
            }
        }
        if (words.size() != 3) {
            std::string message = path;
            message.append(": not a line of phase, source and count: ").append(line);
            throw std::runtime_error(message);
        }
        events[{words[0], words[1]}].push_back(std::stoll(words[2]));
    }
    const auto frequency =
        std::find_if(header.begin(), header.end(), [](const auto& kv) { return kv.first == "qpc_frequency"; });
    if (frequency == header.end()) {
        throw std::runtime_error(path + ": no qpc_frequency header");
    }
    const double toMs = 1000.0 / static_cast<double>(std::stoll(frequency->second));
    std::string out = "== " + path + "\n";
    for (const auto& [key, value] : header) {
        out.append("   ").append(key).append(": ").append(value).append("\n");
    }
    std::vector<Row> rows;
    const auto eventsOf = [&](const std::string& phase, const std::string& source) {
        const auto found = events.find({phase, source});
        return found == events.end() ? std::vector<long long>{} : found->second;
    };
    for (const std::string phase : {"ttimer", "mm", "client", "intro"}) {
        for (const std::string source : {"mm", "ttimer"}) {
            const std::vector<long long> counts = eventsOf(phase, source);
            if (counts.size() < 3) {
                continue;
            }
            std::vector<double> gaps;
            for (std::size_t i = 1; i < counts.size(); ++i) {
                gaps.push_back(static_cast<double>(counts[i] - counts[i - 1]) * toMs);
            }
            const double span = static_cast<double>(counts.back() - counts.front()) * toMs / 1000.0;
            rows.push_back(RowOf(phase, source, counts.size(), gaps, static_cast<double>(counts.size() - 1) / span));
        }
        for (const std::string sleep : {"sleep1", "sleep10"}) {
            const std::vector<long long> begins = eventsOf(phase, sleep + "_begin");
            const std::vector<long long> ends = eventsOf(phase, sleep + "_end");
            std::vector<double> durations;
            for (std::size_t i = 0; i < std::min(begins.size(), ends.size()); ++i) {
                durations.push_back(static_cast<double>(ends[i] - begins[i]) * toMs);
            }
            if (durations.size() < 3) {
                continue;
            }
            rows.push_back(RowOf(phase, sleep, durations.size(), durations, std::nullopt));
        }
    }
    if (markdown) {
        out += "| phase | source | n | mean ms | median ms | p1 ms | p99 ms | per s | model (ms) |\n";
        out += "|---|---|---:|---:|---:|---:|---:|---:|---|\n";
        for (const Row& r : rows) {
            const std::string rate = r.rate && *r.rate != 0.0 ? Format("%.2f", *r.rate) : std::string();
            out += "| " + r.phase + " | " + r.source + " | " + std::to_string(r.n) + " | " + Format("%.4f", r.mean) +
                   " | " + Format("%.4f", r.median) + " | " + Format("%.4f", r.p1) + " | " + Format("%.4f", r.p99) +
                   " | " + rate + " | " + r.model + " |\n";
        }
    } else {
        for (const Row& r : rows) {
            const std::string rate = r.rate && *r.rate != 0.0 ? Format("%8.2f/s", *r.rate) : std::string(10, ' ');
            out += Format("   %-7s %-8s n=%6zu mean=%9.4f median=%9.4f p1=%9.4f p99=%9.4f ", r.phase.c_str(),
                          r.source.c_str(), r.n, r.mean, r.median, r.p1, r.p99) +
                   rate + "  model " + r.model + "\n";
        }
    }
    return out;
}

int Command(const std::vector<std::string>& args, const fs::path& repo)
{
    if (args.empty() || (args[0] != "build" && args[0] != "analyze")) {
        throw UsageError(
            "timing-probe build [--bcb FOLDER] [--out FOLDER] | timing-probe analyze FILE... [--markdown]");
    }
    const std::vector<std::string> rest(args.begin() + 1, args.end());
    return args[0] == "build" ? Build(rest, repo) : Analyze(rest);
}

} // namespace verity::clientdev::timing
