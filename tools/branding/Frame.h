// The screenshot frame's pages (brand.md, "Screenshot frame"): each shot in the window a real desktop shows it in, on
// a transparent page, with no caption or wordmark. A terminal's text is laid out here, so its page has its size.
#pragma once

#include "Png.h"

#include <string>
#include <string_view>
#include <vector>

namespace verity::branding {

// terminal: a macOS-style Terminal window around a transcript; browser: a macOS-style Chrome window around a page's
// screenshot; none: the screenshot alone (a phone's, which has its own status bar)
enum class Chrome { Terminal, Browser, None };

struct FrameOptions {
    Chrome chrome = Chrome::Terminal;
    // server, dbtool, worldtool, assets or client: the window's icon; empty: server (terminal), client (browser)
    std::string tool;
    // the terminal's title, default the tool's program; the browser tab's, default EO Verity
    std::string title;
    std::string url = "localhost:8080"; // the browser's address bar
    int cols = 110;                     // the terminal's columns: a longer line wraps, as a terminal wraps it
    int rows = 0;                       // the terminal's least number of rows
    // the terminal's last line, the cursor after it; empty: the cursor ends the transcript
    std::string prompt;
};

struct FramePage {
    long long width = 0; // the page's size in CSS pixels, for the renderer's window (render at 2x for @2x)
    long long height = 0;
    std::string html;
};

// "server" -> verity-server and so on; throws std::runtime_error for a name not in the family (brand.md)
std::string ToolProgram(const std::string& tool);

// A transcript's lines as a `cols`-column terminal shows them: \r dropped, one final newline ignored, a tab to the
// next multiple of 8, other control characters not shown, and a line longer than `cols` characters (UTF-8 code
// points) wrapped onto the next.
std::vector<std::string> TerminalLines(std::string_view text, int cols);

// The page in work/ (its icons are ../icons/..., the branding folder's): the transcript in a terminal window
FramePage MakeTerminalFrame(const FrameOptions& options, std::string_view transcript);

// The page in work/: a `shot`-sized screenshot at `imageUrl` in a browser window (options.chrome Browser), or alone
// (None). The screenshot is never scaled, cropped or covered.
FramePage MakeImageFrame(const FrameOptions& options, PngSize shot, const std::string& imageUrl);

} // namespace verity::branding
