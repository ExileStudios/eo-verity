#include "verity/tools/Issues.h"

#include "verity/tools/Json.h"

#include <set>
#include <stdexcept>

namespace verity::tools {

Severity SeverityOf(const std::string& code)
{
    static const std::set<std::string> errors = {"schema_unknown", "duplicate_name", "source_unreadable"};
    static const std::set<std::string> losses = {"blob_overflow",
                                                 "text_truncated",
                                                 "text_unmappable",
                                                 "field_dropped",
                                                 "level_clamped",
                                                 "guild_missing",
                                                 "quest_progress_dropped",
                                                 "quest_counter_reset",
                                                 "drop_odds_changed",
                                                 "inn_index_conflict",
                                                 "value_clamped",
                                                 "quest_not_carried",
                                                 "arenas_not_carried",
                                                 "arena_spawn_not_carried",
                                                 "arena_timing_changed",
                                                 "arena_entry_changed",
                                                 "formulas_not_carried",
                                                 "race_spawns_not_carried",
                                                 "level_tiers_not_carried",
                                                 "ban_timed_not_carried",
                                                 "speech_frequency_not_carried",
                                                 "config_not_carried",
                                                 "table_not_carried",
                                                 "character_orphaned",
                                                 "ban_hdid_not_carried",
                                                 "source_missing",
                                                 "board_post_dropped",
                                                 "source_empty"};
    static const std::set<std::string> warnings = {
        "over_slot_limit", "name_too_long_for_client", "home_unknown",
        "item_unknown",    "password_reset_required",  "part_too_large_to_send"};
    static const std::set<std::string> infos = {"ban_expired_skipped", "quest_approximate",    "defaulted",
                                                "vendor_id_assigned",  "base_stats_estimated", "drop_odds_kept"};
    if (errors.count(code) != 0) {
        return Severity::Error;
    }
    if (losses.count(code) != 0) {
        return Severity::Loss;
    }
    if (warnings.count(code) != 0) {
        return Severity::Warning;
    }
    if (infos.count(code) != 0) {
        return Severity::Info;
    }
    throw std::logic_error("an issue code EOSERV_IMPORT.md does not list: " + code);
}

const char* SeverityName(Severity severity)
{
    switch (severity) {
    case Severity::Error:
        return "error";
    case Severity::Loss:
        return "loss";
    case Severity::Warning:
        return "warning";
    case Severity::Info:
        return "info";
    }
    return "info";
}

std::size_t CountOf(const std::vector<Issue>& issues, Severity severity)
{
    std::size_t n = 0;
    for (const auto& issue : issues) {
        if (SeverityOf(issue.code) == severity) {
            ++n;
        }
    }
    return n;
}

bool AcceptedLoss::covers(const Issue& issue) const
{
    return issue.code == code && (!file || *file == issue.file) && (!table || *table == issue.table) &&
           (!key || *key == issue.key) && (!field || *field == issue.field);
}

std::vector<AcceptedLoss> ReadAcceptedLosses(const std::string& text, const std::string& tool)
{
    JsonValue file;
    try {
        file = ParseJson(text);
    } catch (const JsonError& e) {
        throw std::invalid_argument(std::string("not JSON: ") + e.what());
    }
    if (file.kind != JsonValue::Kind::Object) {
        throw std::invalid_argument("not a JSON object");
    }
    for (const auto& [name, value] : file.members) {
        if (name != "format" && name != "tool" && name != "accept") {
            throw std::invalid_argument("unknown member \"" + name + "\"");
        }
    }
    const JsonValue* format = file.find("format");
    if (format == nullptr || format->kind != JsonValue::Kind::Number || format->number != 1) {
        throw std::invalid_argument("\"format\" must be 1");
    }
    if (const JsonValue* named = file.find("tool");
        named != nullptr && (named->kind != JsonValue::Kind::String || named->text != tool)) {
        throw std::invalid_argument("it is for another tool (\"tool\" is not \"" + tool + "\")");
    }
    const JsonValue* accept = file.find("accept");
    if (accept == nullptr || accept->kind != JsonValue::Kind::Array) {
        throw std::invalid_argument("\"accept\" must be a list");
    }
    std::vector<AcceptedLoss> out;
    for (const JsonValue& entry : accept->items) {
        if (entry.kind != JsonValue::Kind::Object) {
            throw std::invalid_argument("each \"accept\" entry must be an object");
        }
        AcceptedLoss loss;
        for (const auto& [name, value] : entry.members) {
            if (value.kind != JsonValue::Kind::String && value.kind != JsonValue::Kind::Number) {
                throw std::invalid_argument("\"" + name + "\" must be text or a number");
            }
            const std::string given = value.kind == JsonValue::Kind::Number ? std::to_string(value.number) : value.text;
            if (name == "code") {
                loss.code = given;
            } else if (name == "file") {
                loss.file = given;
            } else if (name == "table") {
                loss.table = given;
            } else if (name == "key") {
                loss.key = given;
            } else if (name == "field") {
                loss.field = given;
            } else {
                throw std::invalid_argument("unknown member \"" + name + "\" in an \"accept\" entry");
            }
        }
        if (loss.code.empty()) {
            throw std::invalid_argument("an \"accept\" entry has no \"code\"");
        }
        bool isLoss = false;
        try {
            isLoss = SeverityOf(loss.code) == Severity::Loss;
        } catch (const std::logic_error&) {
            throw std::invalid_argument("\"" + loss.code + "\" is not an issue code");
        }
        if (!isLoss) {
            throw std::invalid_argument("\"" + loss.code + "\" is not a loss: only losses are accepted");
        }
        out.push_back(std::move(loss));
    }
    return out;
}

std::vector<Issue> AcceptLosses(std::vector<Issue>& issues, const std::vector<AcceptedLoss>* list)
{
    std::vector<Issue> uncovered;
    for (Issue& issue : issues) {
        if (list == nullptr) {
            issue.accepted = SeverityOf(issue.code) == Severity::Loss;
            continue;
        }
        if (SeverityOf(issue.code) != Severity::Loss) {
            continue;
        }
        for (std::size_t i = 0; i < list->size(); ++i) {
            if ((*list)[i].covers(issue)) {
                issue.accepted = true;
                issue.acceptedEntry = i;
                break;
            }
        }
        if (!issue.accepted) {
            uncovered.push_back(issue);
        }
    }
    return uncovered;
}

} // namespace verity::tools
