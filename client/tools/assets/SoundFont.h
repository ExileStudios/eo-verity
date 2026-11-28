// The music bank (verity-soundfont): GeneralUser GS (S. Christian Collins; its licence allows redistribution),
// downloaded at the commit client/tools/soundfont-pins.json pins and checked by its SHA-256, then cut down to what the
// game's MIDI files play.
//
// The cut keeps every preset a MIDI file in mfx/ and jbox/ selects (after the synthesizer's own fallbacks:
// platform/src/audio/SoundFontSynth.cpp asks TinySoundFont, whose lookup this follows), and of those only the zones
// whose key and velocity ranges take a note the files play; samples nothing keeps are dropped. What is kept is
// unchanged, so the cut renders those notes exactly as the whole bank does.
#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace verity::tools::assets {

// What the bank and its licence are pinned to (client/tools/soundfont-pins.json, built into the program).
struct Pinned {
    std::string name;
    std::string url;
    std::string sha256;
};
const Pinned& PinnedBank();
const Pinned& PinnedLicence();

// (TinySoundFont bank number, program, drum channel) -> the (key, velocity) pairs played with it.
using Instrument = std::tuple<int, int, bool>;
using Notes = std::set<std::pair<int, int>>;
using Played = std::map<Instrument, Notes>;

// The SMF in a file: itself, or an RMID's "data" chunk (platform/src/audio/Music.cpp, StandardMidiFile).
std::string StandardMidi(std::string_view file);
// What `files` (MIDI files' bytes) play, added to `played`.
void AddPlayed(std::string_view smf, Played& played);

// The bank with only the presets, zones and samples that `played` reaches; nothing else changes. `presets` is set
// to how many presets were kept.
std::string CutBank(std::string_view bank, const Played& played, std::size_t* presets = nullptr);

// How the bank is fetched: the URL's bytes, or nullopt with the reason. Tests give their own.
using Download = std::function<std::optional<std::string>(const std::string& url, std::string& error)>;
// curl, as the system has it (Windows 10 and later, Linux and macOS ship it).
Download CurlDownload();
// Waits between the four tries of a download (seconds); tests give none.
using Wait = std::function<void(int seconds)>;

struct BankStep {
    std::filesystem::path assets;               // the music is read from its mfx/ and jbox/
    std::filesystem::path out;                  // GeneralUser-GS.sf2 and its licence are written here
    std::optional<std::filesystem::path> local; // a copy of the whole bank instead of the download
    std::filesystem::path packagedLicence; // the tools package's copy of the licence, used when it is the pinned one
    Download download = CurlDownload();
    Wait wait;
    std::function<void(const std::string&)> say; // a line of progress
};

// Writes the cut bank and its licence to `out`, then the record of what they were made from (BankIsCurrent); without
// `local`, skipped while that record holds (no second download). Throws AssetError.
void MakeBank(const BankStep& step);

// Whether the bank and licence in `out` are the ones MakeBank would write now, by the record it keeps beside them
// (GeneralUser-GS.sf2.inputs): the pins, each music file's path, size and SHA-256, and the SHA-256 of the bank and
// licence as written. A music file changed under any date, or a bank cut short, does not match. RecordBank writes the
// record for the files as they are.
bool BankIsCurrent(const BankStep& step);
void RecordBank(const BankStep& step);

// `url`'s bytes, which must hash to `sha256`, tried four times (5, 15 and 45 s apart). `wayOut`: what to say when
// every try failed.
std::string Fetch(const BankStep& step, const std::string& url, const std::string& sha256, const std::string& wayOut);

} // namespace verity::tools::assets
