#include "verity/tools/Text.h"

#include "NewFileBeside.h"

#include <cctype>
#include <cstddef>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace verity::tools {

namespace {

// The path for a message: in the narrow encoding, or in UTF-8 when that cannot hold it.
std::string PathForMessage(const std::filesystem::path& path)
{
    try {
        return path.string();
    } catch (const std::exception&) {
        const std::u8string utf8 = path.u8string();
        return std::string(utf8.begin(), utf8.end());
    }
}

} // namespace

std::string ReadFile(const std::filesystem::path& path)
{
    std::error_code ignored;
    std::ifstream in(path, std::ios::binary);
    // a folder too: an ifstream opens one without an error on Linux, and then reads nothing
    if (!in || std::filesystem::is_directory(path, ignored)) {
        throw std::runtime_error("cannot read " + PathForMessage(path));
    }
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

void WriteFile(const std::filesystem::path& path, std::string_view bytes)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    // through a link to the file it names, as writing in place went
    fs::path target = path;
    if (fs::is_symlink(path, ec)) {
        const fs::path real = fs::weakly_canonical(path, ec);
        target = ec ? path : real;
    }
    const fs::path fresh = detail::NewFileBeside(target);
    bool ok = false;
    {
        // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        if (out) {
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            out.close();
            ok = !out.fail();
        }
    }
#if !defined(_WIN32)
    // the replaced file's mode (an executable stays one); Windows' new file takes its folder's rules, as before
    const fs::file_status old = fs::status(target, ec);
    if (ok && !ec && fs::is_regular_file(old)) {
        fs::permissions(fresh, old.permissions(), ec);
    }
#endif
    if (ok) {
        fs::rename(fresh, target, ec);
        ok = !ec;
    }
    if (!ok) {
        fs::remove(fresh, ec);
        throw std::runtime_error("cannot write " + PathForMessage(path));
    }
}

void CopyFileOver(const std::filesystem::path& from, const std::filesystem::path& to)
{
    namespace fs = std::filesystem;
    if (fs::is_regular_file(fs::symlink_status(to)) && !fs::equivalent(from, to)) {
        fs::remove(to);
    }
    fs::copy_file(from, to, fs::copy_options::overwrite_existing);
}

void CopyFolderInto(const std::filesystem::path& from, const std::filesystem::path& to)
{
    namespace fs = std::filesystem;
    fs::create_directories(to);
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(from)) {
        const fs::path target = to / entry.path().lexically_relative(from);
        if (entry.is_directory()) {
            fs::create_directories(target);
        } else {
            CopyFileOver(entry.path(), target);
        }
    }
}

void RemoveAll(const std::filesystem::path& path, std::error_code& ec)
{
    namespace fs = std::filesystem;
    ec.clear();
    std::error_code ignored;
    if (fs::is_directory(fs::symlink_status(path, ignored))) {
        std::error_code walking;
        for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, walking), end;
             !walking && it != end; it.increment(walking)) {
            if (it->is_regular_file(ignored)) {
                fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, ignored);
            }
        }
    } else if (fs::is_regular_file(fs::symlink_status(path, ignored))) {
        fs::permissions(path, fs::perms::owner_write, fs::perm_options::add, ignored);
    }
    fs::remove_all(path, ec);
}

void RemoveAll(const std::filesystem::path& path)
{
    std::error_code ec;
    RemoveAll(path, ec);
    if (ec) {
        throw std::filesystem::filesystem_error("cannot remove all", path, ec);
    }
}

std::filesystem::path PathFromUtf8(std::string_view text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::string PathToUtf8(const std::filesystem::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::string Lower(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string Upper(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string Trim(const std::string& s)
{
    const std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) {
        return "";
    }
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

bool ReadsAsUtf8(const std::string& bytes)
{
    bool wide = false;
    for (std::size_t i = 0; i < bytes.size();) {
        const auto b = static_cast<unsigned char>(bytes[i]);
        const std::size_t len = b < 0x80               ? 1
                                : (b & 0xE0U) == 0xC0U ? 2
                                : (b & 0xF0U) == 0xE0U ? 3
                                : (b & 0xF8U) == 0xF0U ? 4
                                                       : 0;
        if (len == 0 || (len == 2 && b < 0xC2) || i + len > bytes.size()) {
            return false;
        }
        for (std::size_t k = 1; k < len; ++k) {
            if ((static_cast<unsigned char>(bytes[i + k]) & 0xC0U) != 0x80U) {
                return false;
            }
        }
        wide = wide || len > 1;
        i += len;
    }
    return wide;
}

int Cp1252Of(unsigned code)
{
    if (code < 0x80 || (code >= 0xA0 && code <= 0xFF)) {
        return static_cast<int>(code);
    }
    static const std::pair<unsigned, int> specials[] = {
        {0x20AC, 0x80}, {0x201A, 0x82}, {0x0192, 0x83}, {0x201E, 0x84}, {0x2026, 0x85}, {0x2020, 0x86}, {0x2021, 0x87},
        {0x02C6, 0x88}, {0x2030, 0x89}, {0x0160, 0x8A}, {0x2039, 0x8B}, {0x0152, 0x8C}, {0x017D, 0x8E}, {0x2018, 0x91},
        {0x2019, 0x92}, {0x201C, 0x93}, {0x201D, 0x94}, {0x2022, 0x95}, {0x2013, 0x96}, {0x2014, 0x97}, {0x02DC, 0x98},
        {0x2122, 0x99}, {0x0161, 0x9A}, {0x203A, 0x9B}, {0x0153, 0x9C}, {0x017E, 0x9E}, {0x0178, 0x9F}};
    for (const auto& [u, b] : specials) {
        if (u == code) {
            return b;
        }
    }
    return -1;
}

namespace {

void appendUtf8(std::string& out, unsigned code)
{
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0U | (code >> 6U));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    } else {
        out += static_cast<char>(0xE0U | (code >> 12U));
        out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    }
}

// The code point of the UTF-8 sequence at `i` and its length, or a length of 0 for a byte that starts none.
std::size_t decodeUtf8(const std::string& s, std::size_t i, unsigned& code)
{
    const auto b = static_cast<unsigned char>(s[i]);
    std::size_t len = 0;
    if (b < 0x80) {
        code = b;
        return 1;
    }
    if (b >= 0xC2 && b <= 0xDF) {
        code = b & 0x1FU;
        len = 2;
    } else if ((b & 0xF0U) == 0xE0U) {
        code = b & 0x0FU;
        len = 3;
    } else if (b >= 0xF0 && b <= 0xF4) {
        code = b & 0x07U;
        len = 4;
    } else {
        return 0;
    }
    if (i + len > s.size()) {
        return 0;
    }
    for (std::size_t k = 1; k < len; ++k) {
        const auto c = static_cast<unsigned char>(s[i + k]);
        if ((c & 0xC0U) != 0x80U) {
            return 0;
        }
        code = (code << 6U) | (c & 0x3FU);
    }
    const unsigned least = len == 2 ? 0x80 : len == 3 ? 0x800 : 0x10000;
    if (code < least || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
        return 0;
    }
    return len;
}

} // namespace

bool IsUtf8(const std::string& s)
{
    for (std::size_t i = 0; i < s.size();) {
        unsigned code = 0;
        const std::size_t len = decodeUtf8(s, i, code);
        if (len == 0) {
            return false;
        }
        i += len;
    }
    return true;
}

std::string Cp1252ToUtf8(const std::string& s)
{
    static const unsigned specials[32] = {0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                          0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D,   0x017D, 0x8F,
                                          0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                          0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};
    std::string out;
    out.reserve(s.size());
    for (const char ch : s) {
        const auto b = static_cast<unsigned char>(ch);
        appendUtf8(out, b >= 0x80 && b < 0xA0 ? specials[b - 0x80] : b);
    }
    return out;
}

std::string AsUtf8(const std::string& s)
{
    return IsUtf8(s) ? s : Cp1252ToUtf8(s);
}

std::string Latin1ToUtf8(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (const char ch : s) {
        appendUtf8(out, static_cast<unsigned char>(ch));
    }
    return out;
}

std::string Utf8ToLatin1(const std::string& s, bool& unmappable)
{
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        unsigned code = 0;
        const std::size_t len = decodeUtf8(s, i, code);
        if (len == 0 || code > 0xFF) {
            out += '?';
            unmappable = true;
            i += len == 0 ? 1 : len;
            continue;
        }
        out += static_cast<char>(code);
        i += len;
    }
    return out;
}

std::string Utf8ToCp1252(const std::string& s, bool& unmappable)
{
    std::string out;
    std::size_t i = 0;
    while (i < s.size()) {
        const auto b = static_cast<unsigned char>(s[i]);
        unsigned code = 0;
        std::size_t len = 0;
        if (b < 0x80) {
            code = b;
            len = 1;
        } else if ((b & 0xE0U) == 0xC0U) {
            code = b & 0x1FU;
            len = 2;
        } else if ((b & 0xF0U) == 0xE0U) {
            code = b & 0x0FU;
            len = 3;
        } else if ((b & 0xF8U) == 0xF0U) {
            code = b & 0x07U;
            len = 4;
        }
        bool ok = len > 0 && i + len <= s.size();
        for (std::size_t k = 1; ok && k < len; ++k) {
            const auto c = static_cast<unsigned char>(s[i + k]);
            ok = (c & 0xC0U) == 0x80U;
            code = (code << 6U) | (c & 0x3FU);
        }
        const int mapped = ok ? Cp1252Of(code) : -1;
        if (mapped < 0) {
            out += '?';
            unmappable = true;
            i += ok ? len : 1;
            continue;
        }
        out += static_cast<char>(mapped);
        i += len;
    }
    return out;
}

} // namespace verity::tools
