// Every SVG deliverable of branding/ (brand.md, "Files"), drawn from the geometry (Geometry.h): the marks, the
// favicon, the wordmarks, the README banner, the Play / Host strip, the product icon family and the release-notes
// header.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace verity::branding {

// A generated file: its path under the branding folder ('/'-separated) and its text, UTF-8 with LF line ends.
struct GeneratedFile {
    std::string path;
    std::string text;
};

// The marks (mark*.svg, mark-on-navy.svg, apple-touch-icon.svg, icon-maskable.svg), favicon.svg, the four wordmarks,
// readme-banner.svg (the wordmark over the Play / Host strip), play-host-strip.svg (the strip alone, for the social
// preview) and, for each tool of the icon family, icons/<tool>/<tool>.svg, <tool>-32.svg and <tool>-16.svg.
std::vector<GeneratedFile> Artwork();

// The Play / Host strip's words: each pitch's label and its two lines (UTF-8). InterOutlines.cpp holds their glyphs.
std::vector<std::string_view> StripTexts();

// True when `version` can be drawn on the release header: the figures 0-9, '.', '-' and the capitals of RELEASE.
bool DrawableVersion(std::string_view version);

// The 1600 x 900 release-notes header, the Play / Host strip along its foot, with `version` drawn as paths (no font
// needed); throws std::runtime_error when
// the version is not drawable. Its path: release/release-header-<version>.svg.
GeneratedFile ReleaseHeader(std::string_view version);

// The template every release header is made from (release/release-header-template.svg): the header of 1.3.0.
GeneratedFile ReleaseHeaderTemplate();

} // namespace verity::branding
