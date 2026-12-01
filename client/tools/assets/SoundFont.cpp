#include "SoundFont.h"

#include "Files.h"

#include "verity/tools/Fingerprint.h"
#include "verity/tools/Process.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>

namespace fs = std::filesystem;

namespace verity::tools::assets {

const Pinned& PinnedBank()
{
    static const Pinned pinned{VERITY_MUSIC_BANK_NAME, VERITY_MUSIC_BANK_URL, VERITY_MUSIC_BANK_SHA256};
    return pinned;
}

const Pinned& PinnedLicence()
{
    static const Pinned pinned{VERITY_MUSIC_LICENCE_NAME, VERITY_MUSIC_LICENCE_URL, VERITY_MUSIC_LICENCE_SHA256};
    return pinned;
}

namespace {

constexpr int kDrumChannel = 9;
constexpr int kDrumBank = 128;
constexpr std::uint16_t kGenKeyRange = 43;
constexpr std::uint16_t kGenVelRange = 44;
constexpr std::uint16_t kGenInstrument = 41;
constexpr std::uint16_t kGenSample = 53;
constexpr std::size_t kSamplePad = 46; // zero sample points after each sample (SoundFont 2.04, 7.10)

unsigned Byte(std::string_view data, std::size_t at, const char* what)
{
    if (at >= data.size()) {
        throw AssetError(std::string(what) + ": truncated");
    }
    return static_cast<unsigned char>(data[at]);
}

std::uint32_t Be(std::string_view data, std::size_t at, std::size_t size)
{
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < size; ++i) {
        value = value << 8U | Byte(data, at + i, "a MIDI file");
    }
    return value;
}

std::uint32_t VarLen(std::string_view data, std::size_t& at)
{
    std::uint32_t value = 0;
    for (;;) {
        const unsigned byte = Byte(data, at++, "a MIDI file");
        value = value << 7U | (byte & 0x7FU);
        if ((byte & 0x80U) == 0) {
            return value;
        }
    }
}

struct Event {
    std::uint64_t tick;
    std::size_t track;
    std::size_t order;
    unsigned status;
    std::string args;
};

// Every channel message, in time order (then by track and place in it).
std::vector<Event> ChannelEvents(std::string_view smf)
{
    const std::uint32_t tracks = Be(smf, 10, 2);
    std::size_t at = 8 + std::size_t{Be(smf, 4, 4)};
    std::vector<Event> events;
    for (std::size_t track = 0; track < tracks; ++track) {
        if (smf.substr(std::min(at, smf.size()), 4) != "MTrk") {
            break;
        }
        const std::size_t end = at + 8 + std::size_t{Be(smf, at + 4, 4)};
        at += 8;
        std::uint64_t tick = 0;
        unsigned running = 0;
        std::size_t order = 0;
        while (at < end) {
            tick += VarLen(smf, at);
            unsigned status = Byte(smf, at, "a MIDI file");
            if (status == 0xFF) {
                at += 2;
                at += VarLen(smf, at);
            } else if (status == 0xF0 || status == 0xF7) {
                at += 1;
                at += VarLen(smf, at);
            } else {
                if ((status & 0x80U) != 0) {
                    running = status;
                    at += 1;
                } else {
                    status = running;
                }
                const std::size_t count = (status & 0xF0U) == 0xC0U || (status & 0xF0U) == 0xD0U ? 1 : 2;
                events.push_back(
                    {tick, track, order++, status, std::string(smf.substr(std::min(at, smf.size()), count))});
                at += count;
            }
        }
        at = end;
    }
    std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
        return std::tie(a.tick, a.track, a.order) < std::tie(b.tick, b.track, b.order);
    });
    return events;
}

int Arg(const Event& event, std::size_t index)
{
    return static_cast<int>(Byte(event.args, index, "a MIDI message"));
}

// --- SoundFont 2 ---

std::size_t RecordSize(const std::string& name)
{
    static const std::map<std::string, std::size_t> sizes = {{"phdr", 38}, {"pbag", 4},  {"pmod", 10},
                                                             {"pgen", 4},  {"inst", 22}, {"ibag", 4},
                                                             {"imod", 10}, {"igen", 4},  {"shdr", 46}};
    const auto found = sizes.find(name);
    return found == sizes.end() ? 0 : found->second;
}

struct Gen {
    std::uint16_t oper;
    std::uint16_t amount;
};
struct Zone {
    std::vector<Gen> gens;
    std::vector<std::string> mods; // each as its 10 bytes
};

// NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map() allocating its sentinel can throw here
struct Bank {
    std::vector<std::pair<std::string, std::string>> info;
    std::string smpl;
    std::map<std::string, std::vector<std::string>> tables; // each record as its bytes
};

Bank Parse(std::string_view data)
{
    if (data.substr(0, 4) != "RIFF" || data.substr(std::min<std::size_t>(8, data.size()), 4) != "sfbk") {
        throw AssetError("not a SoundFont 2 bank");
    }
    Bank bank;
    const auto chunks = [&](std::size_t at, std::size_t end, const auto& each) {
        while (at + 8 <= end) {
            const std::string id(data.substr(at, 4));
            const std::size_t size = U32(data, at + 4, "a SoundFont chunk");
            if (at + 8 + size > data.size()) {
                throw AssetError("a SoundFont chunk past the end of the bank");
            }
            each(id, at + 8, size);
            at += 8 + size + (size & 1U);
        }
    };
    chunks(12, data.size(), [&](const std::string& id, std::size_t at, std::size_t size) {
        if (id != "LIST" || size < 4) {
            return;
        }
        const std::string kind(data.substr(at, 4));
        chunks(at + 4, at + size, [&](const std::string& sub, std::size_t subAt, std::size_t subSize) {
            if (kind == "INFO") {
                bank.info.emplace_back(sub, std::string(data.substr(subAt, subSize)));
            } else if (kind == "sdta" && sub == "smpl") {
                bank.smpl = std::string(data.substr(subAt, subSize));
            } else if (const std::size_t step = RecordSize(sub); kind == "pdta" && step != 0) {
                if (subSize % step != 0) {
                    throw AssetError("SoundFont " + sub + ": not a whole number of records");
                }
                std::vector<std::string>& rows = bank.tables[sub];
                rows.clear();
                for (std::size_t i = 0; i < subSize; i += step) {
                    rows.emplace_back(data.substr(subAt + i, step));
                }
            }
        });
    });
    for (const char* name : {"phdr", "pbag", "pmod", "pgen", "inst", "ibag", "imod", "igen", "shdr"}) {
        if (bank.tables[name].empty()) {
            throw AssetError(std::string("SoundFont bank: no ") + name);
        }
    }
    return bank;
}

std::uint16_t F16(const std::string& row, std::size_t at)
{
    return U16(row, at, "a SoundFont record");
}
std::uint32_t F32(const std::string& row, std::size_t at)
{
    return U32(row, at, "a SoundFont record");
}

const std::string& Row(const std::vector<std::string>& rows, std::size_t index)
{
    if (index >= rows.size()) {
        throw AssetError("a SoundFont index past its table");
    }
    return rows[index];
}

// The zones [first, last) of a preset or instrument.
std::vector<Zone> Zones(const Bank& bank, const char* bags, const char* gens, const char* mods, std::size_t first,
                        std::size_t last)
{
    const std::vector<std::string>& bagRows = bank.tables.at(bags);
    const std::vector<std::string>& genRows = bank.tables.at(gens);
    const std::vector<std::string>& modRows = bank.tables.at(mods);
    std::vector<Zone> out;
    for (std::size_t z = first; z < last; ++z) {
        const std::string& bag = Row(bagRows, z);
        const std::string& next = Row(bagRows, z + 1);
        Zone zone;
        for (std::size_t g = F16(bag, 0); g < std::min<std::size_t>(F16(next, 0), genRows.size()); ++g) {
            zone.gens.push_back({F16(genRows[g], 0), F16(genRows[g], 2)});
        }
        for (std::size_t m = F16(bag, 2); m < std::min<std::size_t>(F16(next, 2), modRows.size()); ++m) {
            zone.mods.push_back(modRows[m]);
        }
        out.push_back(std::move(zone));
    }
    return out;
}

std::optional<std::uint16_t> GenValue(const std::vector<Gen>& gens, std::uint16_t oper)
{
    for (const Gen& gen : gens) {
        if (gen.oper == oper) {
            return gen.amount;
        }
    }
    return std::nullopt;
}

// The notes inside a zone's key and velocity ranges.
Notes Reached(const std::vector<Gen>& gens, const Notes& notes)
{
    const auto range = [&](std::uint16_t oper) {
        const std::optional<std::uint16_t> value = GenValue(gens, oper);
        return value ? std::pair<int, int>(*value & 0xFFU, *value >> 8U) : std::pair<int, int>(0, 127);
    };
    const auto [keyLo, keyHi] = range(kGenKeyRange);
    const auto [velLo, velHi] = range(kGenVelRange);
    Notes out;
    for (const auto& [key, velocity] : notes) {
        if (keyLo <= key && key <= keyHi && velLo <= velocity && velocity <= velHi) {
            out.emplace(key, velocity);
        }
    }
    return out;
}

// TinySoundFont's tsf_channel_set_presetnumber lookup order.
std::optional<std::size_t> Resolve(const std::map<std::pair<int, int>, std::size_t>& presets, int bank, int program,
                                   bool drum)
{
    std::vector<std::pair<int, int>> order;
    if (drum) {
        const auto drumBank = static_cast<int>(static_cast<unsigned>(kDrumBank) | static_cast<unsigned>(bank));
        order = {{drumBank, program}, {kDrumBank, program}, {kDrumBank, 0}, {bank, program}};
    } else {
        order = {{bank, program}};
    }
    order.emplace_back(0, program);
    for (const auto& key : order) {
        const auto found = presets.find(key);
        if (found != presets.end()) {
            return found->second;
        }
    }
    return std::nullopt;
}

std::string Name20(const std::string& name)
{
    std::string out = name.substr(0, 20);
    out.resize(20, '\0');
    return out;
}

std::string Chunk(const std::string& id, const std::string& body)
{
    std::string out = id;
    AppendU32(out, static_cast<std::uint32_t>(body.size()));
    out += body;
    if ((body.size() & 1U) != 0) {
        out += '\0';
    }
    return out;
}

std::string Table(const std::string& name, const std::vector<std::string>& rows)
{
    std::string body;
    for (const std::string& row : rows) {
        body += row;
    }
    return Chunk(name, body);
}

std::string BagRow(std::size_t gens, std::size_t mods)
{
    std::string row;
    AppendU16(row, static_cast<std::uint16_t>(gens));
    AppendU16(row, static_cast<std::uint16_t>(mods));
    return row;
}

std::string GenRow(Gen gen)
{
    std::string row;
    AppendU16(row, gen.oper);
    AppendU16(row, gen.amount);
    return row;
}

} // namespace

std::string StandardMidi(std::string_view file)
{
    if (file.substr(0, 4) == "MThd") {
        return std::string(file);
    }
    if (file.substr(0, 4) == "RIFF" && file.substr(std::min<std::size_t>(8, file.size()), 4) == "RMID") {
        std::size_t at = 12;
        while (at + 8 <= file.size()) {
            const std::size_t size = U32(file, at + 4, "a MIDI file");
            if (file.substr(at, 4) == "data") {
                return std::string(file.substr(at + 8, size));
            }
            at += 8 + size + (size & 1U);
        }
    }
    throw AssetError("not a MIDI file");
}

void AddPlayed(std::string_view smf, Played& played)
{
    int program[16] = {};
    int bank[16] = {};
    for (const Event& event : ChannelEvents(smf)) {
        const unsigned channel = event.status & 0x0FU;
        const unsigned kind = event.status & 0xF0U;
        if (kind == 0xC0) {
            program[channel] = Arg(event, 0);
        } else if (kind == 0xB0 && Arg(event, 0) == 0) {
            bank[channel] = Arg(event, 1); // TinySoundFont: bank select MSB alone acts like the LSB
        } else if (kind == 0xB0 && Arg(event, 0) == 32) {
            bank[channel] = static_cast<int>(((static_cast<unsigned>(bank[channel]) & 0x7FU) << 7U) |
                                             static_cast<unsigned>(Arg(event, 1)));
        } else if (kind == 0x90 && Arg(event, 1) > 0) {
            played[{bank[channel], program[channel], channel == kDrumChannel}].emplace(Arg(event, 0), Arg(event, 1));
        }
    }
}

std::string CutBank(std::string_view data, const Played& played, std::size_t* presetCount)
{
    const Bank bank = Parse(data);
    const std::vector<std::string>& phdr = bank.tables.at("phdr");
    const std::vector<std::string>& inst = bank.tables.at("inst");
    const std::vector<std::string>& shdr = bank.tables.at("shdr");
    std::map<std::pair<int, int>, std::size_t> presets;
    for (std::size_t i = 0; i + 1 < phdr.size(); ++i) {
        presets[{F16(phdr[i], 22), F16(phdr[i], 20)}] = i; // (bank, preset); a later one wins
    }
    std::map<std::size_t, Notes> wanted;
    for (const auto& [instrument, notes] : played) {
        const auto& [bankNumber, program, drum] = instrument;
        if (const std::optional<std::size_t> index = Resolve(presets, bankNumber, program, drum)) {
            wanted[*index].insert(notes.begin(), notes.end());
        }
    }
    // Presets: the zones (and the global zone) that reach a played note.
    struct KeptPreset {
        std::size_t index;
        std::vector<Zone> zones;
    };
    std::vector<KeptPreset> keptPresets;
    std::map<std::size_t, Notes> instrumentNotes;
    for (const auto& [index, notes] : wanted) {
        KeptPreset kept{index, {}};
        for (Zone& zone : Zones(bank, "pbag", "pgen", "pmod", F16(phdr[index], 24), F16(Row(phdr, index + 1), 24))) {
            const std::optional<std::uint16_t> target = GenValue(zone.gens, kGenInstrument);
            if (!target) {
                kept.zones.push_back(std::move(zone));
                continue;
            }
            const Notes reach = Reached(zone.gens, notes);
            if (!reach.empty()) {
                instrumentNotes[*target].insert(reach.begin(), reach.end());
                kept.zones.push_back(std::move(zone));
            }
        }
        keptPresets.push_back(std::move(kept));
    }
    // Instruments: likewise, by the notes their presets send them.
    std::map<std::size_t, std::vector<Zone>> keptInstruments;
    std::set<std::size_t> sampleIds;
    for (const auto& [target, notes] : instrumentNotes) {
        std::vector<Zone>& kept = keptInstruments[target];
        for (Zone& zone :
             Zones(bank, "ibag", "igen", "imod", F16(Row(inst, target), 20), F16(Row(inst, target + 1), 20))) {
            const std::optional<std::uint16_t> sample = GenValue(zone.gens, kGenSample);
            if (!sample) {
                kept.push_back(std::move(zone));
                continue;
            }
            if (!Reached(zone.gens, notes).empty()) {
                kept.push_back(std::move(zone));
                sampleIds.insert(*sample);
                const std::string& header = Row(shdr, *sample);
                const std::uint16_t link = F16(header, 42);
                if ((F16(header, 44) & 0x0EU) != 0 && link + std::size_t{1} < shdr.size()) {
                    sampleIds.insert(link); // the other side of a stereo pair
                }
            }
        }
    }
    // Samples: copied into a new sample chunk with the padding the format asks for.
    std::vector<std::string> newShdr;
    std::map<std::size_t, std::size_t> sampleMap;
    std::string smpl;
    for (const std::size_t old : sampleIds) {
        std::string header = Row(shdr, old);
        const std::uint32_t start = F32(header, 20);
        const std::uint32_t end = F32(header, 24);
        const std::uint32_t base = static_cast<std::uint32_t>(smpl.size() / 2);
        if (std::size_t{2} * start < bank.smpl.size()) {
            smpl += bank.smpl.substr(std::size_t{2} * start, end > start ? std::size_t{2} * (end - start) : 0);
        }
        smpl.append(2 * kSamplePad, '\0');
        PutU32(header, 28, base + (F32(header, 28) - start));
        PutU32(header, 32, base + (F32(header, 32) - start));
        PutU32(header, 20, base);
        PutU32(header, 24, base + (end - start));
        sampleMap[old] = newShdr.size();
        newShdr.push_back(std::move(header));
    }
    for (std::string& header : newShdr) {
        if ((F16(header, 44) & 0x0EU) != 0) {
            const auto found = sampleMap.find(F16(header, 42));
            PutU16(header, 42, static_cast<std::uint16_t>(found == sampleMap.end() ? 0 : found->second));
        }
    }
    newShdr.push_back(Name20("EOS") + std::string(26, '\0'));
    // Instruments, renumbered.
    std::map<std::size_t, std::size_t> instrumentMap;
    for (const auto& [old, zones] : keptInstruments) {
        instrumentMap[old] = instrumentMap.size();
    }
    std::vector<std::string> newInst, ibag, igen, imod;
    for (const auto& [old, zones] : keptInstruments) {
        std::string row = Row(inst, old).substr(0, 20);
        AppendU16(row, static_cast<std::uint16_t>(ibag.size()));
        newInst.push_back(row);
        for (const Zone& zone : zones) {
            ibag.push_back(BagRow(igen.size(), imod.size()));
            for (Gen gen : zone.gens) {
                if (gen.oper == kGenSample) {
                    gen.amount = static_cast<std::uint16_t>(sampleMap.at(gen.amount));
                }
                igen.push_back(GenRow(gen));
            }
            imod.insert(imod.end(), zone.mods.begin(), zone.mods.end());
        }
    }
    {
        std::string row = Name20("EOI");
        AppendU16(row, static_cast<std::uint16_t>(ibag.size()));
        newInst.push_back(row);
    }
    ibag.push_back(BagRow(igen.size(), imod.size()));
    igen.push_back(GenRow({0, 0}));
    imod.emplace_back(10, '\0');
    // Presets, renumbered.
    std::vector<std::string> newPhdr, pbag, pgen, pmod;
    for (const KeptPreset& kept : keptPresets) {
        std::string row = phdr[kept.index];
        PutU16(row, 24, static_cast<std::uint16_t>(pbag.size()));
        newPhdr.push_back(row);
        for (const Zone& zone : kept.zones) {
            pbag.push_back(BagRow(pgen.size(), pmod.size()));
            for (Gen gen : zone.gens) {
                if (gen.oper == kGenInstrument) {
                    gen.amount = static_cast<std::uint16_t>(instrumentMap.at(gen.amount));
                }
                pgen.push_back(GenRow(gen));
            }
            pmod.insert(pmod.end(), zone.mods.begin(), zone.mods.end());
        }
    }
    {
        std::string row = Name20("EOP") + std::string(4, '\0');
        AppendU16(row, static_cast<std::uint16_t>(pbag.size()));
        row.append(12, '\0');
        newPhdr.push_back(row);
    }
    pbag.push_back(BagRow(pgen.size(), pmod.size()));
    pgen.push_back(GenRow({0, 0}));
    pmod.emplace_back(10, '\0');
    if (presetCount != nullptr) {
        std::set<std::pair<int, int>> distinct;
        for (const KeptPreset& kept : keptPresets) {
            distinct.emplace(F16(phdr[kept.index], 22), F16(phdr[kept.index], 20));
        }
        *presetCount = distinct.size();
    }
    std::string info = "INFO";
    for (const auto& [id, body] : bank.info) {
        info += Chunk(id, body);
    }
    const std::string sdta = "sdta" + Chunk("smpl", smpl);
    const std::string pdta = "pdta" + Table("phdr", newPhdr) + Table("pbag", pbag) + Table("pmod", pmod) +
                             Table("pgen", pgen) + Table("inst", newInst) + Table("ibag", ibag) + Table("imod", imod) +
                             Table("igen", igen) + Table("shdr", newShdr);
    const std::string body = "sfbk" + Chunk("LIST", info) + Chunk("LIST", sdta) + Chunk("LIST", pdta);
    std::string out = "RIFF";
    AppendU32(out, static_cast<std::uint32_t>(body.size()));
    return out + body;
}

Download CurlDownload()
{
    return [](const std::string& url, std::string& error) -> std::optional<std::string> {
        const tools::Environment env = tools::CurrentEnvironment();
        if (!tools::FindProgram("curl", env)) {
            error = "curl not found";
            return std::nullopt;
        }
        std::random_device random;
        const fs::path partial = fs::temp_directory_path() / ("verity-soundfont-" + std::to_string(random()) + ".part");
        tools::RunOptions options;
        options.environment = &env;
        // A connection that moves no byte for 120 s fails the try; a slow but moving download does not.
        const tools::ProcessOutput curl =
            tools::CaptureProcess({"curl", "-fsSL", "--connect-timeout", "120", "--speed-limit", "1", "--speed-time",
                                   "120", "-o", Shown(partial), url},
                                  options);
        std::optional<std::string> data;
        if (curl.code == 0 && IsFile(partial)) {
            data = ReadBytes(partial);
        } else {
            error = "curl " + std::to_string(curl.code) + ": " + tools::Trim(curl.output);
        }
        std::error_code ignored;
        fs::remove(partial, ignored);
        return data;
    };
}

std::string Fetch(const BankStep& step, const std::string& url, const std::string& sha256, const std::string& wayOut)
{
    static const int kWaits[] = {5, 15, 45};
    std::optional<std::string> data;
    for (int attempt = 0; !data; ++attempt) {
        std::string error;
        data = step.download(url, error);
        if (data) {
            break;
        }
        if (attempt == 3) {
            std::string message = "could not download ";
            message.append(url).append(" (").append(error).append(") after 4 tries.");
            if (!wayOut.empty()) {
                message += " " + wayOut;
            }
            throw AssetError(message);
        }
        if (step.say) {
            step.say("download failed (" + error + "); trying again in " + std::to_string(kWaits[attempt]) + " s");
        }
        if (step.wait) {
            step.wait(kWaits[attempt]);
        }
    }
    const std::string digest = tools::Sha256Hex(*data);
    if (digest != sha256) {
        throw AssetError(url + ": SHA-256 " + digest + ", expected " + sha256);
    }
    return *data;
}

namespace {

// The music: mfx/*.mid and jbox/*.mid (the extension in any case on Windows, as its file names are).
std::vector<fs::path> MusicFiles(const fs::path& assets)
{
    std::vector<fs::path> out;
    for (const char* folder : {"mfx", "jbox"}) {
        if (!IsFolder(assets / folder)) {
            continue;
        }
        for (const std::string& name : NamesIn(assets / folder)) {
#ifdef _WIN32
            const bool music = tools::Lower(name).ends_with(".mid");
#else
            const bool music = name.ends_with(".mid");
#endif
            if (music && !name.starts_with('.') && IsFile(assets / folder / PathFromUtf8(name))) {
                out.push_back(assets / folder / PathFromUtf8(name));
            }
        }
    }
    return out;
}

std::string Megabytes(std::size_t bytes)
{
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", static_cast<double>(bytes) / 1e6);
    return text;
}

} // namespace

namespace {

// What the bank in `step.out` was made from and is: the pins, each music file's path, size and SHA-256, and the
// SHA-256 of the bank and licence as they were written. The same text now means the same bank.
std::string BankRecord(const BankStep& step)
{
    std::string text = "bank " + PinnedBank().sha256 + "\nlicence " + PinnedLicence().sha256 + "\n";
    for (const fs::path& path : MusicFiles(step.assets)) {
        const std::string data = ReadBytes(path);
        text += "music " + std::to_string(data.size()) + " " + tools::Sha256Hex(data) + " " +
                Utf8(path.lexically_relative(step.assets)) + "\n";
    }
    for (const std::string& name : {PinnedBank().name, PinnedLicence().name}) {
        const fs::path path = step.out / PathFromUtf8(name);
        text += "wrote " + (IsFile(path) ? tools::Sha256Hex(ReadBytes(path)) : std::string("none")) + " " + name + "\n";
    }
    return text;
}

fs::path RecordPath(const BankStep& step)
{
    return step.out / PathFromUtf8(PinnedBank().name + kRecordSuffix);
}

} // namespace

bool BankIsCurrent(const BankStep& step)
{
    const fs::path record = RecordPath(step);
    return IsFile(record) && IsFile(step.out / PathFromUtf8(PinnedBank().name)) &&
           IsFile(step.out / PathFromUtf8(PinnedLicence().name)) && ReadBytes(record) == BankRecord(step);
}

void RecordBank(const BankStep& step)
{
    WriteBytes(RecordPath(step), BankRecord(step));
}

void MakeBank(const BankStep& step)
{
    const Pinned& bankPin = PinnedBank();
    const Pinned& licencePin = PinnedLicence();
    const fs::path target = step.out / bankPin.name;
    const std::vector<fs::path> paths = MusicFiles(step.assets);
    if (paths.empty()) {
        throw AssetError("no music in " + Shown(step.assets / "mfx") + " or " + Shown(step.assets / "jbox") +
                         ": run the asset step's data copy first");
    }
    if (!step.local && BankIsCurrent(step)) {
        if (step.say) {
            step.say("music bank: " + Shown(target) + " is up to date");
        }
        return;
    }
    std::string data;
    if (step.local) {
        data = ReadBytes(*step.local);
        if (tools::Sha256Hex(data) != bankPin.sha256) {
            throw AssetError(Shown(*step.local) + " is not GeneralUser GS at " + VERITY_MUSIC_COMMIT);
        }
    } else {
        data = Fetch(step, bankPin.url, bankPin.sha256,
                     "Download it yourself from " + bankPin.url +
                         " (any browser) and run the step again with --music-bank <that file> (verity-soundfont: "
                         "--bank); it is checked by its SHA-256.");
    }
    std::string licence;
    if (IsFile(step.packagedLicence)) {
        licence = ReadBytes(step.packagedLicence);
    }
    if (tools::Sha256Hex(licence) != licencePin.sha256) {
        licence = Fetch(step, licencePin.url, licencePin.sha256, "");
    }
    Played played;
    for (const fs::path& path : paths) {
        try {
            AddPlayed(StandardMidi(ReadBytes(path)), played);
        } catch (const AssetError& e) {
            throw AssetError(Shown(path) + ": " + e.what());
        }
    }
    std::size_t presets = 0;
    const std::string cut = CutBank(data, played, &presets);
    std::error_code error;
    fs::create_directories(step.out, error);
    WriteBytes(step.out / bankPin.name, cut);
    WriteBytes(step.out / licencePin.name, licence);
    RecordBank(step); // last: a run stopped before it leaves no record, and the next run makes the bank again
    if (step.say) {
        step.say("music bank: " + std::to_string(presets) + " presets, " + Megabytes(cut.size()) + " MB (from " +
                 Megabytes(data.size()) + " MB) in " + Shown(step.out));
    }
}

} // namespace verity::tools::assets
