#include "Png.h"

#include "Number.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace verity::branding {

namespace {

std::uint32_t BigEndian32(std::string_view b, std::size_t at)
{
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        v = (v << 8) | static_cast<unsigned char>(b[at + i]);
    }
    return v;
}

std::string ReplaceAll(std::string s, std::string_view from, const std::string& to)
{
    for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) {
        s.replace(at, from.size(), to);
    }
    return s;
}

void Little(std::string& out, std::uint32_t v, int bytes)
{
    for (int i = 0; i < bytes; ++i) {
        out += static_cast<char>((v >> (8 * i)) & 0xFF);
    }
}

} // namespace

PngSize ReadPngSize(std::string_view bytes)
{
    constexpr std::string_view kSignature("\x89PNG\r\n\x1a\n", 8);
    if (bytes.size() < 24 || bytes.substr(0, 8) != kSignature || bytes.substr(12, 4) != "IHDR") {
        throw std::runtime_error("not a PNG");
    }
    return {BigEndian32(bytes, 16), BigEndian32(bytes, 20)};
}

std::string PackIco(std::vector<IcoImage> images)
{
    struct Entry {
        PngSize size;
        const std::string* png;
    };
    std::vector<Entry> entries;
    for (const IcoImage& image : images) {
        PngSize size;
        try {
            size = ReadPngSize(image.png);
        } catch (const std::runtime_error& e) {
            throw std::runtime_error(image.name + ": " + e.what());
        }
        if (size.width > 256 || size.height > 256) {
            throw std::runtime_error(image.name + ": " + std::to_string(size.width) + "x" +
                                     std::to_string(size.height) + " is larger than 256");
        }
        entries.push_back({size, &image.png});
    }
    if (entries.size() > 0xFFFF) {
        throw std::runtime_error("an .ico holds at most 65535 images");
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const Entry& a, const Entry& b) { return a.size.width < b.size.width; });
    std::string out;
    Little(out, 0, 2); // reserved
    Little(out, 1, 2); // an icon
    Little(out, static_cast<std::uint32_t>(entries.size()), 2);
    std::size_t offset = 6 + 16 * entries.size();
    for (const Entry& e : entries) {
        if (offset + e.png->size() > 0xFFFFFFFFu) {
            throw std::runtime_error("the images are too large for an .ico");
        }
        Little(out, e.size.width % 256, 1);
        Little(out, e.size.height % 256, 1);
        Little(out, 0, 1);  // no palette
        Little(out, 0, 1);  // reserved
        Little(out, 1, 2);  // planes
        Little(out, 32, 2); // bits per pixel
        Little(out, static_cast<std::uint32_t>(e.png->size()), 4);
        Little(out, static_cast<std::uint32_t>(offset), 4);
        offset += e.png->size();
    }
    for (const Entry& e : entries) {
        out += *e.png;
    }
    return out;
}

FramePage MakeFrame(PngSize shot, const std::string& imageUrl, const std::string& caption)
{
    const long long w = shot.width;
    const long long h = shot.height;
    const long long m = std::max(24LL, RoundHalfEven(static_cast<double>(w) * 0.022)); // the mat
    const long long foot = RoundHalfEven(static_cast<double>(m) * 2.8);                // the footer strip's height
    const long long wordH = RoundHalfEven(static_cast<double>(foot) * 0.6);
    const long long capPx = std::max(13LL, RoundHalfEven(static_cast<double>(foot) * 0.21));
    const long long shadowY = RoundHalfEven(static_cast<double>(m) * 0.4);
    const long long shadowBlur = RoundHalfEven(static_cast<double>(m) * 1.2);
    FramePage page{w + 2 * m, h + m + foot, {}};
    // the page, its {name}s filled in
    std::string html = R"(<!doctype html><html><head><meta charset="utf-8"><style>
html,body{margin:0;width:{W}px;height:{H}px;overflow:hidden}
body{background:radial-gradient(120% 90% at 50% 0%,#16224F 0%,#0B1230 55%,#060A1C 100%);position:relative}
.shot{position:absolute;left:{m-1}px;top:{m-1}px;border:1px solid rgba(255,232,168,.32);
  box-shadow:0 {shadowY}px {shadowBlur}px rgba(0,0,0,.55);line-height:0}
.shot img{display:block;width:{w}px;height:{h}px}
.foot{position:absolute;left:{m}px;right:{m}px;top:{m+h}px;height:{foot}px;display:flex;align-items:center;
  justify-content:space-between}
.cap{font:500 {capPx}px/1 "Segoe UI",system-ui,sans-serif;letter-spacing:.14em;text-transform:uppercase;
  color:#A9C1F4;opacity:.85}
.foot img{height:{wordH}px;display:block}
</style></head><body>
<div class="shot"><img src="{imageUrl}"></div>
<div class="foot"><div class="cap">{caption}</div><img src="../wordmark-horizontal-on-dark.svg"></div>
</body></html>)";
    const std::pair<std::string_view, std::string> values[]{
        {"{W}", std::to_string(page.width)},
        {"{H}", std::to_string(page.height)},
        {"{m-1}", std::to_string(m - 1)},
        {"{shadowY}", std::to_string(shadowY)},
        {"{shadowBlur}", std::to_string(shadowBlur)},
        {"{w}", std::to_string(w)},
        {"{h}", std::to_string(h)},
        {"{m}", std::to_string(m)},
        {"{m+h}", std::to_string(m + h)},
        {"{foot}", std::to_string(foot)},
        {"{capPx}", std::to_string(capPx)},
        {"{wordH}", std::to_string(wordH)},
    };
    for (const auto& [name, value] : values) {
        html = ReplaceAll(std::move(html), name, value);
    }
    // the URL and the caption last, so a {name} in them stays as it is
    const std::size_t url = html.find("{imageUrl}");
    html.replace(url, 10, imageUrl);
    const std::size_t cap = html.find("{caption}", url + imageUrl.size());
    html.replace(cap, 9, caption);
    page.html = std::move(html);
    return page;
}

} // namespace verity::branding
