#include "ClientLedger.h"

#include "Arguments.h"

#include "verity/tools/Diff.h"
#include "verity/tools/Json.h"
#include "verity/tools/Process.h"
#include "verity/tools/Sha256.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>

namespace verity::clientdev::ledger {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kDoc = "docs/client/ADAPTATIONS.md";

void Out(std::string_view text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

std::string PathText(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

// The tree as the messages name it: the system's separators, as the path joins it.
std::string Shown(const std::string& tree)
{
    return PathText(fs::path(tree).make_preferred());
}

bool HasSourceSuffix(const std::string& name)
{
    for (const std::string_view suffix : {".cpp", ".h", ".dfm"}) {
        if (name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            return true;
        }
    }
    return false;
}

// A unit's lines: CRLF as LF, split at LF (a last LF leaves an empty last line).
std::vector<std::string> UnitLines(const fs::path& path)
{
    const std::string bytes = tools::ReadFile(path);
    std::vector<std::string> lines(1);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] == '\r' && i + 1 < bytes.size() && bytes[i + 1] == '\n') {
            continue;
        }
        if (bytes[i] == '\n') {
            lines.emplace_back();
        } else {
            lines.back() += bytes[i];
        }
    }
    return lines;
}

std::vector<std::string> FolderNames(const fs::path& folder)
{
    std::vector<std::string> names;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(folder, error)) {
        names.push_back(PathText(entry.path().filename()));
    }
    return names;
}

struct Entry {
    tools::JsonValue value;

    std::string member(const char* name) const
    {
        const tools::JsonValue* found = value.find(name);
        return found != nullptr && found->kind == tools::JsonValue::Kind::String ? found->text : std::string();
    }
    std::tuple<std::string, std::string, std::string> key() const
    {
        return {member("file"), member("removed_sha256"), member("added_sha256")};
    }
};

fs::path LedgerPath(const fs::path& repo, const std::string& tree)
{
    return repo / fs::path(tree) / "adaptations.json";
}

std::vector<Entry> LoadLedger(const fs::path& repo, const std::string& tree)
{
    const fs::path path = LedgerPath(repo, tree);
    std::vector<Entry> entries;
    if (!fs::is_regular_file(path)) {
        return entries;
    }
    const tools::JsonValue document = tools::ParseJson(tools::ReadFile(path), tools::JsonReading::Lenient());
    const tools::JsonValue* hunks = document.find("hunks");
    if (hunks == nullptr || hunks->kind != tools::JsonValue::Kind::Array) {
        throw std::runtime_error(PathText(path) + ": no \"hunks\" list");
    }
    for (const tools::JsonValue& item : hunks->items) {
        entries.push_back({item});
    }
    return entries;
}

// The ids ADAPTATIONS.md has rows for: a line starting "| A001 |" (blanks around the id optional).
std::set<std::string> DocumentedIds(const fs::path& repo)
{
    std::set<std::string> ids;
    const fs::path path = repo / fs::path(kDoc);
    if (!fs::is_regular_file(path)) {
        return ids;
    }
    const std::string text = tools::ReadFile(path);
    const auto blank = [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return u == ' ' || (u >= '\t' && u <= '\r') || (u >= 0x1C && u <= 0x1F);
    };
    std::size_t at = 0;
    while (at < text.size()) {
        if ((at == 0 || text[at - 1] == '\n') && text[at] == '|') {
            std::size_t i = at + 1;
            while (i < text.size() && blank(text[i])) {
                ++i;
            }
            const std::size_t idStart = i;
            if (i < text.size() && text[i] == 'A') {
                std::size_t digits = i + 1;
                while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') {
                    ++digits;
                }
                std::size_t end = digits;
                while (end < text.size() && blank(text[end])) {
                    ++end;
                }
                if (digits - i - 1 >= 3 && end < text.size() && text[end] == '|') {
                    ids.insert(text.substr(idStart, digits - idStart));
                    at = end + 1;
                    continue;
                }
            }
        }
        ++at;
    }
    return ids;
}

bool IsHunkId(const std::string& id)
{
    return id.size() >= 4 && id[0] == 'A' &&
           std::all_of(id.begin() + 1, id.end(), [](char c) { return c >= '0' && c <= '9'; });
}

} // namespace

std::string Digest(const std::vector<std::string>& lines)
{
    tools::Sha256 sha;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            sha.update("\n");
        }
        sha.update(lines[i]);
    }
    return sha.hex();
}

std::string Hunk::removedSha256() const
{
    return Digest(removed);
}

std::string Hunk::addedSha256() const
{
    return Digest(added);
}

std::vector<std::string> GameFiles(const fs::path& repo, const std::string& tree)
{
    const fs::path game = repo / fs::path(tree);
    std::vector<std::string> names;
    bool listed = false;
    try {
        tools::RunOptions options;
        options.lowPriority = false;
        const tools::ProcessOutput git =
            tools::CaptureProcess({"git", "-C", PathText(repo), "ls-files", "-z", "--", tree}, options);
        if (git.code == 0) {
            listed = true;
            std::size_t from = 0;
            while (from < git.output.size()) {
                const std::size_t end = std::min(git.output.find('\0', from), git.output.size());
                const std::string path = git.output.substr(from, end - from);
                if (!path.empty()) {
                    const std::size_t slash = path.rfind('/');
                    names.push_back(slash == std::string::npos ? path : path.substr(slash + 1));
                }
                from = end + 1;
            }
        }
    } catch (const std::runtime_error&) {
        listed = false;
    }
    const bool isFolder = fs::is_directory(game);
    if (!listed) {
        names = isFolder ? FolderNames(game) : std::vector<std::string>{};
    }
    // Units added but not yet staged are still checked, under their spelling on disk.
    std::set<std::string> known;
    for (const std::string& name : names) {
        known.insert(tools::Lower(name));
    }
    if (isFolder) {
        for (const std::string& name : FolderNames(game)) {
            if (!known.contains(tools::Lower(name))) {
                names.push_back(name);
            }
        }
    }
    std::erase_if(names, [](const std::string& name) { return !HasSourceSuffix(name); });
    std::sort(names.begin(), names.end());
    return names;
}

std::pair<std::vector<Hunk>, std::vector<std::string>> CollectHunks(const fs::path& archive, const fs::path& repo,
                                                                    const std::string& tree)
{
    std::vector<Hunk> hunks;
    std::vector<std::string> errors;
    const fs::path game = repo / fs::path(tree);
    if (!fs::is_directory(game)) {
        return {hunks, errors};
    }
    std::map<std::string, std::string> originals;
    if (fs::is_directory(archive)) {
        for (const std::string& name : FolderNames(archive)) {
            originals[tools::Lower(name)] = name;
        }
    }
    for (const std::string& name : GameFiles(repo, tree)) {
        const auto original = originals.find(tools::Lower(name));
        if (original == originals.end()) {
            errors.push_back(name + ": no archive original (new files belong under platform/, not " + Shown(tree) +
                             ")");
            continue;
        }
        const std::vector<std::string> before = UnitLines(archive / original->second);
        const std::vector<std::string> after = UnitLines(game / name);
        for (const tools::DiffOp& op : tools::DiffLines(before, after)) {
            if (op.tag == tools::DiffTag::Equal) {
                continue;
            }
            hunks.push_back({name,
                             op.aBegin + 1,
                             {before.begin() + static_cast<std::ptrdiff_t>(op.aBegin),
                              before.begin() + static_cast<std::ptrdiff_t>(op.aEnd)},
                             {after.begin() + static_cast<std::ptrdiff_t>(op.bBegin),
                              after.begin() + static_cast<std::ptrdiff_t>(op.bEnd)}});
        }
    }
    return {hunks, errors};
}

std::vector<std::string> Check(const fs::path& archive, const fs::path& repo, const std::string& tree)
{
    auto [hunks, errors] = CollectHunks(archive, repo, tree);
    const std::vector<Entry> ledger = LoadLedger(repo, tree);
    const std::set<std::string> documented = DocumentedIds(repo);
    using Key = std::tuple<std::string, std::string, std::string>;
    // The entries by hunk, in the order each was first listed (a hunk listed twice takes its last entry).
    std::vector<Key> order;
    std::map<Key, const Entry*> keyed;
    for (const Entry& entry : ledger) {
        const auto [at, added] = keyed.insert_or_assign(entry.key(), &entry);
        if (added) {
            order.push_back(at->first);
        }
    }
    std::map<Key, std::size_t> seen;
    for (const Hunk& hunk : hunks) {
        const Key key{hunk.file, hunk.removedSha256(), hunk.addedSha256()};
        const auto entry = keyed.find(key);
        if (entry == keyed.end()) {
            errors.push_back(hunk.file + ":" + std::to_string(hunk.oldStart) + ": unrecorded hunk (-" +
                             std::to_string(hunk.removed.size()) + " +" + std::to_string(hunk.added.size()) +
                             " lines) removed=" + std::get<1>(key).substr(0, 12) +
                             " added=" + std::get<2>(key).substr(0, 12));
            continue;
        }
        ++seen[key];
        const std::string id = entry->second->member("id");
        if (!documented.contains(id)) {
            errors.push_back(hunk.file + ":" + std::to_string(hunk.oldStart) + ": hunk " + id + " has no row in " +
                             std::string(kDoc));
        }
    }
    for (const Key& key : order) {
        const Entry& entry = *keyed.at(key);
        const std::size_t found = seen.contains(key) ? seen.at(key) : 0;
        const tools::JsonValue* count = entry.value.find("count");
        const std::int64_t expected = count != nullptr ? count->number : 1;
        if (found == 0) {
            errors.push_back(entry.member("file") + ": stale ledger entry " + entry.member("id") +
                             " (the hunk no longer exists)");
        } else if (static_cast<std::int64_t>(found) != expected) {
            errors.push_back(entry.member("file") + ": hunk " + entry.member("id") + " occurs " +
                             std::to_string(found) + " times, the ledger says " + std::to_string(expected));
        }
    }
    return errors;
}

int Record(const fs::path& archive, const fs::path& repo, const std::string& spec, const std::string& tree,
           const std::function<void(std::string_view)>& print)
{
    const std::size_t equals = spec.find('=');
    const std::string id = spec.substr(0, equals);
    const std::string files = equals == std::string::npos ? std::string() : spec.substr(equals + 1);
    if (!IsHunkId(id) || files.empty()) {
        print("ledger: --record takes A###=File.cpp[,File.cpp...]\n");
        return 2;
    }
    std::set<std::string> names;
    for (std::size_t from = 0;;) {
        const std::size_t comma = files.find(',', from);
        names.insert(files.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
        if (comma == std::string::npos) {
            break;
        }
        from = comma + 1;
    }
    const auto hunks = CollectHunks(archive, repo, tree).first;
    std::vector<Entry> ledger = LoadLedger(repo, tree);
    using Key = std::tuple<std::string, std::string, std::string>;
    std::set<Key> keyed;
    for (const Entry& entry : ledger) {
        keyed.insert(entry.key());
    }
    std::size_t added = 0;
    std::map<Key, std::int64_t> counts;
    for (const Hunk& hunk : hunks) {
        const Key key{hunk.file, hunk.removedSha256(), hunk.addedSha256()};
        ++counts[key];
        if (!names.contains(hunk.file) || keyed.contains(key)) {
            continue;
        }
        tools::JsonValue entry = tools::JsonValue::Object();
        entry.set("id", tools::JsonValue::String(id));
        entry.set("file", tools::JsonValue::String(hunk.file));
        entry.set("removed_sha256", tools::JsonValue::String(std::get<1>(key)));
        entry.set("added_sha256", tools::JsonValue::String(std::get<2>(key)));
        keyed.insert(key);
        ledger.push_back({std::move(entry)});
        ++added;
    }
    // Recount every entry of this id from the current hunks.
    for (Entry& entry : ledger) {
        if (entry.member("id") == id) {
            const auto count = counts.find(entry.key());
            entry.value.set("count", tools::JsonValue::Integer(count == counts.end() ? 0 : count->second));
        }
    }
    std::stable_sort(ledger.begin(), ledger.end(), [](const Entry& a, const Entry& b) {
        return std::tuple(a.member("id"), a.key()) < std::tuple(b.member("id"), b.key());
    });
    tools::JsonValue list = tools::JsonValue::Array();
    for (Entry& entry : ledger) {
        list.push(std::move(entry.value));
    }
    tools::JsonValue document = tools::JsonValue::Object();
    document.set("hunks", std::move(list));
    tools::JsonWriting writing;
    writing.indent = 2;
    tools::WriteFile(LedgerPath(repo, tree), tools::WriteJson(document, writing) + "\n");
    print("ledger: " + std::to_string(added) + " hunk entries recorded under " + id + "\n");
    return 0;
}

int Command(const std::vector<std::string>& args)
{
    const Arguments parsed(
        args, {{"--archive", true}, {"--repo", true}, {"--tree", true}, {"--print-hunks"}, {"--record", true}}, 0);
    const auto archiveText = parsed.value("--archive");
    if (!archiveText) {
        throw UsageError("--archive is required (the archive's GameClient/src folder)");
    }
    const fs::path archive(*archiveText);
    const fs::path repo(parsed.value("--repo").value_or("."));
    const std::string tree = "client/" + parsed.value("--tree").value_or("game");
    if (const auto spec = parsed.value("--record")) {
        return Record(archive, repo, *spec, tree, Out);
    }
    if (parsed.has("--print-hunks")) {
        const auto [hunks, errors] = CollectHunks(archive, repo, tree);
        for (const Hunk& hunk : hunks) {
            std::string text = "== " + hunk.file + ":" + std::to_string(hunk.oldStart) +
                               " removed=" + hunk.removedSha256() + " added=" + hunk.addedSha256() + "\n";
            for (const std::string& line : hunk.removed) {
                text += "- " + line + "\n";
            }
            for (const std::string& line : hunk.added) {
                text += "+ " + line + "\n";
            }
            Out(text);
        }
        for (const std::string& error : errors) {
            Out("ERROR " + error + "\n");
        }
        return errors.empty() ? 0 : 1;
    }
    const std::vector<std::string> errors = Check(archive, repo, tree);
    for (const std::string& error : errors) {
        Out("ledger: " + error + "\n");
    }
    Out("ledger: " + std::to_string(CollectHunks(archive, repo, tree).first.size()) + " hunks, " +
        std::to_string(errors.size()) + " errors\n");
    return errors.empty() ? 0 : 1;
}

} // namespace verity::clientdev::ledger
