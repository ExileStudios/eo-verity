#include "versions/Versions.h"

#include <cctype>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace verity::versions {

namespace {

constexpr int kNumberBase = 253;
constexpr unsigned char kNumberEmpty = 254;
constexpr unsigned char kBreak = 255;
constexpr int kInitVersion = 1;   // raw init reply 1: the wrong version, with the version wanted
constexpr int kInitProtocol = 20; // raw init reply 20: an incompatible protocol, with its number

std::string trim(std::string_view s)
{
    std::size_t a = 0;
    std::size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) {
        ++a;
    }
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) {
        --b;
    }
    return std::string(s.substr(a, b - a));
}

// EO_EncodeNumber: base 253, each digit + 1, the unused digits 254.
std::string encodeNumber(int value, int width)
{
    std::string out;
    for (int i = 0; i < width; ++i) {
        if (value > 0 || i == 0) {
            out += static_cast<char>(value % kNumberBase + 1);
            value /= kNumberBase;
        } else {
            out += static_cast<char>(kNumberEmpty);
        }
    }
    return out;
}

// DecodeNumber for the digits at `at`: 254 (and 0) end the number.
int decodeNumber(const std::string& data, std::size_t at, int width)
{
    int value = 0;
    int scale = 1;
    for (int i = 0; i < width; ++i) {
        const auto digit = static_cast<unsigned char>(data[at + static_cast<std::size_t>(i)]);
        if (digit == kNumberEmpty || digit == 0) {
            break;
        }
        value += (digit - 1) * scale;
        scale *= kNumberBase;
    }
    return value;
}

// One pub kind as the 0.0.28 client reads it: its files, its records per part, and the size of a record at `at`.
struct PubKind {
    const char* prefix;    // pub/<prefix>NNN.<extension>
    const char* extension; // also the header's three letters, upper case
    int perPart;
    std::size_t (*recordSize)(const std::string& data, std::size_t at); // 0: the record does not fit
};

std::size_t named(const std::string& data, std::size_t at, std::size_t fixed)
{
    const std::size_t size = 1 + static_cast<std::size_t>(decodeNumber(data, at, 1)) + fixed;
    return at + size <= data.size() ? size : 0;
}

constexpr PubKind kKinds[] = {
    {"dat", "eif", 900, [](const std::string& d, std::size_t at) { return named(d, at, 58); }},
    {"dtn", "enf", 900, [](const std::string& d, std::size_t at) { return named(d, at, 39); }},
    {"dsl", "esf", 900,
     [](const std::string& d, std::size_t at) -> std::size_t {
         if (at + 2 > d.size()) {
             return 0;
         }
         const std::size_t size = 2 + static_cast<std::size_t>(decodeNumber(d, at, 1)) +
                                  static_cast<std::size_t>(decodeNumber(d, at + 1, 1)) + 51;
         return at + size <= d.size() ? size : 0;
     }},
    {"dat", "ecf", 250, [](const std::string& d, std::size_t at) { return named(d, at, 14); }},
};

constexpr std::size_t kHeader = 10;

std::filesystem::path partPath(const std::filesystem::path& folder, const PubKind& kind, int part)
{
    std::string number = std::to_string(part);
    number.insert(0, number.size() < 3 ? 3 - number.size() : 0, '0');
    return folder / (std::string(kind.prefix) + number + "." + kind.extension);
}

bool readFile(const std::filesystem::path& path, std::string& data)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

bool hasMagic(const std::string& data, const PubKind& kind)
{
    if (data.size() < kHeader) {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        if (data[static_cast<std::size_t>(i)] != std::toupper(static_cast<unsigned char>(kind.extension[i]))) {
            return false;
        }
    }
    return true;
}

void checkKind(const std::filesystem::path& folder, const PubKind& kind, std::vector<std::string>& problems)
{
    std::string data;
    if (!readFile(partPath(folder, kind, 1), data) || !hasMagic(data, kind)) {
        return; // no files of this kind: the original loads none either
    }
    const int total = decodeNumber(data, 7, 2);
    // The parts as the original finds them: numbered from 1, up to the first missing file or one without the header.
    std::vector<std::pair<std::filesystem::path, int>> parts;
    for (int part = 1;; ++part) {
        const std::filesystem::path path = partPath(folder, kind, part);
        if (part > 1 && (!readFile(path, data) || !hasMagic(data, kind))) {
            break;
        }
        int records = 0;
        std::size_t at = kHeader;
        while (at < data.size()) {
            const std::size_t size = kind.recordSize(data, at);
            if (size == 0) {
                problems.push_back(path.generic_string() + ": record " + std::to_string(records + 1) +
                                   " runs past the end of the file");
                return;
            }
            at += size;
            ++records;
        }
        parts.emplace_back(path, records);
    }
    int loaded = 0;
    for (std::size_t i = 0; i < parts.size() && loaded < total; ++i) {
        const auto& [path, records] = parts[i];
        const bool last = i + 1 == parts.size();
        if (records > kind.perPart || (!last && records != kind.perPart)) {
            problems.push_back(path.generic_string() + ": " + std::to_string(records) + " records, and the 0.0.28 " +
                               "client reads " + std::to_string(kind.perPart) + " from each part but the last, up " +
                               "to " + std::to_string(kind.perPart) + " from the last (a 0.3 Pub Studio file: save " +
                               "it with the 0.0.28 Pub Studio)");
            return;
        }
        loaded += records;
    }
    if (loaded < total) {
        problems.push_back(partPath(folder, kind, 1).generic_string() + ": the header counts " + std::to_string(total) +
                           " records, the parts hold " + std::to_string(loaded));
    }
}

} // namespace

ClientSet ParseClients(const std::string& value, const std::string& where)
{
    ClientSet set{false, false};
    std::size_t start = 0;
    while (start <= value.size()) {
        const std::size_t comma = value.find(',', start);
        const std::string item =
            trim(value.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (item == "0.0.28") {
            set.v0028 = true;
        } else if (item == "0.3.29") {
            set.v0329 = true;
        } else {
            std::string message = where + ": clients must be 0.0.28, 0.3.29 or both (0.0.28, 0.3.29), got '";
            message.append(value).append("'");
            throw std::runtime_error(message);
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return set;
}

std::string Describe(const ClientSet& clients)
{
    if (clients.v0028 && clients.v0329) {
        return "0.0.28, 0.3.29";
    }
    return clients.v0329 ? "0.3.29" : "0.0.28";
}

Verdict Judge(const ClientSet& clients, int major, int minor, int patch)
{
    const Protocol spoken = clients.v0329 ? Protocol::V0329 : Protocol::V0028;
    if (major == 0 && minor == 3) {
        if (!clients.v0329) {
            return {Verdict::Kind::Protocol, spoken, 0, 0, 0};
        }
        if (patch >= 29) {
            return {Verdict::Kind::Original, Protocol::V0329, 0, 0, 0};
        }
        return {Verdict::Kind::Version, spoken, 0, 3, 29};
    }
    if (clients.v0028) {
        // 1.0.0's rule for every client but a 0.3 one, byte for byte: the original's check decides
        return {Verdict::Kind::Original, Protocol::V0028, 0, 0, 0};
    }
    if (major == 0 && minor == 0) {
        return {Verdict::Kind::Version, spoken, 0, 3, 29};
    }
    return {Verdict::Kind::Protocol, spoken, 0, 0, 0};
}

std::string BuildRefusal(const Verdict& verdict)
{
    std::string body;
    body += static_cast<char>(kBreak);
    body += static_cast<char>(kBreak);
    if (verdict.kind == Verdict::Kind::Version) {
        body += static_cast<char>(kInitVersion);
        body += encodeNumber(verdict.major, 1) + encodeNumber(verdict.minor, 1) + encodeNumber(verdict.patch, 1);
    } else if (verdict.kind == Verdict::Kind::Protocol) {
        body += static_cast<char>(kInitProtocol);
        body += encodeNumber(static_cast<int>(verdict.protocol), 1);
    } else {
        return {};
    }
    return encodeNumber(static_cast<int>(body.size()), 2) + body;
}

std::vector<std::string> CheckPubParts(const std::filesystem::path& pubFolder)
{
    std::vector<std::string> problems;
    for (const PubKind& kind : kKinds) {
        checkKind(pubFolder, kind, problems);
    }
    return problems;
}

} // namespace verity::versions
