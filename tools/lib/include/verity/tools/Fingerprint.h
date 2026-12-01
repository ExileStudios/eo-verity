// The fingerprint a report gives its source (docs/server/EOSERV_IMPORT.md 8.5, source.fingerprint): the
// same source and options give the same "sha256:<hex>", so a second run can tell it is the same import.
#pragma once

#include "verity/tools/Sha256.h"

#include <optional>
#include <string>
#include <string_view>

namespace verity::tools {

// A source's fingerprint: its tables, columns, rows and values, each with its length so no two sources read the
// same, then the run's options. "T<n>:<name>" a table, "C<n>:<name>" a column, "R" a row, "V<n>:<bytes>" a value,
// "N" a NULL, "O<options>" last.
class Fingerprint {
public:
    void table(std::string_view name) { field('T', name); }
    void column(std::string_view name) { field('C', name); }
    void row() { sha_.update("R"); }
    void value(const std::optional<std::string>& v);
    // "sha256:<hex>" of all of it and "O" + options.
    std::string finish(std::string_view options);

private:
    void field(char tag, std::string_view text);
    Sha256 sha_;
};

} // namespace verity::tools
