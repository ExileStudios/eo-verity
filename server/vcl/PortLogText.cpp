// A-LOGTEXT: a client's text, made one line of a line-based log (verity_port.h).
#include "verity_port.h"

#include <vcl.h>

#include <string>
#include <string_view>

namespace verity::port {

std::string LogText(const std::string& text)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        const unsigned byte = static_cast<unsigned char>(c);
        if (byte < 0x20U || byte == 0x7FU) {
            out += "\\x";
            out += kHex[byte >> 4U];
            out += kHex[byte & 0x0FU];
        } else {
            out += c;
        }
    }
    return out;
}

AnsiString LogText(const AnsiString& text)
{
    return AnsiString(std::string_view(LogText(text.str())));
}

} // namespace verity::port
