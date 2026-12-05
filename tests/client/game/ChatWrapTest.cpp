// The chat's system tab with `fixes.systemTabWrap` (docs/client/ADAPTATIONS.md A042; client/adapt/ChatWrap.h), on the
// game units of both trees (client_game_tests and client_game_tests_0329k): ChatController::AddSystemMessage itself,
// measuring on an offscreen surface with a test face for MS Sans Serif 8 (every character 6 pixels wide), as the
// game's wrappers measure. Off, a long line is one line, as in the original; on, it wraps as the local tab wraps it,
// the view follows or stays as the original's does, and the tab keeps its cap.
// With the same face, the wrap buffers (A011 and A015, both trees): a server line that wraps to six lines in each chat
// tab, and a news item and a help text that wrap to thirteen, every line shown and none written past its buffer. With
// 0.3.29K's buffers one short, on the native sanitizer build (`verity-clientdev build native --sanitize`) the four
// chat tabs showed no line (the write past the array faulted inside the wrapper's catch) and the news wrapper stopped
// the program with a runtime error.
#include <vcl.h>

#include "ChatWrap.h"
#include "Ctrl_chat.h"
#include "Ctrl_help.h"
#include "Ctrl_news.h"
#include "Filelogger.h"
#include "Fixes.h"
#include "Packetcontrols.h"
#include "Tmainform.h"
#if defined(VERITY_GAME_0329K)
#include "Fonts.h"
#else
#include "Packetproces.h" // 0.0.28's chat colours (0.3.29K's are in Ctrl_chat.h)
#endif

#include <verity/host/Host.h>
#include <verity/text/FontLibrary.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <new>
#include <sstream>
#include <string>
#include <vector>

namespace {

// The 0.0.28 tree keeps its caps in Ctrl_chat.cpp, 0.3.29K in Ctrl_chat.h; both are 100 for the system tab.
constexpr int kSystemCap = 100;
constexpr int kGlyphWidth = 6;
constexpr int kSystemTab = 5;
constexpr int kShown = 7;

// The admin's server stats, as the server sends them (the original GameServer's text, its Packets.cpp): 98
// characters, 588 pixels in the test face, past the 420 the wrappers allow.
const char* const kStats =
    "Server stats requested by exilestudio [202 conn] [202 players] [215.8 Mb b/w out] [37.1 Mb b/w in]";

template <class T> T* Zeroed()
{
    void* raw = ::operator new(sizeof(T));
    std::memset(raw, 0, sizeof(T));
    return static_cast<T*>(raw);
}

class StillHost final : public verity::host::Host {
public:
    std::uint64_t NowMs() override { return 1000; }
    void Sleep(std::uint32_t) override {}
    std::vector<verity::host::Event> PollEvents() override { return {}; }
    void Present(const verity::gfx::PixelBuffer&, const verity::gfx::Rect&) override {}
    std::string ClipboardText() override { return ""; }
    void ShowMessage(const std::string&, const std::string&) override {}
};

// MS Sans Serif at 8 points, not bold, every character kGlyphWidth wide: the face the wrappers measure with.
void AddTestFace()
{
    verity::text::FaceMetrics metrics;
    metrics.height = 13;
    metrics.ascent = 11;
    std::vector<verity::text::Glyph> glyphs(256);
    for (verity::text::Glyph& glyph : glyphs) {
        glyph.advance = kGlyphWidth;
        glyph.height = metrics.height;
    }
    verity::text::FontLibrary::Instance().Add("MS Sans Serif", 8, false,
                                              std::make_unique<verity::text::FontFace>(metrics, std::move(glyphs)));
}

int Width(const AnsiString& text)
{
    return text.Length() * kGlyphWidth;
}

// The main form with what the chat reaches: the offscreen surface the wrappers measure on, the tree's measuring
// object, the chat log (a file of the test's own) and the client (Capitalize, for the local tab).
struct ChatScope {
    StillHost host;
    TDx_Draw draw;
    TDDSurfaceDesc desc;
    TDDSCaps caps;
    TDx_DrawSurface surface;
    TMainForm* form = nullptr;
    ChatController* chat = nullptr;
    std::string log_path;

    explicit ChatScope(bool wrap, const char* log_name = "chat-wrap-test.log")
    {
        verity::host::SetCurrent(&host);
        AddTestFace();
        draw.Create(nullptr);
        desc.Flags = DDSD_WIDTH | DDSD_HEIGHT;
        desc.SCaps = &caps;
        caps.Caps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
        desc.Width = 640;
        desc.Height = 480;
        REQUIRE(surface.Create(&desc, &draw));
        void* raw = ::operator new(sizeof(TMainForm));
        std::memset(raw, 0, sizeof(TMainForm));
        form = new (raw) TMainForm(nullptr);
        MainForm = form;
        form->OffscreenSurface = &surface;
#if defined(VERITY_GAME_0329K)
        form->fonts = new Fonts(true);
#else
        form->draw_canvas = new TCanvas();
#endif
        log_path = std::string("./") + log_name;
        // Empty and there: 0.3.29K's log opens only a file that exists.
        std::ofstream(log_path, std::ios::binary | std::ios::trunc).close();
        form->chat_log = new FFileLog(true, log_path.c_str());
        form->net_client = Zeroed<Client>();
        chat = new ChatController();
        VeritySetFixForTest(VerityFix::SystemTabWrap, wrap);
    }
    ~ChatScope()
    {
        form->chat_log->Close();
        (std::remove)(log_path.c_str()); // parenthesised: the legacy prelude maps remove() on wasm
        VeritySetFixForTest(VerityFix::SystemTabWrap, false);
        verity::text::FontLibrary::Instance().Clear();
        MainForm = nullptr;
        verity::host::SetCurrent(nullptr);
    }
    ChatScope(const ChatScope&) = delete;
    ChatScope& operator=(const ChatScope&) = delete;

    std::string Log()
    {
        form->chat_log->Close();
        std::ifstream file(log_path, std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        return text.str();
    }

    void AddSystem(const AnsiString& text) { chat->AddSystemMessage(ChatIcon_Warning, CHAT_COLOR_SYSTEM, text, false); }

    std::vector<std::string> SystemLines() const
    {
        std::vector<std::string> lines;
        for (int i = 0; i < chat->system_lines->Count; i++)
            lines.emplace_back(chat->system_lines->Strings[i].c_str());
        return lines;
    }
};

int Count(const std::string& text, const std::string& part)
{
    int count = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1))
        count++;
    return count;
}

// A numbered line long enough to wrap to two lines in the test face (90 characters, 540 pixels).
AnsiString Numbered(int n)
{
    char text[128];
    std::snprintf(text, sizeof text,
                  "notice %04d: a server line long enough to wrap onto a second line of the system tab here", n);
    return AnsiString(text);
}

} // namespace

TEST_CASE("A042 systemTabWrap: off, the server stats line is one line, past the tab's width, as in the original")
{
    ChatScope scope(false);
    scope.AddSystem(kStats);
    REQUIRE(scope.chat->system_lines->Count == 1);
    CHECK(scope.SystemLines()[0] == kStats);
    CHECK(Width(kStats) > kVerityChatWrapWidth);
}

TEST_CASE("A042 systemTabWrap: on, the server stats line wraps within the tab's width; the log keeps it whole once")
{
    ChatScope scope(true);
    scope.AddSystem(kStats);
    const std::vector<std::string> lines = scope.SystemLines();
    REQUIRE(lines.size() == 2);
    std::string joined;
    for (const std::string& line : lines) {
        // Each line ends at a space: its text, without that space, is within the wrappers' 420 pixels.
        std::string shown = line;
        if (!shown.empty() && shown.back() == ' ')
            shown.pop_back();
        CHECK(Width(shown.c_str()) <= kVerityChatWrapWidth);
        joined += line;
    }
    CHECK(joined == kStats);
    // The icon on the first line only, as the other tabs' later lines; the colour on both.
    CHECK(scope.chat->system_icons->Strings[0] == IntToStr(ChatIcon_Warning));
    CHECK(scope.chat->system_icons->Strings[1] == IntToStr(ChatIcon_None));
    CHECK(scope.chat->system_colors->Strings[0] == IntToStr(CHAT_COLOR_SYSTEM));
    CHECK(scope.chat->system_colors->Strings[1] == IntToStr(CHAT_COLOR_SYSTEM));
    const std::string log = scope.Log();
    // One system line in the log, the whole text to its end (a text-mode file: "\r\n" on Windows).
    CHECK(Count(log, "[S] ") == 1);
    const std::string whole = std::string("[S] ") + kStats;
    const std::size_t at = log.find(whole);
    REQUIRE(at != std::string::npos);
    CHECK(log.find_first_of("\r\n", at) == at + whole.size());
}

TEST_CASE("A042 systemTabWrap: the system tab's lines are the local tab's wrapper's, with no sender to indent under")
{
    ChatScope scope(true);
    scope.chat->AddLocalMessage(ChatIcon_Warning, CHAT_COLOR_SYSTEM, "Server", kStats, false);
    REQUIRE(scope.chat->local_lines->Count == 2);
    AnsiString lines[kVerityChatWrapLines];
    const AnsiString local_text = AnsiString("Server  ") + kStats;
    const int name_width = Width("Server  ");
    REQUIRE(VerityWrapChatText(local_text, name_width, Width, lines) == 2);
    CHECK(lines[0] == scope.chat->local_lines->Strings[0]);
    CHECK(lines[1] == scope.chat->local_lines->Strings[1]);
    CHECK(scope.chat->local_indents->Strings[1] == IntToStr(name_width));
    // A run with no space ends where it reaches the width, with a hyphen when it is then past it, as the wrappers end
    // one; never more than six lines. At 8 pixels a character the run reaches 424 at 53 characters, and the line
    // takes the 54th.
    const auto wide = [](const AnsiString& text) { return text.Length() * 8; };
    const AnsiString unbroken = AnsiString::StringOfChar('W', 600);
    CHECK(VerityWrapChatText(unbroken, 0, wide, lines) == kVerityChatWrapLines);
    CHECK(lines[0] == AnsiString::StringOfChar('W', 54) + "-");
    CHECK(lines[5] == AnsiString::StringOfChar('W', 54) + "-");
    // At 6 pixels the run reaches exactly 420 at 70 characters: not past the width, so no hyphen.
    VerityWrapChatText(unbroken, 0, Width, lines);
    CHECK(lines[0] == AnsiString::StringOfChar('W', 71));
    // A line within the width is one line, untouched.
    CHECK(VerityWrapChatText("short", 0, Width, lines) == 1);
    CHECK(lines[0] == "short");
}

TEST_CASE("A042 systemTabWrap: with auto scroll the view follows the wrapped lines to the newest")
{
    ChatScope scope(true);
    scope.chat->auto_scroll = true;
    for (int n = 0; n < 10; n++)
        scope.AddSystem(Numbered(n));
    REQUIRE(scope.chat->system_lines->Count == 20);
    CHECK(scope.chat->scroll_offsets[kSystemTab] == 20 - kShown);
    CHECK(scope.chat->scrollbar_positions[kSystemTab] == 50);
    // The bottom line in view is the last message's second line.
    const int bottom = scope.chat->scroll_offsets[kSystemTab] + kShown - 1;
    CHECK(bottom == scope.chat->system_lines->Count - 1);
    CHECK(std::string(scope.chat->system_lines->Strings[bottom - 1].c_str()).rfind("notice 0009", 0) == 0);
}

TEST_CASE("A042 systemTabWrap: scrolled up, the view stays on its lines while the oldest are dropped")
{
    ChatScope scope(true);
    scope.chat->auto_scroll = false;
    for (int n = 0; n < 60; n++)
        scope.AddSystem(Numbered(n));
    REQUIRE(scope.chat->system_lines->Count == kSystemCap + 1);
    // The player drags the bar up: the top line in view is 40 lines down the tab.
    scope.chat->scroll_offsets[kSystemTab] = 40;
    scope.chat->scrollbar_positions[kSystemTab] = 20;
    const std::string top = scope.chat->system_lines->Strings[40].c_str();
    for (int n = 60; n < 70; n++) {
        scope.AddSystem(Numbered(n));
        REQUIRE(scope.chat->scroll_offsets[kSystemTab] >= 0);
        CHECK(std::string(scope.chat->system_lines->Strings[scope.chat->scroll_offsets[kSystemTab]].c_str()) == top);
    }
    CHECK(scope.chat->scrollbar_positions[kSystemTab] == 20);
    // Once the lines in view are dropped the view is at the top, and the bar with it.
    for (int n = 70; n < 100; n++)
        scope.AddSystem(Numbered(n));
    CHECK(scope.chat->scroll_offsets[kSystemTab] == 0);
    CHECK(scope.chat->scrollbar_positions[kSystemTab] == 0);
}

TEST_CASE("A042 systemTabWrap: the tab keeps its cap: no more lines than after the original's one-line add")
{
    ChatScope scope(true);
    scope.chat->auto_scroll = true;
    for (int n = 0; n < 200; n++) {
        scope.AddSystem(Numbered(n));
        REQUIRE(scope.chat->system_lines->Count <= kSystemCap + 1);
        REQUIRE(scope.chat->system_colors->Count == scope.chat->system_lines->Count);
        REQUIRE(scope.chat->system_icons->Count == scope.chat->system_lines->Count);
    }
    CHECK(scope.chat->system_lines->Count >= kSystemCap);
    // The newest message is the last two lines, the first with the icon.
    const int last = scope.chat->system_lines->Count - 1;
    CHECK(std::string(scope.chat->system_lines->Strings[last - 1].c_str()).rfind("notice 0199", 0) == 0);
    CHECK(scope.chat->system_icons->Strings[last - 1] == IntToStr(ChatIcon_Warning));
    CHECK(scope.chat->system_icons->Strings[last] == IntToStr(ChatIcon_None));
    CHECK(scope.chat->scroll_offsets[kSystemTab] == scope.chat->system_lines->Count - kShown);
    // One-line messages keep the original's count: 101 after each add.
    for (int n = 0; n < 5; n++)
        scope.AddSystem("short");
    CHECK(scope.chat->system_lines->Count == kSystemCap + 1);
}

namespace {

// A server line too long for six lines of the chat tabs (as an admin's announcement can be): 500 characters of one
// word, which no tab has room for in six lines.
const AnsiString kLongServerLine = AnsiString::StringOfChar('W', 500);

// The lines a tab must show: the wrappers' first six lines of "Server  " + the line, the later ones narrower by the
// sender's width.
std::vector<std::string> SixLines()
{
    AnsiString lines[kVerityChatWrapLines];
    const int count = VerityWrapChatText(AnsiString("Server  ") + kLongServerLine, Width("Server  "), Width, lines);
    REQUIRE(count == kVerityChatWrapLines);
    std::vector<std::string> out;
    for (int i = 0; i < count; i++)
        out.emplace_back(lines[i].c_str());
    return out;
}

std::vector<std::string> Strings(TStringList* list)
{
    std::vector<std::string> out;
    for (int i = 0; i < list->Count; i++)
        out.emplace_back(list->Strings[i].c_str());
    return out;
}

// The text the news and help wrappers split into their thirteen lines and more: 1000 characters of one word.
const AnsiString kLongText = AnsiString::StringOfChar('W', 1000);

} // namespace

TEST_CASE("A011: a server line that wraps to six lines shows them all in the local, global, group and private tabs")
{
    ChatScope scope(false);
    const std::vector<std::string> expected = SixLines();
    scope.chat->AddLocalMessage(ChatIcon_Warning, CHAT_COLOR_SYSTEM, "Server", kLongServerLine, false);
    CHECK(Strings(scope.chat->local_lines) == expected);
    scope.chat->AddGlobalMessage(ChatIcon_Warning, CHAT_COLOR_SYSTEM, "Server", kLongServerLine, false, false);
    CHECK(Strings(scope.chat->global_lines) == expected);
    scope.chat->AddGroupMessage(ChatIcon_Warning, CHAT_COLOR_SYSTEM, "Server", kLongServerLine, false);
    CHECK(Strings(scope.chat->group_lines) == expected);
    scope.chat->AddPrivateMessage(0, CHAT_COLOR_SYSTEM, "Server", kLongServerLine, false);
#if defined(VERITY_GAME_0329K)
    CHECK(Strings(scope.chat->private_tab_lines[0]) == expected);
#else
    CHECK(Strings(scope.chat->private_lines[1]) == expected);
#endif
    // The later lines are set in under the sender, with no icon, as for any wrapped line.
    CHECK(scope.chat->local_icons->Strings[5] == IntToStr(ChatIcon_None));
    CHECK(scope.chat->local_indents->Strings[5] == IntToStr(Width("Server  ")));
}

TEST_CASE("A015: a news item and a help text that wrap to thirteen lines show them all")
{
    ChatScope scope(false);
    // Each line of 71 characters: the run reaches the 420 px width at 70, and the line takes the 71st.
    const std::string line(71, 'W');
    NewslistController news;
    news.AddNewsItem(kLongText);
    REQUIRE(news.lines->Count == 13);
    for (int i = 0; i < 13; i++)
        CHECK(std::string(news.lines->Strings[i].c_str()) == line);
    HelpController help;
    help.AddText(kLongText, "", 0, 0);
    REQUIRE(help.lines->Count == 13);
    for (int i = 0; i < 13; i++)
        CHECK(std::string(help.lines->Strings[i].c_str()) == line);
}
