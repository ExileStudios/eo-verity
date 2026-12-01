#include "verity/tools/Config.h"

#include "verity/tools/Text.h"

#include <toml++/toml.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace verity::tools {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMaxLine = 4096; // Config::MaxLineLength: fgets reads at most 4095 bytes at a time

const char* const kBlanks = " \t\r\n\v\f";

bool readBytes(const fs::path& path, std::string& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream s;
    s << in.rdbuf();
    out = s.str();
    return true;
}

// The lines fgets gives in text mode with a 4096-byte buffer: CRLF is a newline, and a longer line comes in pieces.
std::vector<std::string> lines(const std::string& raw)
{
    std::string text;
    text.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n') {
            continue;
        }
        text += raw[i];
    }
    std::vector<std::string> out;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        while (line.size() > kMaxLine - 1) {
            out.push_back(line.substr(0, kMaxLine - 1));
            line.erase(0, kMaxLine - 1);
        }
        out.push_back(line);
        if (end == std::string::npos) {
            return out;
        }
        start = end + 1;
    }
}

std::string strip(const std::string& s)
{
    const std::size_t a = s.find_first_not_of(kBlanks);
    if (a == std::string::npos) {
        return "";
    }
    return s.substr(a, s.find_last_not_of(kBlanks) - a + 1);
}

// Config::Read's unescaping: \t \r \n and \\, left to right; any other backslash stays.
std::string unescape(const std::string& v)
{
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size()) {
            const char e = v[i + 1];
            if (e == 't' || e == 'r' || e == 'n' || e == '\\') {
                out += e == 't' ? '\t' : e == 'r' ? '\r' : e == 'n' ? '\n' : '\\';
                ++i;
                continue;
            }
        }
        out += v[i];
    }
    return out;
}

} // namespace

bool EoservConfig::read(const fs::path& name, bool required)
{
    const std::string shown = PathToUtf8(name);
    const fs::path root = fs::absolute(root_);
    const fs::path path = (root / name).lexically_normal();
    // the same file by any name: equivalent() asks the file system (a file's id), so case and links do not hide it
    std::error_code ec;
    if (std::any_of(reading_.begin(), reading_.end(),
                    [&](const fs::path& open) { return open == path || fs::equivalent(open, path, ec); })) {
        throw ConfigError(shown + ": the file includes itself");
    }
    if (reading_.size() >= kMaxIncludeDepth) {
        throw ConfigError(shown + ": the files include each other more than " + std::to_string(kMaxIncludeDepth) +
                          " files deep");
    }
    std::string raw;
    if (!fs::is_regular_file(path, ec) || !readBytes(path, raw)) {
        if (required) {
            throw ConfigError(shown + ": cannot read it");
        }
        return false;
    }
    const std::u8string relative = path.lexically_relative(root.lexically_normal()).generic_u8string();
    files_.emplace_back(relative.begin(), relative.end()); // UTF-8, whatever the narrow encoding
    const std::string file = files_.back();
    reading_.push_back(path);
    for (const std::string& piece : lines(raw)) {
        const std::string line = strip(piece);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string k = strip(line.substr(0, eq));
        const std::string v = strip(line.substr(eq + 1));
        if (k == "REQUIRE") {
            if (!read(v, true)) {
                reading_.pop_back();
                return false;
            }
        } else if (k == "INCLUDE" || k == "INCLUDE_NOWARN") {
            read(v, k == "INCLUDE");
        } else {
            if (values_.count(k) == 0) {
                keys_.push_back(k);
            }
            values_[k] = unescape(v);
            where_[k] = file;
        }
    }
    reading_.pop_back();
    return true;
}

const std::string* EoservConfig::get(const std::string& key) const
{
    const auto it = values_.find(key);
    return it == values_.end() ? nullptr : &it->second;
}

std::string EoservConfig::where(const std::string& key) const
{
    const auto it = where_.find(key);
    return it == where_.end() ? std::string() : it->second;
}

EoservConfig ReadEoservConfig(const fs::path& folder)
{
    EoservConfig config(folder);
    config.read("config.ini", false);
    return config;
}

// ---- TOML ---------------------------------------------------------------------------------------------------------

namespace {

template <typename T> std::string formatted(const T& v)
{
    std::ostringstream o;
    o << v;
    return o.str();
}

void flatten(const toml::table& table, const std::string& prefix, const std::string& file,
             std::map<std::string, TomlSetting>& out)
{
    for (const auto& [k, node] : table) {
        const std::string name = prefix + std::string(k.str());
        if (const toml::table* inner = node.as_table()) {
            flatten(*inner, name + ".", file, out);
            continue;
        }
        TomlSetting s;
        s.file = file;
        if (const auto* v = node.as_string()) {
            s.kind = TomlSetting::Kind::String;
            s.text = v->get();
        } else if (const auto* i = node.as_integer()) {
            s.kind = TomlSetting::Kind::Integer;
            s.integer = i->get();
            s.text = std::to_string(s.integer);
        } else if (const auto* f = node.as_floating_point()) {
            s.kind = TomlSetting::Kind::Float;
            s.number = f->get();
            s.text = formatted(*f);
        } else if (const auto* b = node.as_boolean()) {
            s.kind = TomlSetting::Kind::Boolean;
            s.boolean = b->get();
            s.text = s.boolean ? "true" : "false";
        } else if (const auto* d = node.as_date()) {
            s.kind = TomlSetting::Kind::Date;
            s.text = formatted(*d);
        } else if (const auto* t = node.as_time()) {
            s.kind = TomlSetting::Kind::Time;
            s.text = formatted(*t);
        } else if (const auto* dt = node.as_date_time()) {
            s.kind = TomlSetting::Kind::DateTime;
            s.text = formatted(*dt);
        } else if (const auto* a = node.as_array()) {
            s.kind = TomlSetting::Kind::Array;
            s.text = formatted(*a);
        }
        out[name] = std::move(s);
    }
}

} // namespace

const TomlSetting* TomlSettings::find(const std::string& name) const
{
    const auto it = values.find(name);
    return it == values.end() ? nullptr : &it->second;
}

TomlSettings ReadTomlSettings(const fs::path& root, const std::vector<std::string>& names)
{
    TomlSettings settings;
    for (const std::string& name : names) {
        const fs::path path = root / fs::path(name);
        if (!fs::is_regular_file(path)) {
            continue;
        }
        std::string raw;
        if (!readBytes(path, raw)) {
            throw ConfigError(name + ": cannot read it");
        }
        toml::table doc;
        try {
            doc = toml::parse(raw, name);
        } catch (const toml::parse_error& e) {
            throw ConfigError(name + ": line " + std::to_string(e.source().begin.line) + ", column " +
                              std::to_string(e.source().begin.column) + ": " + std::string(e.description()));
        }
        settings.files.push_back(name);
        flatten(doc, "", name, settings.values);
    }
    return settings;
}

TomlSettings ReadReoservSettings(const fs::path& root)
{
    return ReadTomlSettings(root, {"config/Config.toml", "config/Config.local.toml"});
}

} // namespace verity::tools
