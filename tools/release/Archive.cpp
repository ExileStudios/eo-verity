#include "Archive.h"

#include <lzma.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <optional>
#include <set>

namespace verity::release {

namespace {

constexpr std::int64_t kFirstZipTime = 315532800; // 1980-01-01 00:00:00 UTC
constexpr std::size_t kBlock = 512;
constexpr std::size_t kRecord = 20 * kBlock;

void PutU16(std::string& out, std::uint32_t value)
{
    out += static_cast<char>(value & 0xFFU);
    out += static_cast<char>((value >> 8U) & 0xFFU);
}

void PutU32(std::string& out, std::uint32_t value)
{
    PutU16(out, value & 0xFFFFU);
    PutU16(out, value >> 16U);
}

std::uint32_t U16At(std::string_view bytes, std::size_t at)
{
    if (at + 2 > bytes.size()) {
        throw ArchiveError("the archive is cut short");
    }
    return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at])) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 1])) << 8U;
}

std::uint32_t U32At(std::string_view bytes, std::size_t at)
{
    return U16At(bytes, at) | U16At(bytes, at + 2) << 16U;
}

std::uint32_t Size32(std::size_t size)
{
    if (size > std::numeric_limits<std::uint32_t>::max()) {
        throw ArchiveError("a file of 4 GiB or more does not fit a zip without zip64");
    }
    return static_cast<std::uint32_t>(size);
}

// Days since 1970-01-01 as a civil date (the proleptic Gregorian calendar).
struct CivilTime {
    std::int64_t year;
    unsigned month, day, hour, minute, second;
};

CivilTime UtcOf(std::int64_t seconds)
{
    std::int64_t days = seconds / 86400;
    std::int64_t rest = seconds % 86400;
    if (rest < 0) {
        rest += 86400;
        --days;
    }
    days += 719468;
    const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const auto dayOfEra = static_cast<unsigned>(days - era * 146097);
    const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const unsigned dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const unsigned shifted = (5 * dayOfYear + 2) / 153;
    const unsigned day = dayOfYear - (153 * shifted + 2) / 5 + 1;
    const unsigned month = shifted < 10 ? shifted + 3 : shifted - 9;
    const std::int64_t year = static_cast<std::int64_t>(yearOfEra) + era * 400 + (month <= 2 ? 1 : 0);
    const auto clock = static_cast<unsigned>(rest);
    return {year, month, day, clock / 3600, clock / 60 % 60, clock % 60};
}

bool IsAscii(std::string_view text)
{
    return std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

// An octal number field of `digits` bytes: digits - 1 octal digits, then NUL (the ustar range).
std::string Octal(std::uint64_t value, std::size_t digits)
{
    std::string out(digits - 1, '0');
    for (std::size_t i = digits - 1; i-- > 0 && value != 0; value >>= 3U) {
        out[i] = static_cast<char>('0' + (value & 7U));
    }
    if (value != 0) {
        throw ArchiveError("a number too large for a ustar field");
    }
    return out + '\0';
}

// One ustar header block: the fields ustar holds for a member with no owner, link or device.
std::string UstarHeader(std::string_view name, unsigned mode, std::uint64_t size, std::int64_t mtime, char type)
{
    std::string block(kBlock, '\0');
    // stn(name, 100, "ascii", "replace"): a non-ASCII character becomes '?' (its pax header holds the real name)
    std::string ascii;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (c < 0x80) {
            ascii += static_cast<char>(c);
        } else if (c >= 0xC0) {
            ascii += '?';
        }
    }
    block.replace(0, std::min<std::size_t>(ascii.size(), 100), ascii, 0, 100);
    block.replace(100, 8, Octal(mode & 07777U, 8));
    block.replace(108, 8, Octal(0, 8));
    block.replace(116, 8, Octal(0, 8));
    block.replace(124, 12, Octal(size, 12));
    if (mtime < 0) {
        throw ArchiveError("a time before 1970 does not fit a ustar field");
    }
    block.replace(136, 12, Octal(static_cast<std::uint64_t>(mtime), 12));
    block.replace(148, 8, 8, ' ');
    block[156] = type;
    block.replace(257, 8,
                  std::string("ustar\0"
                              "00",
                              8));
    unsigned sum = 0;
    for (const char c : block) {
        sum += static_cast<unsigned char>(c);
    }
    std::array<char, 8> digits{};
    std::snprintf(digits.data(), digits.size(), "%06o", sum);
    block.replace(148, 6, digits.data(), 6);
    block[154] = '\0';
    return block;
}

void Pad(std::string& out, std::size_t unit)
{
    if (out.size() % unit != 0) {
        out.append(unit - out.size() % unit, '\0');
    }
}

// A member's header, with a pax header before it when ustar cannot hold its name.
void AddMember(std::string& out, const std::string& name, unsigned mode, std::string_view data, std::int64_t mtime,
               char type)
{
    if (!IsAscii(name) || name.size() > 100) {
        const std::string record = " path=" + name + "\n";
        // a record's length counts its own digits
        std::size_t length = 0;
        for (;;) {
            const std::size_t total = record.size() + std::to_string(length).size();
            if (total == length) {
                break;
            }
            length = total;
        }
        const std::string records = std::to_string(length) + record;
        out += UstarHeader("././@PaxHeader", 0, records.size(), 0, 'x');
        out += records;
        Pad(out, kBlock);
    }
    out += UstarHeader(name, mode, data.size(), mtime, type);
    out += data;
    Pad(out, kBlock);
}

std::string Inflated(std::string_view data, int windowBits, bool members)
{
    z_stream stream{};
    if (inflateInit2(&stream, windowBits) != Z_OK) {
        throw ArchiveError("zlib: cannot start inflating");
    }
    std::string out;
    std::array<unsigned char, 1U << 16U> buffer{};
    std::size_t at = 0;
    int result = Z_OK;
    for (;;) {
        const std::size_t chunk = std::min<std::size_t>(data.size() - at, std::numeric_limits<uInt>::max());
        stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data() + at));
        stream.avail_in = static_cast<uInt>(chunk);
        stream.next_out = buffer.data();
        stream.avail_out = static_cast<uInt>(buffer.size());
        result = inflate(&stream, Z_NO_FLUSH);
        out.append(reinterpret_cast<const char*>(buffer.data()), buffer.size() - stream.avail_out);
        at += chunk - stream.avail_in;
        if (result == Z_STREAM_END) {
            if (!members || at == data.size()) {
                break;
            }
            inflateReset(&stream);
            continue;
        }
        if (result != Z_OK && !(result == Z_BUF_ERROR && stream.avail_out == 0)) {
            inflateEnd(&stream);
            throw ArchiveError("the compressed data is damaged or cut short");
        }
        if (at == data.size() && stream.avail_out != 0) {
            inflateEnd(&stream);
            throw ArchiveError("the compressed data is cut short");
        }
    }
    inflateEnd(&stream);
    return out;
}

// A text field: the bytes up to the first NUL.
std::string Nts(std::string_view field)
{
    return std::string(field.substr(0, field.find('\0')));
}

// A number field: octal, or base-256 when its first byte is 0x80 or 0xFF.
std::uint64_t Nti(std::string_view field)
{
    const auto first = static_cast<unsigned char>(field[0]);
    if (first == 0x80 || first == 0xFF) {
        if (first == 0xFF) {
            throw ArchiveError("a negative number in a tar header");
        }
        std::uint64_t value = 0;
        for (std::size_t i = 1; i < field.size(); ++i) {
            value = value << 8U | static_cast<unsigned char>(field[i]);
        }
        return value;
    }
    const std::string text = Nts(field);
    const std::size_t a = text.find_first_not_of(' ');
    const std::size_t b = text.find_last_not_of(' ');
    if (a == std::string::npos) {
        return 0;
    }
    std::uint64_t value = 0;
    for (std::size_t i = a; i <= b; ++i) {
        if (text[i] < '0' || text[i] > '7') {
            throw ArchiveError("a number in a tar header is not octal");
        }
        value = value << 3U | static_cast<std::uint64_t>(text[i] - '0');
    }
    return value;
}

bool HeaderChecksumMatches(std::string_view block)
{
    const std::uint64_t stored = Nti(block.substr(148, 8));
    std::uint64_t unsignedSum = 8 * static_cast<std::uint64_t>(' ');
    std::int64_t signedSum = 8 * static_cast<std::int64_t>(' ');
    for (std::size_t i = 0; i < kBlock; ++i) {
        if (i >= 148 && i < 156) {
            continue;
        }
        unsignedSum += static_cast<unsigned char>(block[i]);
        signedSum += static_cast<signed char>(block[i]);
    }
    return stored == unsignedSum || static_cast<std::int64_t>(stored) == signedSum;
}

// pax records "LENGTH KEY=VALUE\n" -> {KEY: VALUE}
std::map<std::string, std::string> PaxRecords(std::string_view data)
{
    std::map<std::string, std::string> records;
    std::size_t at = 0;
    while (at < data.size() && data[at] != '\0') {
        const std::size_t space = data.find(' ', at);
        if (space == std::string_view::npos) {
            throw ArchiveError("a damaged pax header");
        }
        std::size_t length = 0;
        for (std::size_t i = at; i < space; ++i) {
            if (data[i] < '0' || data[i] > '9') {
                throw ArchiveError("a damaged pax header");
            }
            length = length * 10 + static_cast<std::size_t>(data[i] - '0');
        }
        if (length == 0 || at + length > data.size() || data[at + length - 1] != '\n') {
            throw ArchiveError("a damaged pax header");
        }
        const std::string_view record = data.substr(space + 1, at + length - 1 - (space + 1));
        const std::size_t equals = record.find('=');
        if (equals == std::string_view::npos) {
            throw ArchiveError("a damaged pax header");
        }
        records[std::string(record.substr(0, equals))] = std::string(record.substr(equals + 1));
        at += length;
    }
    return records;
}

} // namespace

std::string Deflate(std::string_view data, int level)
{
    z_stream stream{};
    if (deflateInit2(&stream, level, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        throw ArchiveError("zlib: cannot start deflating");
    }
    std::string out;
    std::array<unsigned char, 1U << 16U> buffer{};
    std::size_t at = 0;
    for (;;) {
        const std::size_t chunk = std::min<std::size_t>(data.size() - at, std::numeric_limits<uInt>::max());
        stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data() + at));
        stream.avail_in = static_cast<uInt>(chunk);
        const bool last = at + chunk == data.size();
        int result = Z_OK;
        do {
            stream.next_out = buffer.data();
            stream.avail_out = static_cast<uInt>(buffer.size());
            result = deflate(&stream, last ? Z_FINISH : Z_NO_FLUSH);
            out.append(reinterpret_cast<const char*>(buffer.data()), buffer.size() - stream.avail_out);
        } while (stream.avail_out == 0);
        at += chunk;
        if (last) {
            if (result != Z_STREAM_END) {
                deflateEnd(&stream);
                throw ArchiveError("zlib: deflate did not finish");
            }
            break;
        }
    }
    deflateEnd(&stream);
    return out;
}

std::uint32_t Crc32(std::string_view data)
{
    uLong crc = crc32(0, nullptr, 0);
    for (std::size_t at = 0; at < data.size();) {
        const std::size_t chunk = std::min<std::size_t>(data.size() - at, std::numeric_limits<uInt>::max());
        crc = crc32(crc, reinterpret_cast<const Bytef*>(data.data() + at), static_cast<uInt>(chunk));
        at += chunk;
    }
    return static_cast<std::uint32_t>(crc);
}

std::string WriteZip(const std::string& stem, const Files& files, std::int64_t when)
{
    const CivilTime t = UtcOf(std::max(when, kFirstZipTime));
    const auto field = [](auto value) { return static_cast<std::uint32_t>(value); };
    const std::uint32_t dosDate = field(t.year - 1980) << 9U | field(t.month) << 5U | field(t.day);
    const std::uint32_t dosTime = field(t.hour) << 11U | field(t.minute) << 5U | field(t.second / 2);
    std::string out;
    std::string central;
    for (const auto& [path, data] : files) {
        std::string name = stem;
        name.append("/").append(path);
        const std::string packed = Deflate(data, 9);
        const std::uint32_t crc = Crc32(data);
        const std::uint32_t flags = IsAscii(name) ? 0 : 0x800; // bit 11: the name is UTF-8
        const std::uint32_t offset = Size32(out.size());
        PutU32(out, 0x04034B50);
        out += static_cast<char>(20); // version needed to extract
        out += '\0';
        PutU16(out, flags);
        PutU16(out, 8); // deflated
        PutU16(out, dosTime);
        PutU16(out, dosDate);
        PutU32(out, crc);
        PutU32(out, Size32(packed.size()));
        PutU32(out, Size32(data.size()));
        PutU16(out, Size32(name.size()));
        PutU16(out, 0);
        out += name;
        out += packed;

        PutU32(central, 0x02014B50);
        central += static_cast<char>(20); // version made by
        central += static_cast<char>(3);  // on Unix, so the permissions are read
        central += static_cast<char>(20);
        central += '\0';
        PutU16(central, flags);
        PutU16(central, 8);
        PutU16(central, dosTime);
        PutU16(central, dosDate);
        PutU32(central, crc);
        PutU32(central, Size32(packed.size()));
        PutU32(central, Size32(data.size()));
        PutU16(central, Size32(name.size()));
        PutU16(central, 0); // extra
        PutU16(central, 0); // comment
        PutU16(central, 0); // disk
        PutU16(central, 0); // internal attributes
        PutU32(central, 0100644U << 16U);
        PutU32(central, offset);
        central += name;
    }
    if (files.size() > 0xFFFF) {
        throw ArchiveError("more than 65535 files do not fit a zip without zip64");
    }
    const std::uint32_t centralAt = Size32(out.size());
    out += central;
    PutU32(out, 0x06054B50);
    PutU16(out, 0);
    PutU16(out, 0);
    PutU16(out, static_cast<std::uint32_t>(files.size()));
    PutU16(out, static_cast<std::uint32_t>(files.size()));
    PutU32(out, Size32(central.size()));
    PutU32(out, centralAt);
    PutU16(out, 0);
    return out;
}

std::string WriteTar(const std::string& stem, const Files& files, std::int64_t when,
                     const std::function<bool(const std::string&)>& executable)
{
    const std::string prefix = stem.empty() ? std::string() : stem + "/";
    std::set<std::string> folders;
    if (!stem.empty()) {
        folders.insert(stem);
    }
    for (const auto& entry : files) {
        const std::string full = prefix + entry.first;
        if (full.find('/') != std::string::npos) {
            folders.insert(full.substr(0, full.rfind('/')));
        }
    }
    std::string out;
    for (const std::string& folder : folders) {
        AddMember(out, folder + "/", 0755, {}, when, '5');
    }
    for (const auto& [path, data] : files) {
        std::string name = prefix;
        name.append(path);
        AddMember(out, name, executable(path) ? 0755 : 0644, data, when, '0');
    }
    out.append(2 * kBlock, '\0');
    Pad(out, kRecord);
    return out;
}

std::string Gzip(std::string_view data)
{
    std::string out("\x1F\x8B\x08\x00\x00\x00\x00\x00\x02\xFF", 10); // deflate, no flags, time 0, best, unknown OS
    out += Deflate(data, 9);
    PutU32(out, Crc32(data));
    PutU32(out, static_cast<std::uint32_t>(data.size() & 0xFFFFFFFFU));
    return out;
}

std::vector<Entry> ReadZip(std::string_view bytes)
{
    // the end record: 22 bytes, then a comment of up to 65535
    std::size_t end = std::string_view::npos;
    if (bytes.size() >= 22) {
        const std::size_t lowest = bytes.size() > 22 + 0xFFFF ? bytes.size() - 22 - 0xFFFF : 0;
        for (std::size_t at = bytes.size() - 22;; --at) {
            if (U32At(bytes, at) == 0x06054B50) {
                end = at;
                break;
            }
            if (at == lowest) {
                break;
            }
        }
    }
    if (end == std::string_view::npos) {
        throw ArchiveError("not a zip file");
    }
    const std::uint32_t count = U16At(bytes, end + 10);
    std::size_t at = U32At(bytes, end + 16);
    std::vector<Entry> entries;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (U32At(bytes, at) != 0x02014B50) {
            throw ArchiveError("a damaged zip central directory");
        }
        const std::uint32_t flags = U16At(bytes, at + 8);
        const std::uint32_t method = U16At(bytes, at + 10);
        const std::uint32_t crc = U32At(bytes, at + 16);
        const std::uint32_t packedSize = U32At(bytes, at + 20);
        const std::uint32_t size = U32At(bytes, at + 24);
        const std::uint32_t nameLength = U16At(bytes, at + 28);
        const std::uint32_t extraLength = U16At(bytes, at + 30);
        const std::uint32_t commentLength = U16At(bytes, at + 32);
        const std::uint32_t local = U32At(bytes, at + 42);
        if (at + 46 + nameLength > bytes.size()) {
            throw ArchiveError("the zip is cut short");
        }
        Entry entry;
        entry.name = std::string(bytes.substr(at + 46, nameLength));
        at += 46 + nameLength + extraLength + commentLength;
        if ((flags & 1U) != 0) {
            throw ArchiveError(entry.name + ": encrypted");
        }
        if (U32At(bytes, local) != 0x04034B50) {
            throw ArchiveError(entry.name + ": a damaged zip entry");
        }
        const std::size_t dataAt = local + 30 + U16At(bytes, local + 26) + U16At(bytes, local + 28);
        if (dataAt + packedSize > bytes.size()) {
            throw ArchiveError("the zip is cut short");
        }
        const std::string_view packed = bytes.substr(dataAt, packedSize);
        if (method == 0) {
            entry.data = std::string(packed);
        } else if (method == 8) {
            entry.data = Inflated(packed, -15, false);
        } else {
            throw ArchiveError(entry.name + ": compression method " + std::to_string(method) + " is not read");
        }
        if (entry.data.size() != size || Crc32(entry.data) != crc) {
            throw ArchiveError(entry.name + ": its CRC-32 or size does not match");
        }
        if (!entry.name.empty() && entry.name.back() == '/') {
            entry.kind = Entry::Kind::Folder;
            entry.name.pop_back();
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::vector<Entry> ReadTar(std::string_view bytes)
{
    std::vector<Entry> entries;
    std::map<std::string, std::string> global;
    std::map<std::string, std::string> next;
    std::optional<std::string> longName;
    std::optional<std::string> longLink;
    std::size_t at = 0;
    while (at + kBlock <= bytes.size()) {
        const std::string_view block = bytes.substr(at, kBlock);
        if (block.find_first_not_of('\0') == std::string_view::npos) {
            break;
        }
        if (!HeaderChecksumMatches(block)) {
            throw ArchiveError("a tar header's checksum does not match");
        }
        at += kBlock;
        std::string name = Nts(block.substr(0, 100));
        std::uint64_t size = Nti(block.substr(124, 12));
        char type = block[156];
        // ustar's name prefix; a GNU header (magic "ustar  ") keeps times there instead
        const bool posix = block.substr(257, 6) == std::string_view("ustar\0", 6);
        const std::string prefix = posix ? Nts(block.substr(345, 155)) : std::string();
        const bool gnuType = type == 'L' || type == 'K' || type == 'S';
        if (type == '\0' && !name.empty() && name.back() == '/') {
            type = '5';
        }
        if (type == '5') {
            while (!name.empty() && name.back() == '/') {
                name.pop_back();
            }
        }
        if (!prefix.empty() && !gnuType) {
            name.insert(0, prefix + "/");
        }
        const bool hasData = type == '0' || type == '\0' || type == '7' ||
                             std::string_view("123456LKSxgX").find(type) == std::string_view::npos;
        const bool special = type == 'L' || type == 'K' || type == 'x' || type == 'g' || type == 'X';
        if ((special || hasData) && size > bytes.size() - at) {
            throw ArchiveError("the tar is cut short");
        }
        const std::string_view data = special || hasData ? bytes.substr(at, static_cast<std::size_t>(size)) : "";
        if (special || hasData) {
            at += (static_cast<std::size_t>(size) + kBlock - 1) / kBlock * kBlock;
        }
        if (type == 'L') {
            longName = Nts(data);
            continue;
        }
        if (type == 'K') {
            longLink = Nts(data);
            continue;
        }
        if (type == 'x' || type == 'X') {
            for (auto& [key, value] : PaxRecords(data)) {
                next[key] = value;
            }
            continue;
        }
        if (type == 'g') {
            for (auto& [key, value] : PaxRecords(data)) {
                global[key] = value;
            }
            continue;
        }
        std::map<std::string, std::string> pax = global;
        for (const auto& [key, value] : next) {
            pax[key] = value;
        }
        next.clear();
        if (longName) {
            name = *longName;
            longName.reset();
        }
        if (const auto path = pax.find("path"); path != pax.end()) {
            name = path->second;
        }
        Entry entry;
        entry.mode = static_cast<unsigned>(Nti(block.substr(100, 8)) & 07777U);
        entry.uid = Nti(block.substr(108, 8));
        if (const auto uid = pax.find("uid"); uid != pax.end() && !uid->second.empty() &&
                                              uid->second.find_first_not_of("0123456789") == std::string::npos) {
            entry.uid = std::stoull(uid->second);
        }
        entry.target = longLink ? *longLink : Nts(block.substr(157, 100));
        longLink.reset();
        if (const auto link = pax.find("linkpath"); link != pax.end()) {
            entry.target = link->second;
        }
        if (type == '0' || type == '\0' || type == '7') {
            entry.kind = Entry::Kind::File;
            entry.data = std::string(data);
        } else if (type == '5') {
            entry.kind = Entry::Kind::Folder;
            while (!name.empty() && name.back() == '/') {
                name.pop_back();
            }
        } else if (type == '1' || type == '2') {
            entry.kind = Entry::Kind::Link;
            entry.hardLink = type == '1';
        } else {
            entry.kind = Entry::Kind::Other;
        }
        entry.name = std::move(name);
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::string Gunzip(std::string_view bytes)
{
    if (bytes.size() < 18 || static_cast<unsigned char>(bytes[0]) != 0x1F ||
        static_cast<unsigned char>(bytes[1]) != 0x8B) {
        throw ArchiveError("not a gzip file");
    }
    return Inflated(bytes, 16 + 15, true);
}

std::string Xz(std::string_view data)
{
    lzma_stream stream = LZMA_STREAM_INIT;
    if (lzma_easy_encoder(&stream, 6, LZMA_CHECK_CRC64) != LZMA_OK) {
        throw ArchiveError("liblzma: cannot start encoding");
    }
    std::string out;
    std::array<std::uint8_t, 1U << 16U> buffer{};
    stream.next_in = reinterpret_cast<const std::uint8_t*>(data.data());
    stream.avail_in = data.size();
    for (;;) {
        stream.next_out = buffer.data();
        stream.avail_out = buffer.size();
        const lzma_ret result = lzma_code(&stream, LZMA_FINISH);
        out.append(reinterpret_cast<const char*>(buffer.data()), buffer.size() - stream.avail_out);
        if (result == LZMA_STREAM_END) {
            break;
        }
        if (result != LZMA_OK) {
            lzma_end(&stream);
            throw ArchiveError("liblzma: encoding failed");
        }
    }
    lzma_end(&stream);
    return out;
}

std::string Unxz(std::string_view bytes)
{
    lzma_stream stream = LZMA_STREAM_INIT;
    if (lzma_stream_decoder(&stream, std::numeric_limits<std::uint64_t>::max(), LZMA_CONCATENATED) != LZMA_OK) {
        throw ArchiveError("liblzma: cannot start decoding");
    }
    std::string out;
    std::array<std::uint8_t, 1U << 16U> buffer{};
    stream.next_in = reinterpret_cast<const std::uint8_t*>(bytes.data());
    stream.avail_in = bytes.size();
    for (;;) {
        stream.next_out = buffer.data();
        stream.avail_out = buffer.size();
        const lzma_ret result = lzma_code(&stream, LZMA_FINISH);
        out.append(reinterpret_cast<const char*>(buffer.data()), buffer.size() - stream.avail_out);
        if (result == LZMA_STREAM_END) {
            break;
        }
        if (result != LZMA_OK) {
            lzma_end(&stream);
            throw ArchiveError("not an xz file, or a damaged one");
        }
    }
    lzma_end(&stream);
    return out;
}

std::vector<Entry> ReadAr(std::string_view bytes)
{
    if (bytes.substr(0, 8) != "!<arch>\n") {
        throw ArchiveError("not an ar archive");
    }
    std::vector<Entry> members;
    std::size_t at = 8;
    while (at < bytes.size()) {
        if (at + 60 > bytes.size()) {
            throw ArchiveError("the ar archive is cut short");
        }
        auto field = [&](std::size_t from, std::size_t length) {
            std::string text(bytes.substr(at + from, length));
            const std::size_t a = text.find_first_not_of(" \t\r\n");
            const std::size_t b = text.find_last_not_of(" \t\r\n");
            return a == std::string::npos ? std::string() : text.substr(a, b - a + 1);
        };
        Entry member;
        member.name = field(0, 16);
        const std::string sizeText = field(48, 10);
        if (sizeText.empty() || sizeText.find_first_not_of("0123456789") != std::string::npos) {
            throw ArchiveError("a damaged ar header");
        }
        const unsigned long long sizeValue = std::stoull(sizeText); // ten digits: more than a 32-bit size_t holds
        if (sizeValue > bytes.size() - at - 60) {
            throw ArchiveError("the ar archive is cut short");
        }
        const auto size = static_cast<std::size_t>(sizeValue);
        member.data = std::string(bytes.substr(at + 60, size));
        members.push_back(std::move(member));
        at += 60 + size + (size & 1U);
    }
    return members;
}

} // namespace verity::release
