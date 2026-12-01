#include "Frame.h"

#include <algorithm>
#include <stdexcept>

namespace verity::branding {

namespace {

constexpr int kPad = 56;      // room for the window's shadow on every side
constexpr int kBar = 28 + 1;  // the terminal's title bar and its bottom border
constexpr int kLine = 16;     // the terminal's line height
constexpr int kTextX = 7 + 7; // the text's left and right padding
constexpr int kTextY = 5 + 8; // and its top and bottom
// Roboto Mono's advance, 1229 of 2048 units, at 13 px: the width of a column
constexpr long long kAdvance = 1229LL * 13;
constexpr long long kUnits = 2048;
constexpr int kToolbar = 40 + 40 + 1; // the browser's tab strip, its toolbar and the toolbar's bottom border

std::string Escape(std::string_view s)
{
    std::string out;
    for (const char c : s) {
        switch (c) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out += c;
        }
    }
    return out;
}

// The window, its shadow and its traffic lights (12 px, 8 px apart, 9 px in), as both chromes have them
constexpr const char* kBase = R"(
html{overflow:hidden}
html,body{margin:0;background:transparent}
#cap{display:inline-block;padding:56px}
.win{position:relative;border-radius:10px;overflow:hidden;
  box-shadow:0 0 0 .5px rgba(0,0,0,.55),0 22px 56px rgba(0,0,0,.42),0 6px 16px rgba(0,0,0,.22)}
.lights{position:absolute;left:9px;display:flex;gap:8px;z-index:2}
.lights i{display:block;width:12px;height:12px;border-radius:50%;box-sizing:border-box}
.lights .c{background:#FF5F57;border:.5px solid #E0443E}
.lights .m{background:#FEBC2E;border:.5px solid #DEA123}
.lights .z{background:#28C840;border:.5px solid #1AAB29}
)";

constexpr const char* kLights = R"(<div class="lights"><i class="c"></i><i class="m"></i><i class="z"></i></div>)";

// The program's 32 px icon as the page in work/ finds it; the client's is the favicon
std::string IconOf(const std::string& tool)
{
    if (tool == "client") {
        return "../favicon.svg";
    }
    const std::string program = ToolProgram(tool);
    return "../icons/" + program + "/" + program + "-32.svg";
}

// One of the browser's toolbar glyphs: a 24-unit line icon
std::string Glyph(std::string_view d, int size = 16, std::string_view stroke = "#474747")
{
    return "<svg width=\"" + std::to_string(size) + "\" height=\"" + std::to_string(size) +
           "\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"" + std::string(stroke) +
           "\" stroke-width=\"2\"\n  stroke-linecap=\"round\" stroke-linejoin=\"round\">" + std::string(d) + "</svg>";
}

// The length of the UTF-8 sequence that starts with `lead`
std::size_t SequenceLength(unsigned char lead)
{
    if (lead >= 0xF0) {
        return 4;
    }
    if (lead >= 0xE0) {
        return 3;
    }
    if (lead >= 0xC0) {
        return 2;
    }
    return 1;
}

} // namespace

std::string ToolProgram(const std::string& tool)
{
    for (const char* name : {"server", "dbtool", "worldtool", "assets", "client"}) {
        if (tool == name) {
            return std::string("verity-") + name;
        }
    }
    throw std::runtime_error("--tool must be server, dbtool, worldtool, assets or client, got '" + tool + "'");
}

std::vector<std::string> TerminalLines(std::string_view text, int cols)
{
    if (cols < 1) {
        throw std::runtime_error("--cols must be 1 or more");
    }
    if (!text.empty() && text.back() == '\n') {
        text.remove_suffix(1);
    }
    std::vector<std::string> lines(1);
    int column = 0;
    auto put = [&](std::string_view ch) {
        if (column == cols) {
            lines.emplace_back();
            column = 0;
        }
        lines.back() += ch;
        ++column;
    };
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == '\n') {
            lines.emplace_back();
            column = 0;
            ++i;
        } else if (c == '\t') {
            const int stop = (column / 8 + 1) * 8;
            while (column < stop && column < cols) {
                put(" ");
            }
            ++i;
        } else if (c < 0x20 || c == 0x7F) {
            ++i; // \r, and the control characters a terminal does not show
        } else {
            const std::size_t n = std::min(SequenceLength(c), text.size() - i);
            put(text.substr(i, n));
            i += n;
        }
    }
    return lines;
}

FramePage MakeTerminalFrame(const FrameOptions& options, std::string_view transcript)
{
    const std::string tool = options.tool.empty() ? "server" : options.tool;
    const std::string title = options.title.empty() ? ToolProgram(tool) : options.title;
    std::vector<std::string> lines = TerminalLines(transcript, options.cols);
    // the cursor: a block after the prompt, on its own last line, or after the transcript's last character
    std::size_t cursorLine = lines.size() - 1;
    bool cursorWraps = false;
    if (!options.prompt.empty()) {
        std::vector<std::string> prompt = TerminalLines(options.prompt, options.cols);
        cursorWraps = TerminalLines(options.prompt + "x", options.cols).size() > prompt.size();
        for (auto& line : prompt) {
            lines.push_back(std::move(line));
        }
        cursorLine = lines.size() - 1;
    } else {
        cursorWraps = TerminalLines(lines.back() + "x", options.cols).size() > 1;
    }
    std::string body;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        body += (i == 0 ? "" : "\n") + Escape(lines[i]);
        if (i == cursorLine) {
            body += std::string(cursorWraps ? "\n" : "") + "<span class=\"cur\"> </span>";
        }
    }
    const long long shown = static_cast<long long>(lines.size()) + (cursorWraps ? 1 : 0);
    const long long rows = std::max<long long>(shown, options.rows);
    FramePage page;
    const long long textUnits = (2LL * kPad + kTextX) * kUnits + options.cols * kAdvance;
    page.width = (textUnits + kUnits - 1) / kUnits;
    page.height = 2LL * kPad + kBar + kTextY + rows * kLine;
    page.html = std::string(R"(<!doctype html><html><head><meta charset="utf-8">
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Inter:wght@400;600&display=block">
<style>)") + kBase +
                R"(.win{background:#1E1E1E;border:0}
.bar{height:28px;background:#383838;border-bottom:1px solid #0E0E0E;position:relative;display:flex;align-items:center;
  justify-content:center;font:600 13px/1 Inter,"Segoe UI",system-ui,sans-serif;color:#D8D8D8;letter-spacing:-.005em}
.bar .lights{top:8px}
.bar img{width:16px;height:16px;margin-right:5px;display:block}
.bar span{display:block}
pre{margin:0;padding:5px 7px 8px;font:400 13px/16px "Roboto Mono",Menlo,Consolas,monospace;color:#E6E6E6;
  width:)" + std::to_string(options.cols) +
                "ch;white-space:pre;min-height:" + std::to_string(rows * kLine) + R"(px}
.cur{background:#C7C7C7;color:#1E1E1E}
</style></head><body><div id="cap"><div class="win">
<div class="bar">)" +
                kLights + "<img src=\"" + IconOf(tool) + "\"><span>" + Escape(title) +
                R"(</span></div>
<pre>
)" + body + "</pre></div></div></body></html>";
    return page;
}

FramePage MakeImageFrame(const FrameOptions& options, PngSize shot, const std::string& imageUrl)
{
    const long long w = shot.width;
    const long long h = shot.height;
    const std::string size = "width:" + std::to_string(w) + "px;height:" + std::to_string(h) + "px";
    FramePage page;
    if (options.chrome == Chrome::None) {
        page.width = w;
        page.height = h;
        page.html = R"(<!doctype html><html><head><meta charset="utf-8"><style>html{overflow:hidden}
html,body{margin:0;background:transparent}
#cap{display:inline-block;line-height:0}img{display:block;)" +
                    size + R"(}</style></head>
<body><div id="cap"><img src=")" +
                    Escape(imageUrl) + R"("></div></body></html>)";
        return page;
    }
    if (options.chrome != Chrome::Browser) {
        throw std::runtime_error("a terminal frames a transcript, not an image");
    }
    const std::string tool = options.tool.empty() ? "client" : options.tool;
    const std::string tab = options.title.empty() ? "EO Verity" : options.title;
    page.width = w + 2LL * kPad;
    page.height = h + kToolbar + 2LL * kPad;
    page.html = std::string(R"(<!doctype html><html><head><meta charset="utf-8">
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Inter:wght@400;500&display=block">
<style>)") + kBase +
                ".win{width:" + std::to_string(w) +
                R"(px;background:#fff;font-family:Inter,"Segoe UI",system-ui,sans-serif}
.strip{height:40px;background:#DFE3E8;position:relative}
.strip .lights{top:14px}
.tab{position:absolute;left:78px;top:6px;height:34px;width:232px;background:#fff;border-radius:9px 9px 0 0;
  display:flex;align-items:center;padding:0 10px 0 12px;box-sizing:border-box;gap:8px}
.tab:before,.tab:after{content:"";position:absolute;bottom:0;width:8px;height:8px;background:transparent}
.tab:before{left:-8px;border-bottom-right-radius:8px;box-shadow:4px 4px 0 4px #fff}
.tab:after{right:-8px;border-bottom-left-radius:8px;box-shadow:-4px 4px 0 4px #fff}
.tab img{width:16px;height:16px}
.tab .t{flex:1;font-size:12px;color:#1F1F1F;white-space:nowrap;overflow:hidden}
.tab .x{width:16px;height:16px;display:flex;align-items:center;justify-content:center}
.plus{position:absolute;left:324px;top:12px;width:24px;height:24px;display:flex;align-items:center;
  justify-content:center}
.tool{height:40px;background:#fff;display:flex;align-items:center;padding:0 8px;gap:4px;border-bottom:1px solid #D5D9DE}
.btn{width:32px;height:32px;display:flex;align-items:center;justify-content:center}
.omni{flex:1;height:32px;margin:0 6px;border-radius:16px;background:#EEF1F5;display:flex;align-items:center;
  padding:0 12px 0 10px;gap:10px;font-size:14px;color:#1F1F1F}
.omni .u{flex:1}
.av{width:22px;height:22px;border-radius:50%;background:#6A7FB8;color:#fff;font-size:11px;display:flex;
  align-items:center;justify-content:center;font-weight:500}
.page{display:block;)" +
                size +
                R"(}
</style></head><body><div id="cap"><div class="win">
<div class="strip">)" +
                kLights + "\n <div class=\"tab\"><img src=\"" + IconOf(tool) + "\"><span class=\"t\">" + Escape(tab) +
                "</span>\n <span class=\"x\">" + Glyph("<path d=\"M7 7l10 10M17 7L7 17\"/>", 12) +
                "</span></div>\n <div class=\"plus\">" + Glyph("<path d=\"M12 6v12M6 12h12\"/>", 15) +
                "</div></div>\n<div class=\"tool\">\n <span class=\"btn\">" +
                Glyph("<path d=\"M19 12H5M11 6l-6 6 6 6\"/>") + "</span>\n <span class=\"btn\">" +
                Glyph("<path d=\"M5 12h14M13 6l6 6-6 6\"/>", 16, "#B5B5B5") + "</span>\n <span class=\"btn\">" +
                Glyph("<path d=\"M20 11a8 8 0 1 0-2.3 5.7M20 5v6h-6\"/>") + "</span>\n <div class=\"omni\">" +
                Glyph("<circle cx=\"12\" cy=\"12\" r=\"9\"/><path d=\"M12 11v5M12 8h.01\"/>", 15) +
                "<span class=\"u\">" + Escape(options.url) + "</span>\n " +
                Glyph("<path d=\"M12 4l2.5 5.2 5.5.8-4 3.9.9 5.6L12 16.9 7.1 19.5l.9-5.6-4-3.9 5.5-.8z\"/>", 15) +
                "</div>\n <span class=\"btn\"><span class=\"av\">E</span></span>\n <span class=\"btn\">" +
                Glyph("<circle cx=\"12\" cy=\"5\" r=\"1\"/><circle cx=\"12\" cy=\"12\" r=\"1\"/><circle cx=\"12\" "
                      "cy=\"19\" r=\"1\"/>") +
                "</span>\n</div>\n<img class=\"page\" src=\"" + Escape(imageUrl) + "\"></div></div></body></html>";
    return page;
}

} // namespace verity::branding
