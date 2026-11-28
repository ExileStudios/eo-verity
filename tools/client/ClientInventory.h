// verity-clientdev inventory: the platform surface an archived GameClient source uses (0.0.28, or 0.3.29K's
// 0.3.x/GameClient/src).
//
// It reads the archived C++ Builder 5 source and counts every use of an API the game code does not define itself:
// Borland language extensions, VCL classes and their members, the TDx DirectX wrappers, DirectX constants,
// Win32/GDI/COM calls, the Borland and C runtime, and the old STL headers. The result is the porting checklist
// (docs/client/INVENTORY.generated.md): each row is something the platform layer must supply with the original
// interface.
//
// The classification tables are explicit on purpose: a name they do not know is reported as unclassified, and the
// client gate fails while any remain, so a new use can never slip past the inventory.
#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace verity::clientdev::inventory {

// The category of an external name, or nullopt when no table knows it.
std::optional<std::string> Classify(const std::string& name);

// A count of names that keeps the order each was first counted in (ties of a ranking keep it).
class Counter {
public:
    void add(const std::string& key, std::size_t file);
    const std::vector<std::string>& keys() const { return order_; }
    std::size_t count(const std::string& key) const { return counts_.at(key).first; }
    std::size_t files(const std::string& key) const { return counts_.at(key).second.size(); }
    std::size_t total() const;
    bool empty() const { return order_.empty(); }
    // The keys by count, highest first; equal counts in first-counted order.
    std::vector<std::string> mostCommon() const;

private:
    std::vector<std::string> order_;
    std::map<std::string, std::pair<std::size_t, std::vector<std::size_t>>> counts_;
};

struct Result {
    std::size_t cppUnits = 0;
    std::size_t cppLines = 0;
    std::size_t headers = 0;
    Counter idents;       // "category\x1fname"
    Counter unclassified; // name
    Counter members;      // "type\x1fmember"
};

// Scans the .cpp and .h files of `src` (the archive's GameClient/src).
Result Scan(const std::filesystem::path& src);

// The Markdown document, `source` naming the folder it was read from, without a final newline.
std::string Render(const Result& result, const std::string& source);

// The command: inventory <archive GameClient/src> [--out FILE] [--unclassified]. 1 while a name is unclassified.
int Command(const std::vector<std::string>& args);

} // namespace verity::clientdev::inventory
