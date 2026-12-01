#include "tools/world/Pubs.h"

#include "tools/world/Files.h"

#include <algorithm>
#include <system_error>

namespace verity::tools::world {

namespace {

const std::array<PubKind, 4> kKinds = {{
    {"eif", "dat", 58, 900, false},
    {"enf", "dtn", 39, 900, false},
    {"esf", "dsl", 51, 900, true},
    {"ecf", "dat", 14, 250, false},
}};

std::string threeDigits(int number)
{
    std::string text = std::to_string(number);
    return std::string(text.size() < 3 ? 3 - text.size() : 0, '0') + text;
}

std::int64_t decodeAt(std::string_view data, std::size_t at, std::size_t width)
{
    if (at >= data.size()) {
        return 0;
    }
    return DecodeField(data.substr(at, width));
}

char asciiLower(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// The file's bytes, or false when it is not there or cannot be read (the check treats both as no file).
bool readQuietly(const std::filesystem::path& path, std::string& data)
{
    try {
        data = ReadBytes(path);
        return true;
    } catch (const FileError&) {
        return false;
    }
}

bool hasMagic(const PubKind& kind, const std::string& data)
{
    return data.size() >= kPubHeader && data.compare(0, 3, kind.Magic()) == 0;
}

std::string generic(const std::filesystem::path& path)
{
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

std::vector<std::string> checkKind(const std::filesystem::path& folder, const PubKind& kind)
{
    const std::filesystem::path first = folder / kind.PartName(1);
    std::string data;
    if (!readQuietly(first, data) || !hasMagic(kind, data)) {
        return {};
    }
    const std::int64_t total = DecodeField(std::string_view(data).substr(7, 2));
    std::vector<std::pair<std::filesystem::path, std::size_t>> parts;
    for (int part = 1;; ++part) {
        const std::filesystem::path path = folder / kind.PartName(part);
        if (part > 1 && (!readQuietly(path, data) || !hasMagic(kind, data))) {
            break;
        }
        std::size_t records = 0;
        std::size_t at = kPubHeader;
        while (at < data.size()) {
            const std::size_t size = PubRecordSize(kind, data, at);
            if (size == 0) {
                return {generic(path) + ": record " + std::to_string(records + 1) + " runs past the end of the file"};
            }
            at += size;
            ++records;
        }
        parts.emplace_back(path, records);
    }
    std::int64_t loaded = 0;
    for (std::size_t i = 0; i < parts.size() && loaded < total; ++i) {
        const auto& [path, records] = parts[i];
        const bool last = i + 1 == parts.size();
        if (records > kind.perPart || (!last && records != kind.perPart)) {
            const std::string per = std::to_string(kind.perPart);
            std::string problem = generic(path);
            problem.append(": ").append(std::to_string(records)).append(" records, and the 0.0.28 client reads ");
            problem.append(per).append(" from each part but the last, up to ").append(per);
            problem += " from the last (a 0.3 Pub Studio file: save it with the 0.0.28 Pub Studio)";
            return {problem};
        }
        loaded += static_cast<std::int64_t>(records);
    }
    if (loaded < total) {
        return {generic(first) + ": the header counts " + std::to_string(total) + " records, the parts hold " +
                std::to_string(loaded)};
    }
    return {};
}

} // namespace

std::string PubKind::Magic() const
{
    std::string magic(name);
    for (char& c : magic) {
        c = static_cast<char>(c - 'a' + 'A');
    }
    return magic;
}

std::string PubKind::PartName(int part) const
{
    return std::string(prefix) + threeDigits(part) + "." + name;
}

const std::array<PubKind, 4>& PubKinds()
{
    return kKinds;
}

const PubKind& PubKindNamed(std::string_view name)
{
    for (const PubKind& kind : kKinds) {
        if (name == kind.name) {
            return kind;
        }
    }
    throw std::out_of_range("no pub kind " + std::string(name));
}

std::size_t PubRecordSize(const PubKind& kind, std::string_view data, std::size_t at)
{
    std::size_t size = 0;
    if (kind.twoNames) {
        if (at + 2 > data.size()) {
            return 0;
        }
        size = 2 + static_cast<std::size_t>(decodeAt(data, at, 1) + decodeAt(data, at + 1, 1)) + kind.fixed;
    } else {
        if (at + 1 > data.size()) {
            return 0;
        }
        size = 1 + static_cast<std::size_t>(decodeAt(data, at, 1)) + kind.fixed;
    }
    return at + size <= data.size() ? size : 0;
}

std::int64_t Pub::Count() const
{
    return decodeAt(header, 7, 2);
}

std::string Pub::NameOf(std::size_t index) const
{
    const std::string& record = records.at(index);
    const auto length = static_cast<std::size_t>(decodeAt(record, 0, 1));
    const std::size_t start = kind->twoNames ? 2 : 1;
    return start < record.size() ? record.substr(start, length) : std::string();
}

std::string Pub::FixedOf(std::size_t index) const
{
    const std::string& record = records.at(index);
    return record.substr(record.size() - kind->fixed);
}

std::int64_t Pub::Field(std::size_t index, PubField at) const
{
    return decodeAt(FixedOf(index), at.offset, at.width);
}

void Pub::SetField(std::size_t index, PubField at, std::int64_t value)
{
    std::string& record = records.at(index);
    const std::string bytes = EncodeField(value, static_cast<int>(at.width));
    record.replace(record.size() - kind->fixed + at.offset, at.width, bytes);
}

std::vector<std::filesystem::path> PubSourceParts(const std::filesystem::path& first)
{
    const std::u8string base = first.filename().u8string();
    const std::size_t at = base.find(u8"001");
    std::vector<std::filesystem::path> parts{first};
    if (at == std::u8string::npos) {
        return parts;
    }
    for (int number = 2; number < 1000; ++number) {
        const std::string digits = threeDigits(number);
        const std::u8string name =
            base.substr(0, at) + std::u8string(digits.begin(), digits.end()) + base.substr(at + 3);
        const std::filesystem::path path = first.parent_path() / name;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error)) {
            break;
        }
        parts.push_back(path);
    }
    return parts;
}

Pub ReadSourcePub(const PubKind& kind, const std::filesystem::path& first)
{
    const std::vector<std::filesystem::path> paths = PubSourceParts(first);
    Pub pub;
    pub.kind = &kind;
    bool haveHeader = false;
    for (const std::filesystem::path& path : paths) {
        const std::string data = ReadBytes(path);
        if (!hasMagic(kind, data)) {
            if (!haveHeader) {
                const std::string magic = kind.Magic();
                std::string problem = Shown(path);
                problem.append(": not an ").append(magic).append(" file (no ").append(magic).append(" header)");
                throw PubError(problem);
            }
            break;
        }
        if (!haveHeader) {
            pub.header = data.substr(0, kPubHeader);
            haveHeader = true;
        }
        pub.partsRead.push_back(path);
        const auto total = static_cast<std::size_t>(pub.Count());
        std::size_t at = kPubHeader;
        while (pub.records.size() < total && at < data.size()) {
            const std::size_t size = PubRecordSize(kind, data, at);
            if (size == 0) {
                throw PubError(Shown(path) + ": record " + std::to_string(pub.records.size() + 1) +
                               " runs past the end of the file");
            }
            pub.records.push_back(data.substr(at, size));
            at += size;
        }
        if (pub.records.size() >= total) {
            break;
        }
    }
    const auto total = static_cast<std::size_t>(pub.Count());
    if (pub.records.size() < total) {
        throw PubError(Shown(paths.front()) + ": the header counts " + std::to_string(total) +
                       " records, the files hold " + std::to_string(pub.records.size()));
    }
    return pub;
}

std::vector<std::string> SplitPub(const Pub& pub)
{
    std::vector<std::string> parts;
    const std::size_t per = pub.kind->perPart;
    for (std::size_t start = 0; start < std::max<std::size_t>(pub.records.size(), 1); start += per) {
        std::string part = pub.header;
        for (std::size_t i = start; i < std::min(start + per, pub.records.size()); ++i) {
            part += pub.records[i];
        }
        parts.push_back(std::move(part));
    }
    return parts;
}

std::vector<std::pair<std::string, std::size_t>> WritePubParts(const Pub& pub, const std::filesystem::path& folder)
{
    std::vector<std::pair<std::string, std::size_t>> written;
    int number = 1;
    for (const std::string& data : SplitPub(pub)) {
        const std::string name = pub.kind->PartName(number++);
        WriteBytes(folder / name, data);
        written.emplace_back(name, data.size() - kPubHeader);
    }
    return written;
}

bool IsPubPart(const PubKind& kind, std::string_view name)
{
    const std::string_view prefix = kind.prefix;
    const std::string suffix = std::string(".") + kind.name;
    if (name.size() != prefix.size() + 3 + suffix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = asciiLower(name[i]);
        bool fits = false;
        if (i < prefix.size()) {
            fits = c == prefix[i];
        } else if (i < prefix.size() + 3) {
            fits = c >= '0' && c <= '9';
        } else {
            fits = c == suffix[i - prefix.size() - 3];
        }
        if (!fits) {
            return false;
        }
    }
    return true;
}

std::vector<std::filesystem::path> PubPartFiles(const PubKind& kind, const std::filesystem::path& folder)
{
    std::vector<std::filesystem::path> files;
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) {
        return files;
    }
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        const std::u8string name = entry.path().filename().u8string();
        if (IsPubPart(kind, std::string(name.begin(), name.end()))) {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return a.filename().u8string() < b.filename().u8string();
    });
    return files;
}

void RemovePubParts(const PubKind& kind, const std::filesystem::path& folder)
{
    for (const std::filesystem::path& path : PubPartFiles(kind, folder)) {
        std::error_code error;
        if (std::filesystem::is_directory(path, error) || !std::filesystem::remove(path, error)) {
            throw FileError(Shown(path) + ": cannot be removed" + (error ? " (" + error.message() + ")" : ""));
        }
    }
}

std::vector<std::string> CheckPubParts(const std::filesystem::path& folder)
{
    std::vector<std::string> problems;
    for (const PubKind& kind : kKinds) {
        for (std::string& problem : checkKind(folder, kind)) {
            problems.push_back(std::move(problem));
        }
    }
    return problems;
}

} // namespace verity::tools::world
