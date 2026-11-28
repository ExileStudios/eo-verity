// The inventory of the original 0.0.28 GameServer source, read from the archive: its units, its Borland/VCL usage,
// its packet handlers, chat commands and database callbacks, its SQL and the columns it uses, its settings keys, the
// runtime files it names and the archive's QUIRKS headings (docs/server/INVENTORY.md, docs/server/FEATURES.md).
//
// The source is Latin-1 text, read with its line ends normalised (verity/tools/TextLines.h: lines, ASCII blanks, C++
// identifiers); every text here is Latin-1 and becomes UTF-8 where it is written out.
#pragma once

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace verity::inventory {

// A branch of Packets::Player_HandlePacket: a family and its action ("(any)" for a family handled as a whole).
struct Handler {
    std::string family;
    std::string action; // "AC_A / AC_B" for a branch taking several
    std::size_t line;   // 1-based, in Packets.cpp
    std::string description;
};

// A chat command: "$a/$b" for a letter command, "#name" for a player command.
struct Command {
    std::string command;
    std::size_t line;
    std::string description;
};

// A branch of the database result dispatch: its query type.
struct Callback {
    std::string queryType;
    std::size_t line;
    std::string description;
};

// The archive's 0.0.28 GameServer folder: its src/ and its QUIRKS.md.
class Source {
public:
    explicit Source(std::filesystem::path gameServer);

    // Markdown table rows: | unit | .cpp lines | .h lines | first comment |.
    std::vector<std::string> units() const;
    // Markdown table rows: | construct | files | hits | files (when few) |.
    std::vector<std::string> borland() const;
    std::vector<Handler> handlers() const;
    std::vector<Command> commands() const;
    std::vector<Callback> callbacks() const;
    // Markdown table rows: | where | statement (first lines) |.
    std::vector<std::string> sql() const;
    // The columns of each table, from the INSERT, SELECT and UPDATE column lists, the UPDATE builders and the
    // Db_Get* / FieldByName labels.
    std::map<std::string, std::set<std::string>> columns() const;
    // Markdown table rows: | key (lower case) | type | field |.
    std::vector<std::string> config() const;
    // Markdown table rows: | path literal | unit |.
    std::vector<std::string> files() const;
    // The "## " headings of QUIRKS.md.
    std::vector<std::string> quirks() const;

    // The section `name` as its Markdown lines: units, borland, handlers, commands, callbacks, sql, columns, config,
    // files or quirks; throws std::runtime_error for another name.
    std::vector<std::string> section(const std::string& name) const;

    static const std::vector<std::string>& SectionNames();

private:
    std::filesystem::path gameServer_;
    std::filesystem::path src_;
};

// docs/server/INVENTORY.md (INVENTORY.head.md and the generated sections) and docs/server/FEATURES.md (the feature
// ledger, with features_status.tsv's statuses), in `docs`; returns the summary line.
std::string WriteDocs(const Source& source, const std::filesystem::path& docs);

} // namespace verity::inventory
