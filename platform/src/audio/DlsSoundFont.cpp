#include <verity/audio/DlsSoundFont.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <string_view>
#include <tuple>

namespace verity::audio {

namespace {

// DLS Level 1 connection sources, controls and destinations (dls1.h).
constexpr std::uint16_t kSrcNone = 0x0000;
constexpr std::uint16_t kSrcLfo = 0x0001;
constexpr std::uint16_t kSrcKeyOnVelocity = 0x0002;
constexpr std::uint16_t kSrcKeyNumber = 0x0003;
constexpr std::uint16_t kSrcEg2 = 0x0005;
constexpr std::uint16_t kCtlNone = 0x0000;
constexpr std::uint16_t kCtlModWheel = 0x0081; // CONN_SRC_CC1
constexpr std::uint16_t kDstAttenuation = 0x0001;
constexpr std::uint16_t kDstPitch = 0x0003;
constexpr std::uint16_t kDstPan = 0x0004;
constexpr std::uint16_t kDstLfoFrequency = 0x0104;
constexpr std::uint16_t kDstLfoDelay = 0x0105;
constexpr std::uint16_t kDstEg1Attack = 0x0206;
constexpr std::uint16_t kDstEg1Decay = 0x0207;
constexpr std::uint16_t kDstEg1Release = 0x0209;
constexpr std::uint16_t kDstEg1Sustain = 0x020A;
constexpr std::uint16_t kDstEg2Attack = 0x030A;
constexpr std::uint16_t kDstEg2Decay = 0x030B;
constexpr std::uint16_t kDstEg2Release = 0x030D;
constexpr std::uint16_t kDstEg2Sustain = 0x030E;

constexpr std::uint32_t kDrumBankFlag = 0x80000000U;
constexpr int kTsfDrumBank = 128;
constexpr double kScaleUnit = 65536.0;         // connection scales and wsmp gains are 16.16 fixed point
constexpr double kInstantTimecents = -32768.0; // DLS's "no time"
constexpr double kDefaultLfoCents = -851.3;    // 5 Hz in absolute pitch cents
constexpr double kLfoBaseHz = 8.176;
constexpr int kKeys = 128;
constexpr double kCentibelsPerDecibel = 10.0;
constexpr int kSf2SamplePadding = 46; // zero frames after every sample, as SoundFont 2 asks

std::uint16_t U16(const std::uint8_t* p)
{
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::uint32_t U32(const std::uint8_t* p)
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::int32_t S32(const std::uint8_t* p)
{
    return static_cast<std::int32_t>(U32(p));
}

// One RIFF chunk: its id, and for LIST/RIFF its list type; `body` excludes the list type.
struct Chunk {
    std::string_view id;
    std::string_view type;
    std::span<const std::uint8_t> body;
};

std::string_view Id(const std::uint8_t* p)
{
    return {reinterpret_cast<const char*>(p), 4};
}

std::vector<Chunk> Children(std::span<const std::uint8_t> list)
{
    std::vector<Chunk> out;
    std::size_t at = 0;
    while (at + 8 <= list.size()) {
        const std::size_t size = U32(list.data() + at + 4);
        if (size > list.size() - at - 8)
            break;
        Chunk chunk{Id(list.data() + at), {}, list.subspan(at + 8, size)};
        if ((chunk.id == "LIST" || chunk.id == "RIFF") && size >= 4) {
            chunk.type = Id(chunk.body.data());
            chunk.body = chunk.body.subspan(4);
        }
        out.push_back(chunk);
        at += 8 + size + (size & 1U);
    }
    return out;
}

std::optional<Chunk> Find(const std::vector<Chunk>& chunks, std::string_view id, std::string_view type = {})
{
    for (const Chunk& c : chunks)
        if (c.id == id && c.type == type)
            return c;
    return std::nullopt;
}

struct Connection {
    std::uint16_t source = 0;
    std::uint16_t control = 0;
    std::uint16_t destination = 0;
    double value = 0.0;
};

std::vector<Connection> Articulation(const std::vector<Chunk>& chunks)
{
    std::vector<Connection> out;
    const auto lart = Find(chunks, "LIST", "lart");
    if (!lart)
        return out;
    for (const Chunk& art : Children(lart->body)) {
        if (art.id != "art1" || art.body.size() < 8)
            continue;
        const std::size_t header = U32(art.body.data());
        const std::size_t count = U32(art.body.data() + 4);
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t at = header + 12 * i;
            if (at + 12 > art.body.size())
                break;
            const std::uint8_t* p = art.body.data() + at;
            out.push_back({U16(p), U16(p + 2), U16(p + 4), S32(p + 8) / kScaleUnit});
        }
    }
    return out;
}

struct SampleInfo {
    bool present = false;
    int unity = 60;
    int fine = 0;         // cents
    double gain_cb = 0.0; // centibels, negative is quieter
    bool loops = false;
    std::uint32_t loop_start = 0;
    std::uint32_t loop_length = 0;
};

SampleInfo ReadWsmp(const std::vector<Chunk>& chunks)
{
    SampleInfo s;
    const auto wsmp = Find(chunks, "wsmp");
    if (!wsmp || wsmp->body.size() < 20)
        return s;
    const std::uint8_t* p = wsmp->body.data();
    const std::size_t header = U32(p);
    s.present = true;
    s.unity = U16(p + 4);
    s.fine = static_cast<std::int16_t>(U16(p + 6));
    s.gain_cb = S32(p + 8) / kScaleUnit;
    const std::uint32_t loops = U32(p + 16);
    if (loops > 0 && header + 16 <= wsmp->body.size()) {
        const std::uint8_t* loop = p + header;
        s.loops = true;
        s.loop_start = U32(loop + 8);
        s.loop_length = U32(loop + 12);
    }
    return s;
}

struct Region {
    int key_low = 0;
    int key_high = 127;
    int velocity_low = 0;
    int velocity_high = 127;
    int key_group = 0;
    std::uint32_t wave = 0;
    SampleInfo sample;
    std::vector<Connection> articulation; // empty: the instrument's
};

struct Instrument {
    std::uint32_t bank = 0;
    std::uint32_t program = 0;
    std::vector<Connection> articulation;
    std::vector<Region> regions;
};

struct Wave {
    std::span<const std::uint8_t> pcm; // 16-bit mono
    std::uint32_t rate = 22050;
    SampleInfo sample;
};

// The articulation in natural units, with DLS Level 1's defaults for what a connection list leaves out.
struct Envelope {
    double attack = kInstantTimecents;
    double decay = kInstantTimecents;
    double sustain = 1000.0; // tenths of a percent
    double release = kInstantTimecents;
    double key_to_decay = 0.0; // timecents over the whole key range
    double velocity_to_attack = 0.0;
};

struct Articulated {
    Envelope eg1;
    Envelope eg2;
    double eg2_to_pitch = 0.0;
    double lfo_cents = kDefaultLfoCents;
    double lfo_delay = kInstantTimecents;
    double lfo_to_pitch = 0.0;
    double lfo_to_attenuation = 0.0; // centibels
    double modwheel_to_pitch = 0.0;
    double pan = 0.0;         // tenths of a percent
    double attenuation = 0.0; // centibels
};

Articulated Evaluate(const std::vector<Connection>& connections)
{
    Articulated a;
    for (const Connection& c : connections) {
        if (c.source == kSrcNone && c.control == kCtlNone) {
            switch (c.destination) {
            case kDstAttenuation:
                a.attenuation = -c.value;
                break;
            case kDstPan:
                a.pan = c.value;
                break;
            case kDstLfoFrequency:
                a.lfo_cents = c.value;
                break;
            case kDstLfoDelay:
                a.lfo_delay = c.value;
                break;
            case kDstEg1Attack:
                a.eg1.attack = c.value;
                break;
            case kDstEg1Decay:
                a.eg1.decay = c.value;
                break;
            case kDstEg1Release:
                a.eg1.release = c.value;
                break;
            case kDstEg1Sustain:
                a.eg1.sustain = c.value;
                break;
            case kDstEg2Attack:
                a.eg2.attack = c.value;
                break;
            case kDstEg2Decay:
                a.eg2.decay = c.value;
                break;
            case kDstEg2Release:
                a.eg2.release = c.value;
                break;
            case kDstEg2Sustain:
                a.eg2.sustain = c.value;
                break;
            default:
                break;
            }
        } else if (c.source == kSrcLfo && c.control == kCtlNone && c.destination == kDstPitch) {
            a.lfo_to_pitch = c.value;
        } else if (c.source == kSrcLfo && c.control == kCtlNone && c.destination == kDstAttenuation) {
            a.lfo_to_attenuation = c.value;
        } else if (c.source == kSrcLfo && c.control == kCtlModWheel && c.destination == kDstPitch) {
            a.modwheel_to_pitch = c.value;
        } else if (c.source == kSrcKeyNumber && c.destination == kDstEg1Decay) {
            a.eg1.key_to_decay = c.value;
        } else if (c.source == kSrcKeyNumber && c.destination == kDstEg2Decay) {
            a.eg2.key_to_decay = c.value;
        } else if (c.source == kSrcKeyOnVelocity && c.destination == kDstEg1Attack) {
            a.eg1.velocity_to_attack = c.value;
        } else if (c.source == kSrcKeyOnVelocity && c.destination == kDstEg2Attack) {
            a.eg2.velocity_to_attack = c.value;
        } else if (c.source == kSrcEg2 && c.destination == kDstPitch) {
            a.eg2_to_pitch = c.value;
        }
    }
    return a;
}

// SoundFont 2 generator operators.
enum Gen : std::uint16_t {
    kModLfoToVolume = 13,
    kModEnvToPitch = 7,
    kVibLfoToPitch = 6,
    kPan = 17,
    kDelayModLfo = 21,
    kFreqModLfo = 22,
    kDelayVibLfo = 23,
    kFreqVibLfo = 24,
    kAttackModEnv = 26,
    kDecayModEnv = 28,
    kSustainModEnv = 29,
    kReleaseModEnv = 30,
    kKeynumToModEnvDecay = 32,
    kAttackVolEnv = 34,
    kDecayVolEnv = 36,
    kSustainVolEnv = 37,
    kReleaseVolEnv = 38,
    kKeynumToVolEnvDecay = 40,
    kInstrument = 41,
    kKeyRange = 43,
    kVelRange = 44,
    kFineTune = 52,
    kSampleId = 53,
    kSampleModes = 54,
    kExclusiveClass = 57,
    kOverridingRootKey = 58,
};

std::int16_t Clamp16(double v)
{
    return static_cast<std::int16_t>(std::clamp(std::lround(v), -32768L, 32767L));
}

class Writer {
public:
    void Bytes(const void* data, std::size_t size)
    {
        const auto* p = static_cast<const std::uint8_t*>(data);
        out.insert(out.end(), p, p + size);
    }
    void U16(std::uint16_t v) { Bytes(&v, 2); } // little-endian hosts only (x86, wasm)
    void U32(std::uint32_t v) { Bytes(&v, 4); }
    void Id(const char* id) { Bytes(id, 4); }
    void Name(std::string_view name, std::size_t size)
    {
        std::vector<char> field(size, '\0');
        std::memcpy(field.data(), name.data(), std::min(name.size(), size - 1));
        Bytes(field.data(), size);
    }
    // A chunk whose body `fill` writes; returns nothing, patches the size.
    template <typename Fill> void Chunk(const char* id, Fill fill)
    {
        Id(id);
        const std::size_t at = out.size();
        U32(0);
        fill();
        const auto size = static_cast<std::uint32_t>(out.size() - at - 4);
        std::memcpy(out.data() + at, &size, 4);
        if (size & 1U)
            out.push_back(0);
    }
    template <typename Fill> void List(const char* id, const char* type, Fill fill)
    {
        Chunk(id, [&] {
            Id(type);
            fill();
        });
    }
    std::vector<std::uint8_t> out;
};

struct Generator {
    std::uint16_t op = 0;
    std::uint16_t amount = 0;
};

Generator Range(Gen op, int low, int high)
{
    return {op, static_cast<std::uint16_t>((low & 0xFF) | ((high & 0xFF) << 8))};
}

Generator Amount(Gen op, double value)
{
    return {op, static_cast<std::uint16_t>(Clamp16(value))};
}

void AddEnvelope(std::vector<Generator>& gens, const Envelope& e, bool volume)
{
    // DLS scales the decay by key / 128; SoundFont by (60 - key) per key: the same line, moved to key 60.
    const double decay_at_60 = e.decay + e.key_to_decay * 60.0 / kKeys;
    const double per_key = -e.key_to_decay / kKeys;
    const double fraction = std::clamp(e.sustain / 1000.0, 0.0, 1.0);
    if (volume) {
        gens.push_back(Amount(kAttackVolEnv, e.attack));
        gens.push_back(Amount(kDecayVolEnv, decay_at_60));
        gens.push_back(Amount(kSustainVolEnv, 960.0 * (1.0 - fraction))); // DLS: 0 % is -96 dB, linear in dB
        gens.push_back(Amount(kReleaseVolEnv, e.release));
        gens.push_back(Amount(kKeynumToVolEnvDecay, per_key));
    } else {
        gens.push_back(Amount(kAttackModEnv, e.attack));
        gens.push_back(Amount(kDecayModEnv, decay_at_60));
        gens.push_back(Amount(kSustainModEnv, 1000.0 * (1.0 - fraction)));
        gens.push_back(Amount(kReleaseModEnv, e.release));
        gens.push_back(Amount(kKeynumToModEnvDecay, per_key));
    }
}

} // namespace

bool IsDls(std::span<const std::uint8_t> bytes)
{
    return bytes.size() >= 12 && Id(bytes.data()) == "RIFF" && Id(bytes.data() + 8) == "DLS ";
}

DlsConversion SoundFontFromDls(std::span<const std::uint8_t> dls)
{
    DlsConversion result;
    if (!IsDls(dls))
        return result;
    const std::size_t riff_size = std::min<std::size_t>(U32(dls.data() + 4), dls.size() - 8);
    const auto top = Children(dls.subspan(12, riff_size - 4));
    const auto lins = Find(top, "LIST", "lins");
    const auto ptbl = Find(top, "ptbl");
    const auto wvpl = Find(top, "LIST", "wvpl");
    if (!lins || !ptbl || !wvpl || ptbl->body.size() < 8)
        return result;

    // The wave pool, by pool-table index: offsets count from the wave pool's first child.
    std::vector<std::optional<Wave>> waves;
    {
        const std::size_t header = U32(ptbl->body.data());
        const std::size_t cues = U32(ptbl->body.data() + 4);
        for (std::size_t i = 0; i < cues && header + 4 * i + 4 <= ptbl->body.size(); ++i) {
            const std::size_t offset = U32(ptbl->body.data() + header + 4 * i);
            std::optional<Wave> wave;
            if (offset + 12 <= wvpl->body.size()) {
                const auto list = Children(wvpl->body.subspan(offset));
                if (!list.empty() && list.front().id == "LIST" && list.front().type == "wave") {
                    const auto parts = Children(list.front().body);
                    const auto fmt = Find(parts, "fmt ");
                    const auto data = Find(parts, "data");
                    if (fmt && data && fmt->body.size() >= 16 && U16(fmt->body.data()) == 1 &&
                        U16(fmt->body.data() + 2) == 1 && U16(fmt->body.data() + 14) == 16)
                        wave = Wave{data->body, U32(fmt->body.data() + 4), ReadWsmp(parts)};
                }
            }
            waves.push_back(wave);
        }
    }

    std::vector<Instrument> instruments;
    for (const Chunk& ins : Children(lins->body)) {
        if (ins.id != "LIST" || ins.type != "ins ")
            continue;
        const auto parts = Children(ins.body);
        const auto insh = Find(parts, "insh");
        const auto lrgn = Find(parts, "LIST", "lrgn");
        if (!insh || insh->body.size() < 12 || !lrgn)
            continue;
        Instrument instrument;
        instrument.bank = U32(insh->body.data() + 4);
        instrument.program = U32(insh->body.data() + 8) & 0x7FU;
        instrument.articulation = Articulation(parts);
        for (const Chunk& rgn : Children(lrgn->body)) {
            if (rgn.id != "LIST" || (rgn.type != "rgn " && rgn.type != "rgn2"))
                continue;
            const auto rparts = Children(rgn.body);
            const auto rgnh = Find(rparts, "rgnh");
            const auto wlnk = Find(rparts, "wlnk");
            if (!rgnh || rgnh->body.size() < 12 || !wlnk || wlnk->body.size() < 12)
                continue;
            Region region;
            const std::uint8_t* h = rgnh->body.data();
            region.key_low = U16(h) & 0x7F;
            region.key_high = U16(h + 2) & 0x7F;
            region.velocity_low = U16(h + 4) & 0x7F;
            region.velocity_high = U16(h + 6) & 0x7F;
            region.key_group = U16(h + 10);
            region.wave = U32(wlnk->body.data() + 8);
            region.sample = ReadWsmp(rparts);
            region.articulation = Articulation(rparts);
            instrument.regions.push_back(std::move(region));
        }
        instruments.push_back(std::move(instrument));
    }

    // Samples: one header per wave and loop (a region's own wsmp may loop the same wave differently).
    struct Header {
        std::uint32_t wave = 0;
        bool loops = false;
        std::uint32_t loop_start = 0;
        std::uint32_t loop_length = 0;
        auto Key() const { return std::tuple(wave, loops, loop_start, loop_length); }
        bool operator<(const Header& o) const { return Key() < o.Key(); }
    };
    std::map<Header, std::uint16_t> header_index;
    std::vector<Header> headers;
    std::map<std::uint32_t, std::uint32_t> wave_start; // frame offset of each wave used in smpl

    Writer pcm;
    std::uint32_t frames = 0;
    auto wave_frames = [&](std::uint32_t w) { return static_cast<std::uint32_t>(waves[w]->pcm.size() / 2); };
    auto sample_for = [&](const Region& r) -> std::optional<std::uint16_t> {
        if (r.wave >= waves.size() || !waves[r.wave])
            return std::nullopt;
        const SampleInfo& s = r.sample.present ? r.sample : waves[r.wave]->sample;
        Header key{r.wave, s.loops, s.loop_start, s.loop_length};
        if (key.loops && (static_cast<std::uint64_t>(key.loop_start) + key.loop_length > wave_frames(r.wave) ||
                          key.loop_length == 0))
            key = Header{r.wave, false, 0, 0};
        if (const auto found = header_index.find(key); found != header_index.end())
            return found->second;
        if (headers.size() >= 0xFFFF)
            return std::nullopt;
        if (!wave_start.count(r.wave)) {
            wave_start[r.wave] = frames;
            pcm.Bytes(waves[r.wave]->pcm.data(), static_cast<std::size_t>(wave_frames(r.wave)) * 2);
            std::vector<std::uint8_t> zeros(2 * kSf2SamplePadding, 0);
            pcm.Bytes(zeros.data(), zeros.size());
            frames += wave_frames(r.wave) + kSf2SamplePadding;
        }
        const auto index = static_cast<std::uint16_t>(headers.size());
        header_index[key] = index;
        headers.push_back(key);
        return index;
    };

    // Instruments and presets.
    std::vector<std::vector<std::vector<Generator>>> zones; // per instrument, per region
    std::vector<std::tuple<int, int>> preset_ids;           // TinySoundFont bank, program
    for (const Instrument& instrument : instruments) {
        const bool drum = (instrument.bank & kDrumBankFlag) != 0;
        const int bank = drum ? kTsfDrumBank : static_cast<int>((instrument.bank >> 8) & 0x7F);
        std::vector<std::vector<Generator>> instrument_zones;
        std::vector<float> region_attenuation;
        std::optional<Articulated> first;
        for (const Region& region : instrument.regions) {
            const auto sample = sample_for(region);
            if (!sample)
                continue;
            const SampleInfo& s = region.sample.present ? region.sample : waves[region.wave]->sample;
            const Articulated a = Evaluate(region.articulation.empty() ? instrument.articulation : region.articulation);
            if (!first)
                first = a;
            std::vector<Generator> g;
            g.push_back(Range(kKeyRange, region.key_low, region.key_high));
            g.push_back(Range(kVelRange, region.velocity_low, region.velocity_high));
            g.push_back(Amount(kOverridingRootKey, s.unity));
            g.push_back(Amount(kFineTune, s.fine));
            // The sample's gain goes beside the SoundFont, not into initialAttenuation: TinySoundFont reads that
            // generator a tenth too small and stops at 14.4 dB.
            region_attenuation.push_back(static_cast<float>((-s.gain_cb + a.attenuation) / kCentibelsPerDecibel));
            g.push_back(Amount(kPan, a.pan));
            g.push_back(Amount(kSampleModes, headers[*sample].loops ? 1 : 0));
            if (region.key_group)
                g.push_back(Amount(kExclusiveClass, region.key_group));
            AddEnvelope(g, a.eg1, true);
            AddEnvelope(g, a.eg2, false);
            g.push_back(Amount(kModEnvToPitch, a.eg2_to_pitch));
            g.push_back(Amount(kFreqVibLfo, a.lfo_cents));
            g.push_back(Amount(kDelayVibLfo, a.lfo_delay));
            g.push_back(Amount(kVibLfoToPitch, a.lfo_to_pitch));
            g.push_back(Amount(kFreqModLfo, a.lfo_cents));
            g.push_back(Amount(kDelayModLfo, a.lfo_delay));
            g.push_back(Amount(kModLfoToVolume, a.lfo_to_attenuation));
            g.push_back({kSampleId, *sample});
            instrument_zones.push_back(std::move(g));
        }
        if (instrument_zones.empty())
            continue;
        zones.push_back(std::move(instrument_zones));
        preset_ids.emplace_back(bank, static_cast<int>(instrument.program));
        DlsPresetExtras extras;
        extras.bank = bank;
        extras.program = static_cast<int>(instrument.program);
        extras.modwheel_cents = static_cast<float>(first->modwheel_to_pitch);
        extras.lfo_hz = static_cast<float>(kLfoBaseHz * std::exp2(first->lfo_cents / 1200.0));
        extras.lfo_delay_seconds =
            first->lfo_delay <= kInstantTimecents ? 0.0F : static_cast<float>(std::exp2(first->lfo_delay / 1200.0));
        extras.velocity_attack_tc = static_cast<float>(first->eg1.velocity_to_attack);
        extras.region_attenuation_db = std::move(region_attenuation);
        result.extras.push_back(std::move(extras));
    }
    if (zones.empty())
        return result;

    Writer sf;
    sf.List("RIFF", "sfbk", [&] {
        sf.List("LIST", "INFO", [&] {
            sf.Chunk("ifil", [&] {
                sf.U16(2);
                sf.U16(1);
            });
            sf.Chunk("isng", [&] { sf.Name("EMU8000", 8); });
            sf.Chunk("INAM", [&] { sf.Name("gm.dls (converted in memory)", 30); });
        });
        sf.List("LIST", "sdta", [&] { sf.Chunk("smpl", [&] { sf.Bytes(pcm.out.data(), pcm.out.size()); }); });
        sf.List("LIST", "pdta", [&] {
            sf.Chunk("phdr", [&] {
                for (std::size_t i = 0; i < preset_ids.size(); ++i) {
                    sf.Name("preset", 20);
                    sf.U16(static_cast<std::uint16_t>(std::get<1>(preset_ids[i])));
                    sf.U16(static_cast<std::uint16_t>(std::get<0>(preset_ids[i])));
                    sf.U16(static_cast<std::uint16_t>(i)); // its one bag
                    sf.U32(0);
                    sf.U32(0);
                    sf.U32(0);
                }
                sf.Name("EOP", 20);
                sf.U16(0);
                sf.U16(0);
                sf.U16(static_cast<std::uint16_t>(preset_ids.size()));
                sf.U32(0);
                sf.U32(0);
                sf.U32(0);
            });
            sf.Chunk("pbag", [&] {
                for (std::size_t i = 0; i <= preset_ids.size(); ++i) {
                    sf.U16(static_cast<std::uint16_t>(i)); // one generator each
                    sf.U16(0);
                }
            });
            sf.Chunk("pmod", [&] {
                for (int i = 0; i < 10; ++i)
                    sf.Bytes("\0", 1);
            });
            sf.Chunk("pgen", [&] {
                for (std::size_t i = 0; i < preset_ids.size(); ++i) {
                    sf.U16(kInstrument);
                    sf.U16(static_cast<std::uint16_t>(i));
                }
                sf.U16(0);
                sf.U16(0);
            });
            std::size_t bags = 0;
            sf.Chunk("inst", [&] {
                for (std::size_t i = 0; i < zones.size(); ++i) {
                    sf.Name("instrument", 20);
                    sf.U16(static_cast<std::uint16_t>(bags));
                    bags += zones[i].size();
                }
                sf.Name("EOI", 20);
                sf.U16(static_cast<std::uint16_t>(bags));
            });
            sf.Chunk("ibag", [&] {
                std::size_t gens = 0;
                for (const auto& instrument_zones : zones)
                    for (const auto& zone : instrument_zones) {
                        sf.U16(static_cast<std::uint16_t>(gens));
                        sf.U16(0);
                        gens += zone.size();
                    }
                sf.U16(static_cast<std::uint16_t>(gens));
                sf.U16(0);
            });
            sf.Chunk("imod", [&] {
                for (int i = 0; i < 10; ++i)
                    sf.Bytes("\0", 1);
            });
            sf.Chunk("igen", [&] {
                for (const auto& instrument_zones : zones)
                    for (const auto& zone : instrument_zones)
                        for (const Generator& g : zone) {
                            sf.U16(g.op);
                            sf.U16(g.amount);
                        }
                sf.U16(0);
                sf.U16(0);
            });
            sf.Chunk("shdr", [&] {
                for (const Header& h : headers) {
                    const std::uint32_t start = wave_start[h.wave];
                    sf.Name("sample", 20);
                    sf.U32(start);
                    sf.U32(start + wave_frames(h.wave));
                    sf.U32(h.loops ? start + h.loop_start : start);
                    sf.U32(h.loops ? start + h.loop_start + h.loop_length : start);
                    sf.U32(waves[h.wave]->rate);
                    sf.Bytes("\x3C\0", 2); // original pitch 60 (each zone overrides it), no correction
                    sf.U16(0);             // sample link
                    sf.U16(1);             // mono
                }
                sf.Name("EOS", 20);
                for (int i = 0; i < 26; ++i)
                    sf.Bytes("\0", 1);
            });
        });
    });
    result.soundfont = std::move(sf.out);
    return result;
}

} // namespace verity::audio
