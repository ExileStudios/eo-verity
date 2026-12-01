#include "tools/world/Report.h"

#include "verity/tools/Issues.h"

#include <algorithm>

namespace verity::tools::world {

namespace {

const char* const kOrder[] = {"error", "loss", "warning", "info"};

const std::string& member(const JsonValue& issue, const char* name)
{
    return issue.find(name)->text;
}

std::string textOf(const JsonValue& object, const char* name)
{
    const JsonValue* value = object.find(name);
    return value != nullptr && value->kind == JsonValue::Kind::String ? value->text : "?";
}

std::string padded(std::string text, std::size_t width)
{
    if (text.size() < width) {
        text.resize(width, ' ');
    }
    return text;
}

bool isLoss(const JsonValue& issue)
{
    return member(issue, "severity") == "loss";
}

// An issue field as text: a string as it is, a number in its digits; "" when the issue has none.
std::string fieldText(const JsonValue& issue, const char* name)
{
    const JsonValue* value = issue.find(name);
    if (value == nullptr) {
        return "";
    }
    return value->kind == JsonValue::Kind::String ? value->text : WriteJson(*value, JsonWriting{});
}

// The fields an acceptance entry can name, in the order the report shows them.
const char* const kWhere[] = {"file", "table", "key", "field"};

} // namespace

std::optional<std::size_t> Acceptance::entryFor(const JsonValue& issue) const
{
    Issue shown;
    shown.code = member(issue, "code");
    shown.file = fieldText(issue, "file");
    shown.table = fieldText(issue, "table");
    shown.key = fieldText(issue, "key");
    shown.field = fieldText(issue, "field");
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].covers(shown)) {
            return i;
        }
    }
    return std::nullopt;
}

JsonValue TextList(const std::vector<std::string>& items)
{
    JsonValue list = JsonValue::Array();
    for (const std::string& item : items) {
        list.push(JsonValue::String(item));
    }
    return list;
}

JsonWriting ReportLayout()
{
    JsonWriting layout;
    layout.indent = 2;
    layout.ensureAscii = false;
    return layout;
}

Report::Report(std::string tool, std::string version, std::string mode)
    : tool_(std::move(tool)), version_(std::move(version)), mode_(std::move(mode)),
      quests_{{"exact", 0}, {"approximate", 0}, {"untranslatable", 0}, {"skipped", 0}}
{
}

void Report::Add(const std::string& code, const std::string& detail, std::initializer_list<IssueField> fields)
{
    JsonValue issue = JsonValue::Object();
    issue.set("code", JsonValue::String(code));
    issue.set("severity", JsonValue::String(SeverityName(SeverityOf(code))));
    for (const auto& [name, value] : fields) {
        if (!value.IsNone()) {
            issue.set(name, value.Value());
        }
    }
    issue.set("detail", JsonValue::String(detail));
    issues_.push_back(std::move(issue));
}

void Report::Count(const std::string& kind, std::int64_t read, std::int64_t written, std::int64_t skipped)
{
    auto entry = std::find_if(counts_.begin(), counts_.end(), [&](const Counted& c) { return c.kind == kind; });
    if (entry == counts_.end()) {
        counts_.push_back(Counted{kind});
        entry = counts_.end() - 1;
    }
    entry->read += read;
    entry->written += written;
    entry->skipped += skipped;
}

void Report::Quest(const std::string& cls, std::int64_t add)
{
    for (auto& [name, count] : quests_) {
        if (name == cls) {
            count += add;
        }
    }
}

std::int64_t Report::Errors() const
{
    return std::count_if(issues_.begin(), issues_.end(),
                         [](const JsonValue& issue) { return member(issue, "severity") == "error"; });
}

std::vector<const JsonValue*> Report::Uncovered(const Acceptance& accept) const
{
    std::vector<const JsonValue*> out;
    if (accept.all) {
        return out;
    }
    for (const JsonValue& issue : issues_) {
        if (isLoss(issue) && !accept.entryFor(issue)) {
            out.push_back(&issue);
        }
    }
    return out;
}

int Report::ExitCode(const Acceptance& accept) const
{
    if (Errors() != 0) {
        const bool unknown = std::any_of(issues_.begin(), issues_.end(), [](const JsonValue& issue) {
            return member(issue, "code") == "schema_unknown";
        });
        return unknown ? kExitSource : kExitRuntime;
    }
    return Uncovered(accept).empty() ? kExitOk : kExitLoss;
}

std::string Report::Result(const Acceptance& accept) const
{
    if (Errors() != 0) {
        return "error";
    }
    if (std::none_of(issues_.begin(), issues_.end(), isLoss)) {
        return "ok";
    }
    return Uncovered(accept).empty() ? "accepted" : "loss";
}

JsonValue Report::Envelope(const Acceptance& accept, int exitCode) const
{
    JsonValue out = JsonValue::Object();
    out.set("tool", JsonValue::String(tool_));
    out.set("version", JsonValue::String(version_));
    out.set("mode", JsonValue::String(mode_));
    out.set("source", source);
    out.set("target", target);
    JsonValue& counts = out.set("counts", JsonValue::Object());
    for (const Counted& c : counts_) {
        JsonValue& entry = counts.set(c.kind, JsonValue::Object());
        entry.set("read", JsonValue::Integer(c.read));
        entry.set("written", JsonValue::Integer(c.written));
        entry.set("skipped", JsonValue::Integer(c.skipped));
    }
    JsonValue& quests = out.set("quests", JsonValue::Object());
    for (const auto& [cls, count] : quests_) {
        quests.set(cls, JsonValue::Integer(count));
    }
    JsonValue& issues = out.set("issues", JsonValue::Array());
    for (const JsonValue& issue : issues_) {
        JsonValue& shown = issues.push(issue);
        if (!isLoss(issue)) {
            continue;
        }
        if (accept.all) {
            shown.set("accepted", JsonValue::Bool(true));
        } else if (const std::optional<std::size_t> entry = accept.entryFor(issue)) {
            shown.set("accepted", JsonValue::Bool(true));
            shown.set("accepted_entry", JsonValue::Integer(static_cast<std::int64_t>(*entry)));
        }
    }
    JsonValue& summary = out.set("summary", JsonValue::Object());
    for (const char* severity : kOrder) {
        summary.set(severity, JsonValue::Integer(std::count_if(issues_.begin(), issues_.end(), [&](const JsonValue& i) {
                        return member(i, "severity") == severity;
                    })));
    }
    out.set("result", JsonValue::String(Result(accept)));
    out.set("exit_code", JsonValue::Integer(exitCode));
    if (accept.file) {
        out.set("accepted_by", JsonValue::String(*accept.file)); // each loss it covers is marked in issues
        const std::vector<const JsonValue*> left = Uncovered(accept);
        if (!left.empty()) { // what the file leaves out, so a reader of the JSON sees what is still to accept
            JsonValue& uncovered = out.set("uncovered", JsonValue::Array());
            for (const JsonValue* issue : left) {
                JsonValue& entry = uncovered.push(JsonValue::Object());
                entry.set("code", *issue->find("code"));
                for (const char* name : kWhere) {
                    if (const JsonValue* value = issue->find(name)) {
                        entry.set(name, *value);
                    }
                }
            }
        }
    }
    return out;
}

std::string Report::Human(const Acceptance& accept, int exitCode) const
{
    std::vector<std::string> lines;
    lines.push_back("source   " + textOf(source, "kind") + " (" + textOf(source, "schema") + ") from " +
                    textOf(source, "path"));
    if (!target.members.empty()) {
        lines.push_back("target   " + textOf(target, "path"));
    }
    for (const Counted& c : counts_) {
        lines.push_back(padded(c.kind, 8) + " read " + std::to_string(c.read) + ", written " +
                        std::to_string(c.written) + ", skipped " + std::to_string(c.skipped));
    }
    for (const char* severity : kOrder) {
        std::vector<std::pair<std::string, int>> byCode;
        int found = 0;
        for (const JsonValue& issue : issues_) {
            if (member(issue, "severity") != severity) {
                continue;
            }
            ++found;
            const std::string& code = member(issue, "code");
            auto at = std::find_if(byCode.begin(), byCode.end(), [&](const auto& e) { return e.first == code; });
            if (at == byCode.end()) {
                byCode.emplace_back(code, 1);
            } else {
                ++at->second;
            }
        }
        if (found == 0) {
            continue;
        }
        std::string line = padded(severity, 8) + " " + std::to_string(found) + "  ";
        for (std::size_t i = 0; i < byCode.size(); ++i) {
            line += (i == 0 ? "" : ", ") + byCode[i].first + " " + std::to_string(byCode[i].second);
        }
        lines.push_back(line);
    }
    lines.insert(lines.end(), notes.begin(), notes.end());
    if (mode_ != "import") {
        lines.push_back("nothing written (" + mode_ + ")");
    }
    if (exitCode == kExitLoss && accept.file) {
        const std::vector<const JsonValue*> left = Uncovered(accept);
        lines.push_back("not accepted: " + std::to_string(left.size()) + " loss(es) " + *accept.file +
                        " does not list:");
        for (const JsonValue* issue : left) {
            std::string line = "  " + member(*issue, "code");
            for (const char* name : kWhere) {
                if (issue->find(name) != nullptr) {
                    line += std::string(" ") + name + "=" + fieldText(*issue, name);
                }
            }
            lines.push_back(line + ": " + member(*issue, "detail"));
        }
    } else if (exitCode == kExitLoss) {
        lines.push_back(mode_ == "dry-run" ? "losses found: a real run needs --accept-loss, or an --accept-loss-file "
                                             "that lists every one; read the report first"
                                           : "losses found: read the report, then add --accept-loss to go ahead with "
                                             "them");
    }
    lines.push_back("exit " + std::to_string(exitCode));
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out += (i == 0 ? "" : "\n") + lines[i];
    }
    return out;
}

} // namespace verity::tools::world
