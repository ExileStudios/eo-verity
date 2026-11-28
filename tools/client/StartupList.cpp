#include "StartupList.h"

#include "verity/tools/Json.h"
#include "verity/tools/Text.h"

#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace verity::clientdev::startup {

namespace {

using tools::JsonValue;

constexpr const char* kUsage = "usage: verity-clientdev learn-startup [--version 0.3.29k] <session marks .json>\n";

const JsonValue& Member(const JsonValue& object, const char* name)
{
    const JsonValue* found = object.find(name);
    if (found == nullptr) {
        throw std::runtime_error(std::string("the session has no \"") + name + "\"");
    }
    return *found;
}

double Number(const JsonValue& value, const char* what)
{
    if (value.kind != JsonValue::Kind::Number) {
        throw std::runtime_error(std::string("the session's ") + what + " is not a number");
    }
    return value.real;
}

} // namespace

Learned Learn(const std::string& sessionJson)
{
    const JsonValue session = tools::ParseJson(sessionJson, tools::JsonReading::Lenient());
    const JsonValue* asked = session.find("asked");
    if (asked == nullptr || asked->kind != JsonValue::Kind::Array || asked->items.empty()) {
        throw std::runtime_error("the session has no asked log (an older page?)");
    }
    std::map<std::string, double> ends;
    for (const JsonValue& mark : Member(session, "marks").items) {
        ends[Member(mark, "name").text] = Number(Member(mark, "at"), "mark time");
    }
    const std::pair<const char*, const char*> stages[] = {{"menu", "menu"}, {"game", "in-game"}};
    std::set<std::string> seen;
    std::string file = "{\"stages\": {\n";
    std::string summary;
    double begin = -std::numeric_limits<double>::infinity();
    for (std::size_t number = 0; number < std::size(stages); ++number) {
        const auto [stage, mark] = stages[number];
        const auto end = ends.find(mark);
        if (end == ends.end()) {
            throw std::runtime_error(std::string("the session has no \"") + mark + "\" mark");
        }
        std::string rows;
        std::size_t count = 0;
        for (const JsonValue& row : asked->items) { // a row may carry more (the time the read was answered)
            if (row.kind != JsonValue::Kind::Array || row.items.size() < 3) {
                throw std::runtime_error("an asked row is not [path, bitmap id, time, ...]");
            }
            JsonValue item = JsonValue::Array();
            item.push(row.items[0]);
            item.push(row.items[1]);
            const std::string text = tools::WriteJson(item);
            const double at = Number(row.items[2], "read time");
            if (begin <= at && at < end->second && seen.insert(text).second) {
                rows += (count++ > 0 ? ",\n  " : "  ") + text;
            }
        }
        file +=
            std::string(" \"") + stage + "\": [\n" + rows + "\n ]" + (number + 1 < std::size(stages) ? "," : "") + "\n";
        summary += (number > 0 ? ", " : "") + std::string(stage) + ": " + std::to_string(count);
        begin = end->second;
    }
    file += "}}\n";
    return {file, summary};
}

int Command(const std::vector<std::string>& args, const std::filesystem::path& repo)
{
    std::string version = "0.0.28";
    std::vector<std::string> rest = args;
    if (rest.size() == 3 && rest[0] == "--version" && (rest[1] == "0.0.28" || rest[1] == "0.3.29k")) {
        version = rest[1];
        rest.erase(rest.begin(), rest.begin() + 2);
    }
    if (rest.size() != 1) {
        std::fputs(kUsage, stderr);
        return 1;
    }
    Learned learned;
    try {
        learned = Learn(tools::ReadFile(rest[0]));
    } catch (const tools::JsonError& error) {
        throw std::runtime_error(rest[0] + ": " + error.what());
    }
    const std::string name = version == "0.0.28" ? "startup-assets.json" : "startup-assets-" + version + ".json";
    tools::WriteFile(repo / "client" / "tools" / name, learned.file);
    std::printf("%s\n", learned.summary.c_str());
    return 0;
}

} // namespace verity::clientdev::startup
