#include "Arguments.h"

#include <charconv>

namespace verity::clientdev {

Arguments::Arguments(const std::vector<std::string>& args, const std::vector<Option>& options,
                     std::size_t maxPositional)
{
    bool optionsEnd = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (optionsEnd || arg.size() < 2 || arg[0] != '-' || arg == "-") {
            if (positional_.size() >= maxPositional) {
                throw UsageError("unexpected argument " + arg);
            }
            positional_.push_back(arg);
            continue;
        }
        if (arg == "--") {
            optionsEnd = true;
            continue;
        }
        const std::size_t equals = arg.find('=');
        const std::string name = arg.substr(0, equals);
        const Option* option = nullptr;
        for (const Option& candidate : options) {
            if (candidate.name == name) {
                option = &candidate;
            }
        }
        if (option == nullptr) {
            throw UsageError("unknown option " + name);
        }
        std::string value;
        if (!option->takesValue) {
            if (equals != std::string::npos) {
                throw UsageError(name + " takes no value");
            }
        } else if (equals != std::string::npos) {
            value = arg.substr(equals + 1);
        } else if (i + 1 < args.size() && !(args[i + 1].size() > 1 && args[i + 1][0] == '-' &&
                                            !(args[i + 1][1] >= '0' && args[i + 1][1] <= '9'))) {
            value = args[++i];
        } else if (!option->optionalValue) {
            throw UsageError(name + " needs a value");
        }
        auto& list = given_[name];
        if (!list.empty() && !option->repeatable && option->takesValue) {
            list.clear();
        }
        list.push_back(value);
    }
}

std::optional<std::string> Arguments::value(const std::string& name) const
{
    const auto found = given_.find(name);
    if (found == given_.end() || found->second.empty()) {
        return std::nullopt;
    }
    return found->second.back();
}

const std::vector<std::string>& Arguments::values(const std::string& name) const
{
    static const std::vector<std::string> kNone;
    const auto found = given_.find(name);
    return found == given_.end() ? kNone : found->second;
}

int WholeNumber(const std::string& text, const std::string& what)
{
    int value = 0;
    const char* end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, value);
    if (text.empty() || error != std::errc() || stop != end || text.front() == '+') {
        throw UsageError(what + ": not a whole number: " + text);
    }
    return value;
}

} // namespace verity::clientdev
