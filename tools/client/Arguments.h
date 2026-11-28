// The command lines of verity-clientdev's commands: options by their whole names (--name VALUE or --name=VALUE),
// flags, and the positional arguments in order. A usage error is exit 2.
#pragma once

#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace verity::clientdev {

class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Option {
    std::string name;           // "--config"
    bool takesValue = false;    // else a flag
    bool repeatable = false;    // a value option given more than once collects them all
    bool optionalValue = false; // a value option that may stand alone (then its value is empty)
};

class Arguments {
public:
    // A value option given again takes its last value (but a repeatable one keeps them all). Throws UsageError for an
    // unknown option, a missing value or a positional argument past `maxPositional`.
    Arguments(const std::vector<std::string>& args, const std::vector<Option>& options, std::size_t maxPositional);

    bool has(const std::string& name) const { return given_.contains(name); }
    // The last value of `name`, or nullopt when it was not given.
    std::optional<std::string> value(const std::string& name) const;
    const std::vector<std::string>& values(const std::string& name) const;
    const std::vector<std::string>& positional() const { return positional_; }

private:
    std::map<std::string, std::vector<std::string>> given_;
    std::vector<std::string> positional_;
};

// `text` as a whole number (an optional '-', ASCII digits); throws UsageError naming `what` when it is not one.
int WholeNumber(const std::string& text, const std::string& what);

} // namespace verity::clientdev
