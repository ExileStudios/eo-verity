#include "Dfm.h"

#include "Latin1.h"

#include "verity/tools/Text.h"

#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <set>

namespace verity::clientdev::dfm {

using namespace std::string_view_literals;

namespace {

// Properties that only described the designer (icon positions of non-visual components, the designer's font metrics
// and scaling), or that the VCL read once and that have no run-time effect on this form.
const std::set<std::string, std::less<>>& DesignOnly()
{
    static const std::set<std::string, std::less<>> designOnly = {
        "Left",           // a non-visual component's icon position in the designer; the form's own Left/Top are
        "Top",            // overridden by Position = poScreenCenter before the form is shown
        "OldCreateOrder", // the order is fixed by Forms::TApplication::CreateForm (docs/client/SEMANTICS.md #20)
        "Scaled",
        "PixelsPerInch",
        "TextHeight",
        "Font.Charset",
        "Font.Height", // designer font metrics; Font.Name and the default size stand (MS Sans Serif 8 = height -11)
    };
    return designOnly;
}

// How a property's value is written.
enum class Kind : std::uint8_t { Int, Bool, Enum, String, Set, Flags, Component };

struct Rule {
    Kind kind;
    std::string_view argument; // a set's type, a flags property's member
};

// The form's properties emitted as assignments. The 0.3 forms (client/game-0.3.29k) keep the window's outer size and
// its placement instead of the client size.
const std::map<std::string, Rule, std::less<>>& FormProperties()
{
    static const std::map<std::string, Rule, std::less<>> formProperties = {
        {"BorderStyle", {Kind::Enum, {}}}, {"Caption", {Kind::String, {}}},
        {"ClientHeight", {Kind::Int, {}}}, {"ClientWidth", {Kind::Int, {}}},
        {"Color", {Kind::Enum, {}}},       {"Font.Color", {Kind::Enum, {}}},
        {"Font.Name", {Kind::String, {}}}, {"Font.Style", {Kind::Set, "TFontStyles"}},
        {"FormStyle", {Kind::Enum, {}}},   {"Width", {Kind::Int, {}}},
        {"Height", {Kind::Int, {}}},       {"Position", {Kind::Enum, {}}},
    };
    return formProperties;
}

// The components' properties emitted as assignments. A TDx set property (Flags_, Caps_) holds the lower-case names of
// DirectX flag constants, a trailing underscore marking a name that clashed with another; its value is their OR.
const std::map<std::string, Rule, std::less<>>& ComponentProperties()
{
    static const std::map<std::string, Rule, std::less<>> componentProperties = {
        {"Active", {Kind::Bool, {}}},     {"ClientType", {Kind::Enum, {}}}, {"Enabled", {Kind::Bool, {}}},
        {"Interval", {Kind::Int, {}}},    {"Port", {Kind::Int, {}}},        {"Flags_", {Kind::Flags, "Flags"}},
        {"Caps_", {Kind::Flags, "Caps"}}, {"SCaps", {Kind::Component, {}}},
    };
    return componentProperties;
}

bool IsIdentifier(std::string_view text)
{
    const char first = text.empty() ? '0' : text.front();
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') || first == '_')) {
        return false;
    }
    return WordEnd(text, 0) == text.size();
}

bool IsInteger(std::string_view text)
{
    if (!text.empty() && text.front() == '-') {
        text.remove_prefix(1);
    }
    if (text.empty()) {
        return false;
    }
    for (const char c : text) {
        if (!IsDigitChar(c)) {
            return false;
        }
    }
    return true;
}

bool StartsWith(std::string_view text, std::string_view head)
{
    return text.substr(0, head.size()) == head;
}

// "object <name> : <class>", blanks around the colon optional.
std::optional<std::pair<std::string, std::string>> ObjectLine(std::string_view line)
{
    if (!StartsWith(line, "object")) {
        return std::nullopt;
    }
    std::size_t at = BlankEnd(line, 6);
    if (at == 6) {
        return std::nullopt;
    }
    const std::size_t nameEnd = WordEnd(line, at);
    if (nameEnd == at) {
        return std::nullopt;
    }
    std::string name(line.substr(at, nameEnd - at));
    at = BlankEnd(line, nameEnd);
    if (at >= line.size() || line[at] != ':') {
        return std::nullopt;
    }
    at = BlankEnd(line, at + 1);
    const std::size_t classEnd = WordEnd(line, at);
    if (classEnd == at || classEnd != line.size()) {
        return std::nullopt;
    }
    return std::make_pair(std::move(name), std::string(line.substr(at, classEnd - at)));
}

// "<name> = <value>": the name word characters and dots, the value what follows the blanks after '='.
std::optional<std::pair<std::string, std::string>> PropertyLine(std::string_view line)
{
    std::size_t end = 0;
    while (end < line.size() && (IsWordChar(line[end]) || line[end] == '.')) {
        ++end;
    }
    if (end == 0) {
        return std::nullopt;
    }
    std::size_t at = BlankEnd(line, end);
    if (at >= line.size() || line[at] != '=') {
        return std::nullopt;
    }
    at = BlankEnd(line, at + 1);
    if (at >= line.size()) {
        return std::nullopt;
    }
    return std::make_pair(std::string(line.substr(0, end)), std::string(line.substr(at)));
}

std::string CppString(const std::string& value)
{
    if (value.empty() || value.front() != '\'' || value.back() != '\'') {
        throw DfmError("not a string: " + value);
    }
    std::string inner;
    const std::string_view quoted = std::string_view(value).substr(1, value.size() >= 2 ? value.size() - 2 : 0);
    for (std::size_t i = 0; i < quoted.size(); ++i) {
        inner += quoted[i];
        if (quoted[i] == '\'' && i + 1 < quoted.size() && quoted[i + 1] == '\'') {
            ++i;
        }
    }
    for (const char ch : inner) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c > 0x7E || c == '\\' || c == '"') {
            throw DfmError("string needs escaping this generator does not do: " + value);
        }
    }
    return "\"" + inner + "\"";
}

std::vector<std::string> SetElements(const std::string& value)
{
    if (value.empty() || value.front() != '[' || value.back() != ']') {
        throw DfmError("not a set: " + value);
    }
    const std::string_view inner = StripBlank(std::string_view(value).substr(1, value.size() - 2));
    std::vector<std::string> elements;
    if (inner.empty()) {
        return elements;
    }
    std::size_t from = 0;
    while (true) {
        const std::size_t comma = inner.find(',', from);
        elements.emplace_back(
            StripBlank(inner.substr(from, comma == std::string_view::npos ? inner.npos : comma - from)));
        if (comma == std::string_view::npos) {
            return elements;
        }
        from = comma + 1;
    }
}

// The C++ value, and for a flags property the member assigned instead of the property.
std::pair<std::string, std::string> ValueCode(const Rule& rule, const std::string& value,
                                              const std::set<std::string, std::less<>>& names)
{
    switch (rule.kind) {
    case Kind::Int:
        if (!IsInteger(value)) {
            throw DfmError("not an integer: " + value);
        }
        return {value, {}};
    case Kind::Bool:
        if (value != "True" && value != "False") {
            throw DfmError("not a boolean: " + value);
        }
        return {value == "True" ? "true" : "false", {}};
    case Kind::Enum:
        if (!IsIdentifier(value)) {
            throw DfmError("not an identifier: " + value);
        }
        return {value, {}};
    case Kind::String:
        return {CppString(value), {}};
    case Kind::Set: {
        std::string code = std::string(rule.argument) + "()";
        for (const std::string& element : SetElements(value)) {
            code += " << " + element;
        }
        return {code, {}};
    }
    case Kind::Flags: {
        std::string code;
        for (std::string element : SetElements(value)) {
            while (!element.empty() && element.back() == '_') {
                element.pop_back();
            }
            code += (code.empty() ? "" : " | ") + tools::Upper(element);
        }
        return {code.empty() ? "0" : code, std::string(rule.argument)};
    }
    case Kind::Component:
        if (!names.contains(value)) {
            throw DfmError("reference to an unknown component: " + value);
        }
        return {"form." + value, {}};
    }
    throw DfmError("unknown kind");
}

// The binary .dfm's reader: the bytes, and where it is.
class Reader {
public:
    explicit Reader(std::string_view data) : data_(data) {}

    std::size_t at() const { return at_; }
    void skip(std::size_t count)
    {
        need(count);
        at_ += count;
    }
    unsigned char peek() const
    {
        if (at_ >= data_.size()) {
            throw DfmError("the binary .dfm ends early");
        }
        return static_cast<unsigned char>(data_[at_]);
    }
    unsigned char byte()
    {
        const unsigned char b = peek();
        ++at_;
        return b;
    }
    std::string bytes(std::size_t count)
    {
        need(count);
        std::string out(data_.substr(at_, count));
        at_ += count;
        return out;
    }
    std::string shortString() { return bytes(byte()); }
    std::uint64_t unsignedNumber(std::size_t size)
    {
        need(size);
        std::uint64_t value = 0;
        for (std::size_t i = size; i-- > 0;) {
            value = value << 8U | static_cast<unsigned char>(data_[at_ + i]);
        }
        at_ += size;
        return value;
    }
    std::int64_t signedNumber(std::size_t size)
    {
        const std::uint64_t value = unsignedNumber(size);
        const unsigned bits = static_cast<unsigned>(size * 8);
        if (bits < 64 && (value >> (bits - 1)) != 0) {
            return static_cast<std::int64_t>(value) - static_cast<std::int64_t>(std::uint64_t{1} << bits);
        }
        return static_cast<std::int64_t>(value);
    }

private:
    void need(std::size_t count) const
    {
        if (count > data_.size() - at_) {
            throw DfmError("the binary .dfm ends early");
        }
    }

    std::string_view data_;
    std::size_t at_ = 0;
};

std::string Value(Reader& in)
{
    const unsigned char kind = in.byte();
    switch (kind) {
    case kInt8:
        return std::to_string(in.signedNumber(1));
    case kInt16:
        return std::to_string(in.signedNumber(2));
    case kInt32:
        return std::to_string(in.signedNumber(4));
    case kInt64:
        return std::to_string(in.signedNumber(8));
    case kString:
        return TextString(in.shortString());
    case kLString:
        return TextString(in.bytes(static_cast<std::size_t>(in.unsignedNumber(4))));
    case kIdent:
        return in.shortString();
    case kFalse:
        return "False";
    case kTrue:
        return "True";
    case kNil:
        return "nil";
    case kSet: {
        std::string names;
        for (std::string name = in.shortString(); !name.empty(); name = in.shortString()) {
            names += (names.empty() ? "" : ", ") + name;
        }
        return "[" + names + "]";
    }
    case kBinary: {
        static const char digits[] = "0123456789ABCDEF";
        std::string hex = "{";
        for (const char ch : in.bytes(static_cast<std::size_t>(in.unsignedNumber(4)))) {
            const auto c = static_cast<unsigned char>(ch);
            hex += digits[c >> 4U];
            hex += digits[c & 0x0FU];
        }
        return hex + "}";
    }
    case kList: {
        std::string items;
        while (in.peek() != kNull) {
            items += (items.empty() ? "" : " ") + Value(in);
        }
        in.skip(1);
        return "(" + items + ")";
    }
    default:
        throw DfmError("value type " + std::to_string(kind) + " at byte " + std::to_string(in.at() - 1) +
                       " is not supported");
    }
}

void ReadObject(Reader& in, std::size_t indent, std::string& text)
{
    if ((in.peek() & 0xF0U) == 0xF0U) {
        const unsigned char flags = in.byte();
        if ((flags & 2U) != 0) { // ffChildPos
            Value(in);
        }
        if (flags != 0xF0) {
            char shown[8];
            std::snprintf(shown, sizeof shown, "%#x", flags);
            throw DfmError(std::string("object flags ") + shown + " (inherited or inline) are not supported");
        }
    }
    const std::string className = in.shortString();
    const std::string name = in.shortString();
    const std::string pad(2 * indent, ' ');
    text += pad + "object " + name + ": " + className + "\n";
    for (std::string property = in.shortString(); !property.empty(); property = in.shortString()) {
        text.append(pad).append("  ").append(property).append(" = ").append(Value(in)).append("\n");
    }
    while (in.peek() != 0) {
        ReadObject(in, indent + 1, text);
    }
    in.skip(1);
    text += pad + "end\n";
}

} // namespace

Object Parse(std::string_view text)
{
    const std::string unix = [&] {
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
                continue;
            }
            out += text[i];
        }
        return out;
    }();
    std::optional<Object> root;
    std::vector<Object*> stack;
    std::size_t number = 0;
    std::size_t from = 0;
    while (from <= unix.size()) {
        const std::size_t end = std::min(unix.find('\n', from), unix.size());
        const std::string_view line = StripBlank(std::string_view(unix).substr(from, end - from));
        from = end + 1;
        if (line.empty()) {
            continue;
        }
        ++number;
        if (auto object = ObjectLine(line)) {
            Object made{std::move(object->first), std::move(object->second), {}, {}};
            if (!stack.empty()) {
                stack.back()->children.push_back(std::move(made));
                stack.push_back(&stack.back()->children.back());
            } else if (!root) {
                root = std::move(made);
                stack.push_back(&*root);
            } else {
                throw DfmError("line " + std::to_string(number) + ": a second top-level object");
            }
            continue;
        }
        if (line == "end") {
            if (stack.empty()) {
                throw DfmError("line " + std::to_string(number) + ": 'end' without an object");
            }
            stack.pop_back();
            continue;
        }
        if (auto property = PropertyLine(line); property && !stack.empty()) {
            stack.back()->properties.push_back(std::move(*property));
            continue;
        }
        throw DfmError("line " + std::to_string(number) + ": cannot read '" + std::string(line) + "'");
    }
    if (!stack.empty() || !root) {
        throw DfmError("unbalanced object/end");
    }
    return std::move(*root);
}

std::string Generate(const Object& root, std::string_view header)
{
    std::set<std::string, std::less<>> names;
    for (const Object& child : root.children) {
        names.insert(child.name);
    }
    if (names.size() != root.children.size()) {
        throw DfmError("two components with the same name");
    }
    const std::string& form = root.className;
    std::string out;
    const auto emit = [&out](const std::string& line) { out += line + "\n"; };
    emit("// Generated by verity-clientdev dfm2cpp from " + form.substr(1) + ".dfm. Do not edit.");
    std::string code = Utf8(out) + "#include \"" + std::string(header) + "\"\n";
    out.clear();
    emit("");
    emit("#include <memory>");
    emit("#include <utility>");
    emit("");
    emit("namespace");
    emit("{");
    emit("// Connects an event to a method of the form, as the VCL's streaming system did by method name.");
    emit("template <class Form, class Method> auto Handler(Form &form, Method method)");
    emit("{");
    emit("    return [&form, method](auto &&...arguments) {");
    emit("        (form.*method)(std::forward<decltype(arguments)>(arguments)...);");
    emit("    };");
    emit("}");
    emit("} // namespace");
    emit("");
    emit("void CreateFormOf(Forms::TApplication &application, " + form + " **reference)");
    emit("{");
    emit("    // TApplication.CreateForm stored the reference before the constructor ran; the global names the form");
    emit("    // from here on, and the constructor body does not use it.");
    emit("    " + form + " &form = *new " + form + "(&application);");
    emit("    *reference = &form;");
    emit("");
    emit("    // The components, in the order of the .dfm, each owned by the form.");
    for (const Object& child : root.children) {
        if (!child.children.empty()) {
            throw DfmError(child.name + ": nested components are not supported");
        }
        emit("    form." + child.name + " = form.InsertComponent(std::make_unique<" + child.className + ">(&form));");
    }
    emit("");
    emit("    // The form's own properties.");
    std::vector<std::string> unknown;
    struct Event {
        std::string owner;
        std::string property;
        std::string method;
    };
    std::vector<Event> events;
    for (const auto& [property, value] : root.properties) {
        if (StartsWith(property, "On")) {
            events.push_back({{}, property, value});
            continue;
        }
        if (DesignOnly().contains(property)) {
            continue;
        }
        const auto rule = FormProperties().find(property);
        if (rule == FormProperties().end()) {
            unknown.push_back(root.name + "." + property);
            continue;
        }
        std::string target = property;
        for (std::size_t dot = target.find('.'); dot != std::string::npos; dot = target.find('.', dot)) {
            target.replace(dot, 1, "->");
        }
        emit("    form." + target + " = " + ValueCode(rule->second, value, names).first + ";");
    }
    emit("");
    emit("    // The components' properties; references between components resolve here, after all exist.");
    for (const Object& child : root.children) {
        for (const auto& [property, value] : child.properties) {
            if (StartsWith(property, "On")) {
                events.push_back({child.name, property, value});
                continue;
            }
            if (DesignOnly().contains(property)) {
                continue;
            }
            const auto rule = ComponentProperties().find(property);
            if (rule == ComponentProperties().end()) {
                unknown.push_back(child.name + "." + property);
                continue;
            }
            const auto [valueCode, member] = ValueCode(rule->second, value, names);
            emit("    form." + child.name + "->" + (member.empty() ? property : member) + " = " + valueCode + ";");
        }
    }
    if (!unknown.empty()) {
        std::string list;
        for (const std::string& name : unknown) {
            list += (list.empty() ? "" : ", ") + name;
        }
        throw DfmError("properties this generator does not know: " + list);
    }
    emit("");
    emit("    // The events, connected to the form's methods.");
    for (const Event& event : events) {
        if (!IsIdentifier(event.method)) {
            throw DfmError("not a method name: " + event.method);
        }
        const std::string receiver = event.owner.empty() ? "form." : "form." + event.owner + "->";
        std::string line = "    ";
        line.append(receiver).append(event.property).append(" = Handler(form, &").append(form).append("::");
        line.append(event.method).append(");");
        emit(line);
    }
    emit("");
    emit("    application.FormLoaded(&form);");
    emit("}");
    return code + Utf8(out);
}

std::string TextString(std::string_view value)
{
    std::string out;
    bool quoted = false;
    for (const char ch : value) {
        const auto c = static_cast<unsigned char>(ch);
        if (c >= 32 && c < 127) {
            if (!quoted) {
                out += '\'';
                quoted = true;
            }
            out += ch == '\'' ? "''" : std::string(1, ch);
        } else {
            if (quoted) {
                out += '\'';
                quoted = false;
            }
            out += "#" + std::to_string(c);
        }
    }
    if (quoted) {
        out += '\'';
    }
    return out.empty() ? "''" : out;
}

bool IsBinary(std::string_view bytes)
{
    return StartsWith(bytes, "\xff\x0a\x00"sv) || StartsWith(bytes, "TPF0");
}

std::string BinaryToText(std::string_view bytes)
{
    Reader in(bytes);
    if (StartsWith(bytes, "\xff\x0a\x00"sv)) {
        const std::size_t end = bytes.find('\0', 3);
        if (end == std::string_view::npos) {
            throw DfmError("the binary .dfm ends early");
        }
        in.skip(end + 1 + 2 + 4); // the resource name, its memory flags and its size
    }
    if (in.bytes(std::min<std::size_t>(4, bytes.size() - in.at())) != "TPF0") {
        throw DfmError("not a binary .dfm (no TPF0 signature)");
    }
    std::string text;
    ReadObject(in, 0, text);
    return text;
}

int Command(const std::vector<std::string>& args)
{
    if (args.size() != 3) {
        std::fputs("usage: verity-clientdev dfm2cpp <form.dfm> <form header> <output.cpp>\n", stderr);
        return 2;
    }
    const std::string& dfmPath = args[0];
    const std::string raw = tools::ReadFile(dfmPath);
    std::string code;
    try {
        code = Generate(Parse(IsBinary(raw) ? BinaryToText(raw) : raw), args[1]);
    } catch (const DfmError& error) {
        std::fprintf(stderr, "%s: %s\n", dfmPath.c_str(), error.what());
        return 1;
    }
    tools::WriteFile(args[2], code);
    return 0;
}

} // namespace verity::clientdev::dfm
