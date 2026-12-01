#include "verity/tools/Fingerprint.h"

namespace verity::tools {

void Fingerprint::field(char tag, std::string_view text)
{
    const std::string head = std::string(1, tag) + std::to_string(text.size()) + ":";
    sha_.update(head);
    sha_.update(text);
}

void Fingerprint::value(const std::optional<std::string>& v)
{
    if (v) {
        field('V', *v);
    } else {
        sha_.update("N");
    }
}

std::string Fingerprint::finish(std::string_view options)
{
    sha_.update("O");
    sha_.update(options);
    return "sha256:" + sha_.hex();
}

} // namespace verity::tools
