#include <verity/audio/SoundFontSynth.h>

#include <verity/audio/DlsSoundFont.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

// TinySoundFont and TinyMidiLoader (platform/third_party/tinysoundfont): third-party code, compiled here without the
// project's warnings. Their voices are read below, to give a note's velocity the DLS curve.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wuseless-cast"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wshadow"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define TSF_IMPLEMENTATION
#define TSF_STATIC
#define TSF_NO_STDIO
#include <tsf.h>
#define TML_IMPLEMENTATION
#define TML_STATIC
#define TML_NO_STDIO
#include <tml.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace verity::audio {

namespace {

constexpr int kChannels = 16;
constexpr int kDrumChannel = 9;
constexpr int kDrumBank = 128;   // TinySoundFont's bank number for drum kits
constexpr int kBlockFrames = 64; // events land on these boundaries: 2.9 ms at 22050 Hz
constexpr float kMidiMax = 127.0F;
constexpr int kGmDefaultVolume = 100;
constexpr int kControlBankMsb = 0;
constexpr int kControlBankLsb = 32;
constexpr int kControlVolume = 7;
constexpr int kControlVolumeLsb = 39;
constexpr int kControlExpression = 11;
constexpr int kControlExpressionLsb = 43;
constexpr int kControlResetAll = 121;
constexpr int kControlModulation = 1;
constexpr double kMillisecondsPerSecond = 1000.0;

// A Schroeder-Moorer reverb in the Freeverb arrangement (eight damped combs in parallel, four allpasses in series,
// per side), with each comb's feedback set from the decay time.
class Reverb {
public:
    void Configure(int rate, float seconds, float damping)
    {
        // Freeverb's delay lengths at 44100 Hz; the right side is 23 samples longer.
        static constexpr std::array<int, 8> kCombs{1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
        static constexpr std::array<int, 4> kAllpasses{556, 441, 341, 225};
        constexpr int kSpread = 23;
        constexpr double kFreeverbRate = 44100.0;
        const double scale = rate / kFreeverbRate;
        for (int side = 0; side < 2; ++side) {
            for (std::size_t i = 0; i < kCombs.size(); ++i) {
                Comb& comb = combs_[side][i];
                const auto length = static_cast<std::size_t>(std::max(1.0, (kCombs[i] + side * kSpread) * scale));
                comb.line.assign(length, 0.0F);
                comb.at = 0;
                comb.store = 0.0F;
                // -60 dB after `seconds`: each pass through a comb of this length multiplies by feedback.
                comb.feedback = static_cast<float>(std::pow(10.0, -3.0 * static_cast<double>(length) / rate / seconds));
                comb.damping = damping;
            }
            for (std::size_t i = 0; i < kAllpasses.size(); ++i) {
                Allpass& pass = allpasses_[side][i];
                pass.line.assign(static_cast<std::size_t>(std::max(1.0, (kAllpasses[i] + side * kSpread) * scale)),
                                 0.0F);
                pass.at = 0;
            }
        }
    }

    // Adds the reverb of the mono `in` to the interleaved stereo `out`, scaled by `wet`.
    void Process(const float* in, float* out, int frames, float wet)
    {
        for (int i = 0; i < frames; ++i) {
            for (int side = 0; side < 2; ++side) {
                float sum = 0.0F;
                for (Comb& comb : combs_[side])
                    sum += comb.Run(in[i]);
                for (Allpass& pass : allpasses_[side])
                    sum = pass.Run(sum);
                out[2 * i + side] += sum * wet;
            }
        }
    }

private:
    struct Comb {
        std::vector<float> line;
        std::size_t at = 0;
        float store = 0.0F;
        float feedback = 0.0F;
        float damping = 0.0F;
        float Run(float input)
        {
            const float output = line[at];
            store = output * (1.0F - damping) + store * damping;
            line[at] = input + store * feedback;
            at = at + 1 == line.size() ? 0 : at + 1;
            return output;
        }
    };
    struct Allpass {
        std::vector<float> line;
        std::size_t at = 0;
        float Run(float input)
        {
            constexpr float kFeedback = 0.5F;
            const float delayed = line[at];
            line[at] = input + delayed * kFeedback;
            at = at + 1 == line.size() ? 0 : at + 1;
            return delayed - input;
        }
    };
    std::array<std::array<Comb, 8>, 2> combs_{};
    std::array<std::array<Allpass, 4>, 2> allpasses_{};
};

// Two times oversampling with a half-band low-pass (a windowed sinc): the 22050 Hz render up to the mixer's 44100 Hz
// without images above 11 kHz, as the Windows mixer played DirectMusic's buffer.
//
// Input samples sit on the even positions of the zero-stuffed signal. The first output frame of each pair takes the
// 24 even taps; the second lands on the centre tap (1) because a half-band filter's other odd taps are zero, so it is
// the input from 11 frames back. The history is kept twice over, so the taps read it without wrapping.
class Upsampler2x {
public:
    Upsampler2x()
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr int kTaps = 2 * static_cast<int>(kHistory) - 1; // 47
        for (int j = 0; j < static_cast<int>(kHistory); ++j) {
            const int i = 2 * j;
            const int n = i - kCentre;
            const double sinc = std::sin(kPi * n / 2.0) / (kPi * n);
            const double window = 0.42 - 0.5 * std::cos(2.0 * kPi * i / (kTaps - 1)) +
                                  0.08 * std::cos(4.0 * kPi * i / (kTaps - 1)); // Blackman
            even_taps_[static_cast<std::size_t>(j)] = static_cast<float>(2.0 * sinc * window);
        }
    }

    // One input frame (stereo) in, two output frames out.
    void Push(float left, float right, float* out)
    {
        const std::size_t at = static_cast<std::size_t>(at_);
        history_[0][at] = history_[0][at + kHistory] = left;
        history_[1][at] = history_[1][at + kHistory] = right;
        for (std::size_t side = 0; side < 2; ++side) {
            const float* newest = history_[side].data() + at + kHistory; // newest[-back]: the input `back` frames ago
            float sum = 0.0F;
            for (std::size_t back = 0; back < kHistory; ++back)
                sum += even_taps_[back] * *(newest - back);
            out[side] = sum;
            out[2 + side] = *(newest - kCentre / 2);
        }
        at_ = (at_ + 1) % kHistory;
    }

private:
    static constexpr std::size_t kHistory = 24; // input frames the 47 taps span
    static constexpr int kCentre = 23;
    std::array<float, kHistory> even_taps_{};
    std::array<std::array<float, 2 * kHistory>, 2> history_{};
    int at_ = 0;
};

} // namespace

struct SoundFontSynthesizer::State {
    std::mutex mutex;
    SoundFontVoicing voicing;
    tsf* font = nullptr;
    tml_message* song = nullptr;
    tml_message* next = nullptr;
    double song_ms = 0.0;
    std::array<int, kChannels> volume{};
    std::array<int, kChannels> expression{};
    std::array<int, kChannels> modulation{};
    std::array<float, kChannels> vibrato{}; // the vibrato's share of each channel's tuning now, in semitones
    std::array<double, kChannels> lfo_phase{};
    std::array<int, kChannels> bank_msb{};
    std::array<int, kChannels> bank_lsb{};
    // A DLS bank's per-preset extras (DlsSoundFont.h), by preset index; empty for a SoundFont.
    std::vector<std::optional<DlsPresetExtras>> extras;
    std::vector<std::array<float, 128>> trims; // per preset index, per key, in dB
    std::vector<float> dry;
    std::vector<float> reverb_in;
    Reverb reverb;
    Upsampler2x upsampler;
    std::vector<float> pending; // rendered frames (interleaved stereo) at the output rate, not yet mixed
    std::size_t pending_at = 0;
    double resample_phase = 0.0;
    std::array<float, 2> last_frame{};
    float peak = 0.0F;

    ~State()
    {
        if (song)
            tml_free(song);
        if (font)
            tsf_close(font);
    }

    void ApplyVolume(int ch)
    {
        if (!voicing.dls_curves) {
            tsf_channel_midi_control(font, ch, kControlVolume, volume[static_cast<std::size_t>(ch)]);
            tsf_channel_midi_control(font, ch, kControlExpression, expression[static_cast<std::size_t>(ch)]);
            return;
        }
        // DLS: 40 log10(value / 127) dB each, so the gain is the product of the squares.
        const float v = static_cast<float>(volume[static_cast<std::size_t>(ch)]) / kMidiMax;
        const float e = static_cast<float>(expression[static_cast<std::size_t>(ch)]) / kMidiMax;
        tsf_channel_set_volume(font, ch, v * v * e * e);
    }

    // GM's defaults on every channel. The notes still sounding (a stopped tune's releases) ring on, as they did
    // when DirectMusic started the next segment.
    void ResetChannels()
    {
        for (int ch = 0; ch < kChannels; ++ch) {
            const auto c = static_cast<std::size_t>(ch);
            tsf_channel_set_bank(font, ch, 0);
            tsf_channel_set_presetnumber(font, ch, 0, ch == kDrumChannel ? 1 : 0);
            tsf_channel_set_pan(font, ch, 0.5F);
            tsf_channel_set_pitchrange(font, ch, 2.0F);
            tsf_channel_set_pitchwheel(font, ch, 8192);
            tsf_channel_set_sustain(font, ch, 0);
            tsf_channel_set_tuning(font, ch, 0.0F);
            volume[c] = kGmDefaultVolume;
            expression[c] = static_cast<int>(kMidiMax);
            modulation[c] = 0;
            vibrato[c] = 0.0F;
            bank_msb[c] = 0;
            bank_lsb[c] = 0;
            ApplyVolume(ch);
        }
    }

    const DlsPresetExtras* ExtrasOf(int preset) const
    {
        if (preset < 0 || static_cast<std::size_t>(preset) >= extras.size() ||
            !extras[static_cast<std::size_t>(preset)])
            return nullptr;
        return &*extras[static_cast<std::size_t>(preset)];
    }

    void Dispatch(const tml_message& m, bool sound)
    {
        const int ch = m.channel;
        const auto c = static_cast<std::size_t>(ch);
        switch (m.type) {
        case TML_NOTE_ON:
            if (!sound)
                break;
            if (m.velocity == 0) {
                tsf_channel_note_off(font, ch, m.key);
                break;
            }
            {
                const float velocity = static_cast<float>(m.velocity) / kMidiMax;
                const unsigned int first = font->voicePlayIndex;
                const int preset = tsf_channel_get_preset_index(font, ch);
                tsf_channel_note_on(font, ch, m.key, velocity);
                // TinySoundFont applied 20 log10(velocity); DLS wants 40 log10. Then the preset's trim.
                float extra = voicing.dls_curves ? 20.0F * std::log10(velocity) : 0.0F;
                if (preset >= 0 && static_cast<std::size_t>(preset) < trims.size())
                    extra += trims[static_cast<std::size_t>(preset)][static_cast<std::size_t>(m.key & 0x7F)];
                // DLS's velocity -> attack time connection: the attack scaled by 2^(scale * velocity / 128 / 1200).
                const DlsPresetExtras* dls = ExtrasOf(preset);
                const float attack_scale =
                    dls && dls->velocity_attack_tc != 0.0F
                        ? std::exp2(dls->velocity_attack_tc * static_cast<float>(m.velocity) / 128.0F / 1200.0F)
                        : 1.0F;
                for (int i = 0; i < font->voiceNum; ++i) {
                    tsf_voice& v = font->voices[i];
                    if (v.playingPreset == -1 || v.playIndex != first)
                        continue;
                    v.noteGainDB += extra;
                    if (dls && v.region) {
                        const std::ptrdiff_t region = v.region - font->presets[preset].regions;
                        if (region >= 0 && static_cast<std::size_t>(region) < dls->region_attenuation_db.size())
                            v.noteGainDB -= dls->region_attenuation_db[static_cast<std::size_t>(region)];
                    }
                    if (attack_scale != 1.0F && v.ampenv.segment == TSF_SEGMENT_ATTACK) {
                        v.ampenv.samplesUntilNextSegment = std::max(
                            1, static_cast<int>(static_cast<float>(v.ampenv.samplesUntilNextSegment) * attack_scale));
                        v.ampenv.slope = 1.0F / static_cast<float>(v.ampenv.samplesUntilNextSegment);
                    }
                }
            }
            break;
        case TML_NOTE_OFF:
            if (sound)
                tsf_channel_note_off(font, ch, m.key);
            break;
        case TML_PROGRAM_CHANGE:
            tsf_channel_set_presetnumber(font, ch, m.program, ch == kDrumChannel ? 1 : 0);
            break;
        case TML_PITCH_BEND:
            tsf_channel_set_pitchwheel(font, ch, m.pitch_bend);
            break;
        case TML_CONTROL_CHANGE:
            switch (m.control) {
            case kControlVolume:
                volume[c] = m.control_value;
                ApplyVolume(ch);
                break;
            case kControlExpression:
                expression[c] = m.control_value;
                ApplyVolume(ch);
                break;
            case kControlVolumeLsb:
            case kControlExpressionLsb:
                break; // 7-bit like the Microsoft synthesizer
            case kControlModulation:
                modulation[c] = m.control_value;
                break;
            case kControlBankMsb:
            case kControlBankLsb:
                // The banks are numbered by their MSB (LSB 0) in both banks; TinySoundFont would read MSB then LSB
                // 0 as bank MSB * 128 and fall back to bank 0.
                (m.control == kControlBankMsb ? bank_msb : bank_lsb)[c] = m.control_value;
                tsf_channel_set_bank(font, ch, bank_lsb[c] ? (bank_msb[c] << 7) | bank_lsb[c] : bank_msb[c]);
                break;
            case kControlResetAll:
                tsf_channel_midi_control(font, ch, m.control, m.control_value); // tuning back to 0
                expression[c] = static_cast<int>(kMidiMax);
                modulation[c] = 0;
                vibrato[c] = 0.0F;
                ApplyVolume(ch);
                break;
            default:
                tsf_channel_midi_control(font, ch, m.control, m.control_value);
                break;
            }
            break;
        default:
            break;
        }
    }

    // The mod wheel's vibrato (TinySoundFont leaves CC 1 alone; DLS sends it to the pitch through an LFO): an LFO per
    // channel, its depth from CC 1, added to the channel's own tuning. A DLS bank gives each instrument its own LFO
    // rate and depth; a SoundFont takes the voicing's.
    void ApplyVibrato(double block_ms)
    {
        constexpr double kTwoPi = 6.28318530717958647692;
        constexpr float kCentsPerSemitone = 100.0F;
        for (int ch = 0; ch < kChannels; ++ch) {
            const auto c = static_cast<std::size_t>(ch);
            const DlsPresetExtras* dls = ExtrasOf(tsf_channel_get_preset_index(font, ch));
            const double hz = dls ? dls->lfo_hz : voicing.vibrato_hz;
            const float cents = dls ? dls->modwheel_cents : voicing.modwheel_cents;
            lfo_phase[c] = std::fmod(lfo_phase[c] + kTwoPi * hz * block_ms / kMillisecondsPerSecond, kTwoPi);
            if (modulation[c] == 0 && vibrato[c] == 0.0F)
                continue;
            const auto wave = static_cast<float>(std::sin(lfo_phase[c]));
            const float offset = cents / kCentsPerSemitone * static_cast<float>(modulation[c]) / kMidiMax * wave;
            tsf_channel_set_tuning(font, ch, tsf_channel_get_tuning(font, ch) - vibrato[c] + offset);
            vibrato[c] = offset;
        }
    }

    // One block at the render rate into `out` (interleaved stereo, kBlockFrames frames).
    void RenderBlock(float* out)
    {
        const double block_ms = kBlockFrames * kMillisecondsPerSecond / voicing.render_rate;
        while (next && next->time <= song_ms) {
            Dispatch(*next, true);
            next = next->next;
        }
        song_ms += block_ms;
        ApplyVibrato(block_ms);
        tsf_render_float(font, out, kBlockFrames, 0);
        if (voicing.reverb_wet <= 0.0F)
            return;
        // The Microsoft synthesizer's reverb takes the whole mix, whatever CC 91 says (measured).
        for (int i = 0; i < kBlockFrames; ++i)
            reverb_in[static_cast<std::size_t>(i)] = 0.5F * (out[2 * i] + out[2 * i + 1]);
        reverb.Process(reverb_in.data(), out, kBlockFrames, voicing.reverb_wet);
    }

    // Renders one block and appends it at the output rate to `pending`.
    void Produce(int rate)
    {
        RenderBlock(dry.data());
        if (rate == 2 * voicing.render_rate) {
            std::array<float, 4> two{};
            for (int i = 0; i < kBlockFrames; ++i) {
                upsampler.Push(dry[static_cast<std::size_t>(2 * i)], dry[static_cast<std::size_t>(2 * i + 1)],
                               two.data());
                pending.insert(pending.end(), two.begin(), two.end());
            }
            return;
        }
        // Any other ratio: linear interpolation.
        const double step = static_cast<double>(voicing.render_rate) / rate;
        for (int i = 0; i < kBlockFrames; ++i) {
            const float left = dry[static_cast<std::size_t>(2 * i)];
            const float right = dry[static_cast<std::size_t>(2 * i + 1)];
            while (resample_phase < 1.0) {
                const auto t = static_cast<float>(resample_phase);
                pending.push_back(last_frame[0] + (left - last_frame[0]) * t);
                pending.push_back(last_frame[1] + (right - last_frame[1]) * t);
                resample_phase += step;
            }
            resample_phase -= 1.0;
            last_frame = {left, right};
        }
    }
};

SoundFontVoicing GmDlsVoicing()
{
    SoundFontVoicing voicing;
    voicing.gain_db = -1.0F; // measured: the 7 songs as loud as the Microsoft synthesizer made them with gm.dls
    voicing.preset_trims = {};
    voicing.key_trims = {};
    return voicing;
}

SoundFontSynthesizer::SoundFontSynthesizer(std::unique_ptr<State> state) : state_(std::move(state)) {}

SoundFontSynthesizer::~SoundFontSynthesizer() = default;

std::shared_ptr<SoundFontSynthesizer> SoundFontSynthesizer::Create(std::span<const std::uint8_t> soundfont,
                                                                   const SoundFontVoicing& voicing)
{
    if (soundfont.empty())
        return nullptr;
    // A DLS collection (the player's gm.dls) becomes a SoundFont in memory first; TinySoundFont copies what it keeps.
    DlsConversion dls;
    if (IsDls(soundfont)) {
        dls = SoundFontFromDls(soundfont);
        if (dls.soundfont.empty())
            return nullptr;
        soundfont = dls.soundfont;
    }
    tsf* font = tsf_load_memory(soundfont.data(), static_cast<int>(soundfont.size()));
    if (!font)
        return nullptr;
    auto state = std::make_unique<State>();
    state->font = font;
    state->voicing = voicing;
    if (!dls.extras.empty()) {
        state->extras.resize(static_cast<std::size_t>(tsf_get_presetcount(font)));
        for (const DlsPresetExtras& e : dls.extras) {
            const int index = tsf_get_presetindex(font, e.bank, e.program);
            if (index >= 0)
                state->extras[static_cast<std::size_t>(index)] = e;
        }
    }
    tsf_set_output(font, TSF_STEREO_INTERLEAVED, voicing.render_rate, voicing.gain_db);
    tsf_set_max_voices(font, voicing.max_voices);
    state->dry.assign(2 * kBlockFrames, 0.0F);
    state->reverb_in.assign(kBlockFrames, 0.0F);
    state->trims.assign(static_cast<std::size_t>(tsf_get_presetcount(font)), {});
    for (const PresetTrim& trim : voicing.preset_trims) {
        const int index = tsf_get_presetindex(font, trim.bank, trim.program);
        if (index >= 0)
            state->trims[static_cast<std::size_t>(index)].fill(trim.db);
    }
    // A drum kit's key trims are its instruments, one each. An instrument's are points of a curve over its range: the
    // keys between two points take the line between them, the keys beyond the ends the end's value.
    std::vector<std::vector<std::pair<int, float>>> curves(state->trims.size());
    for (const KeyTrim& trim : voicing.key_trims) {
        const int index = tsf_get_presetindex(font, trim.bank, trim.program);
        if (index < 0 || trim.key < 0 || trim.key >= 128)
            continue;
        if (trim.bank == kDrumBank)
            state->trims[static_cast<std::size_t>(index)][static_cast<std::size_t>(trim.key)] += trim.db;
        else
            curves[static_cast<std::size_t>(index)].emplace_back(trim.key, trim.db);
    }
    for (std::size_t index = 0; index < curves.size(); ++index) {
        auto& points = curves[index];
        if (points.empty())
            continue;
        std::sort(points.begin(), points.end());
        std::size_t next = 0;
        for (int key = 0; key < 128; ++key) {
            while (next < points.size() && points[next].first < key)
                ++next;
            float db = 0.0F;
            if (next == 0)
                db = points.front().second;
            else if (next == points.size())
                db = points.back().second;
            else {
                const auto& [k0, d0] = points[next - 1];
                const auto& [k1, d1] = points[next];
                db = d0 + (d1 - d0) * static_cast<float>(key - k0) / static_cast<float>(k1 - k0);
            }
            state->trims[index][static_cast<std::size_t>(key)] += db;
        }
    }
    state->reverb.Configure(voicing.render_rate, voicing.reverb_seconds, voicing.reverb_damping);
    state->ResetChannels();
    return std::shared_ptr<SoundFontSynthesizer>(new SoundFontSynthesizer(std::move(state)));
}

bool SoundFontSynthesizer::Start(std::span<const std::uint8_t> midi, double from_seconds)
{
    tml_message* song = tml_load_memory(midi.data(), static_cast<int>(midi.size()));
    std::lock_guard lock(state_->mutex);
    if (state_->song)
        tml_free(state_->song);
    state_->song = song;
    state_->next = song;
    state_->ResetChannels();
    state_->song_ms = std::max(0.0, from_seconds * kMillisecondsPerSecond);
    // Joining a tune that has been playing (the bank arrived late): its settings so far, without the notes.
    while (state_->next && state_->next->time < state_->song_ms) {
        state_->Dispatch(*state_->next, false);
        state_->next = state_->next->next;
    }
    return song != nullptr;
}

void SoundFontSynthesizer::Halt()
{
    std::lock_guard lock(state_->mutex);
    state_->next = nullptr;
    tsf_note_off_all(state_->font);
}

void SoundFontSynthesizer::MixInto(std::span<float> out, int rate)
{
    std::lock_guard lock(state_->mutex);
    State& s = *state_;
    std::size_t done = 0;
    float peak = s.peak;
    while (done < out.size()) {
        if (s.pending_at >= s.pending.size()) {
            s.pending.clear();
            s.pending_at = 0;
            s.Produce(rate);
        }
        const std::size_t n = std::min(out.size() - done, s.pending.size() - s.pending_at);
        for (std::size_t i = 0; i < n; ++i) {
            const float sample = s.pending[s.pending_at + i];
            out[done + i] += sample;
            peak = std::max(peak, std::fabs(sample));
        }
        done += n;
        s.pending_at += n;
    }
    s.peak = peak;
}

float SoundFontSynthesizer::TakePeak()
{
    std::lock_guard lock(state_->mutex);
    const float peak = state_->peak;
    state_->peak = 0.0F;
    return peak;
}

} // namespace verity::audio
