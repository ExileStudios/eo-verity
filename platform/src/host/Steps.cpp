#include "Steps.h"

#include "KeyMap.h"

#include <SDL3/SDL_scancode.h>

#include <cstddef>
#include <map>
#include <stdexcept>
#include <string_view>

namespace verity::host {

namespace {

constexpr std::uint64_t kPressMs = 40;   // a key or button held down
constexpr std::uint64_t kBetweenMs = 40; // after its release, before the next one
constexpr std::uint64_t kMoveMs = 60;    // the pointer resting on its target before a click

// A character on a US keyboard: its key, and whether shift is held for it.
struct Typed {
    SDL_Scancode scancode = SDL_SCANCODE_UNKNOWN;
    bool shift = false;
};

Typed TypedOf(char c)
{
    if (c >= 'a' && c <= 'z')
        return {static_cast<SDL_Scancode>(SDL_SCANCODE_A + (c - 'a')), false};
    if (c >= 'A' && c <= 'Z')
        return {static_cast<SDL_Scancode>(SDL_SCANCODE_A + (c - 'A')), true};
    if (c >= '1' && c <= '9')
        return {static_cast<SDL_Scancode>(SDL_SCANCODE_1 + (c - '1')), false};
    if (c == '0')
        return {SDL_SCANCODE_0, false};
    static const std::map<char, Typed> kSymbols = {
        {' ', {SDL_SCANCODE_SPACE, false}},
        {'-', {SDL_SCANCODE_MINUS, false}},
        {'_', {SDL_SCANCODE_MINUS, true}},
        {'=', {SDL_SCANCODE_EQUALS, false}},
        {'+', {SDL_SCANCODE_EQUALS, true}},
        {'[', {SDL_SCANCODE_LEFTBRACKET, false}},
        {']', {SDL_SCANCODE_RIGHTBRACKET, false}},
        {';', {SDL_SCANCODE_SEMICOLON, false}},
        {':', {SDL_SCANCODE_SEMICOLON, true}},
        {'\'', {SDL_SCANCODE_APOSTROPHE, false}},
        {',', {SDL_SCANCODE_COMMA, false}},
        {'.', {SDL_SCANCODE_PERIOD, false}},
        {'/', {SDL_SCANCODE_SLASH, false}},
        {'?', {SDL_SCANCODE_SLASH, true}},
        {'!', {SDL_SCANCODE_1, true}},
        {'@', {SDL_SCANCODE_2, true}},
        {'#', {SDL_SCANCODE_3, true}},
        {'$', {SDL_SCANCODE_4, true}},
        {'%', {SDL_SCANCODE_5, true}},
        {'&', {SDL_SCANCODE_7, true}},
        {'*', {SDL_SCANCODE_8, true}},
        {'(', {SDL_SCANCODE_9, true}},
        {')', {SDL_SCANCODE_0, true}},
    };
    const auto found = kSymbols.find(c);
    return found == kSymbols.end() ? Typed{} : found->second;
}

SDL_Scancode NamedKey(std::string_view name)
{
    static const std::map<std::string_view, SDL_Scancode> kNames = {
        {"Tab", SDL_SCANCODE_TAB},
        {"Enter", SDL_SCANCODE_RETURN},
        {"Escape", SDL_SCANCODE_ESCAPE},
        {"Space", SDL_SCANCODE_SPACE},
        {"Backspace", SDL_SCANCODE_BACKSPACE},
        {"Up", SDL_SCANCODE_UP},
        {"Down", SDL_SCANCODE_DOWN},
        {"Left", SDL_SCANCODE_LEFT},
        {"Right", SDL_SCANCODE_RIGHT},
        {"F1", SDL_SCANCODE_F1},
        {"F2", SDL_SCANCODE_F2},
        {"F3", SDL_SCANCODE_F3},
        {"F4", SDL_SCANCODE_F4},
        {"F5", SDL_SCANCODE_F5},
        {"F6", SDL_SCANCODE_F6},
        {"F7", SDL_SCANCODE_F7},
        {"F8", SDL_SCANCODE_F8},
        {"F9", SDL_SCANCODE_F9},
        {"F10", SDL_SCANCODE_F10},
        {"F11", SDL_SCANCODE_F11},
        {"F12", SDL_SCANCODE_F12},
    };
    const auto found = kNames.find(name);
    if (found != kNames.end())
        return found->second;
    if (name.size() == 1)
        return TypedOf(name[0]).scancode;
    return SDL_SCANCODE_UNKNOWN;
}

class Script {
public:
    void Key(SDL_Scancode scancode, bool down, unsigned shift)
    {
        Event event;
        event.type = down ? EventType::kKeyDown : EventType::kKeyUp;
        event.virtual_key = VirtualKeyFromScancode(scancode);
        event.scan_code = DikFromScancode(scancode);
        event.shift = shift;
        Add(event);
    }

    void Press(SDL_Scancode scancode, bool shift)
    {
        const unsigned held = shift ? kShiftShift : 0;
        if (shift) {
            Key(SDL_SCANCODE_LSHIFT, true, held);
            at_ += kBetweenMs;
        }
        Key(scancode, true, held);
        at_ += kPressMs;
        Key(scancode, false, held);
        at_ += kBetweenMs;
        if (shift) {
            Key(SDL_SCANCODE_LSHIFT, false, 0);
            at_ += kBetweenMs;
        }
    }

    void Click(int x, int y)
    {
        Event event;
        event.x = x;
        event.y = y;
        event.type = EventType::kMouseMove;
        Add(event);
        at_ += kMoveMs;
        event.type = EventType::kMouseDown;
        event.shift = kShiftLeft;
        Add(event);
        at_ += kPressMs;
        event.type = EventType::kMouseUp;
        event.shift = 0;
        Add(event);
        at_ += kBetweenMs;
    }

    void Close()
    {
        Event event;
        event.type = EventType::kCloseRequested;
        Add(event);
    }

    void Shot(const std::string& name)
    {
        ScriptedInput input;
        input.at_ms = at_;
        input.kind = ScriptedInput::Kind::kShot;
        input.shot = name + ".bmp";
        inputs_.push_back(std::move(input));
    }

    void Wait(std::uint64_t ms) { at_ += ms; }

    std::vector<ScriptedInput> Take() { return std::move(inputs_); }

private:
    void Add(const Event& event)
    {
        ScriptedInput input;
        input.at_ms = at_;
        input.event = event;
        inputs_.push_back(std::move(input));
    }

    std::uint64_t at_ = 0;
    std::vector<ScriptedInput> inputs_;
};

std::string_view Trimmed(std::string_view text)
{
    while (!text.empty() && (text.back() == '\r' || text.back() == ' ' || text.back() == '\t'))
        text.remove_suffix(1);
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);
    return text;
}

int Number(std::string_view text, const std::string& line)
{
    if (text.empty() || text.size() > 9)
        throw std::runtime_error("VERITY_STEPS: not a number in: " + line);
    int value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9')
            throw std::runtime_error("VERITY_STEPS: not a number in: " + line);
        value = value * 10 + (c - '0');
    }
    return value;
}

bool IsShotName(std::string_view name)
{
    if (name.empty())
        return false;
    for (const char c : name) {
        const bool ok =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok)
            return false;
    }
    return true;
}

} // namespace

std::vector<ScriptedInput> ParseSteps(const std::string& text)
{
    Script script;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string_view step = Trimmed(std::string_view(text).substr(start, end - start));
        start = end + 1;
        if (step.empty() || step.front() == '#')
            continue;
        const std::string line(step);
        if (step == "close") {
            script.Close();
            continue;
        }
        const std::size_t colon = step.find(':');
        if (colon == std::string_view::npos)
            throw std::runtime_error("VERITY_STEPS: not a step: " + line);
        const std::string_view verb = step.substr(0, colon);
        const std::string_view argument = step.substr(colon + 1);
        if (verb == "click") {
            const std::size_t comma = argument.find(',');
            if (comma == std::string_view::npos)
                throw std::runtime_error("VERITY_STEPS: click needs X,Y: " + line);
            script.Click(Number(argument.substr(0, comma), line), Number(argument.substr(comma + 1), line));
        } else if (verb == "type") {
            for (const char c : argument) {
                const Typed typed = TypedOf(c);
                if (typed.scancode == SDL_SCANCODE_UNKNOWN)
                    throw std::runtime_error("VERITY_STEPS: a character no key types: " + line);
                script.Press(typed.scancode, typed.shift);
            }
        } else if (verb == "key") {
            const SDL_Scancode scancode = NamedKey(argument);
            if (scancode == SDL_SCANCODE_UNKNOWN)
                throw std::runtime_error("VERITY_STEPS: an unknown key: " + line);
            script.Press(scancode, argument.size() == 1 && TypedOf(argument[0]).shift);
        } else if (verb == "wait") {
            script.Wait(static_cast<std::uint64_t>(Number(argument, line)));
        } else if (verb == "shot") {
            if (!IsShotName(argument))
                throw std::runtime_error("VERITY_STEPS: a shot is named with letters, digits, - and _: " + line);
            script.Shot(std::string(argument));
        }
        // Any other step (packet:, the browser's waits on the traffic) has nothing to play natively.
    }
    return script.Take();
}

} // namespace verity::host
