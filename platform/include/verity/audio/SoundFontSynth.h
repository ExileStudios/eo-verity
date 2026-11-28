// The music synthesizer: Standard MIDI Files played through a SoundFont (TinySoundFont, MIT), voiced to sound as
// the original did through DirectMusic's default port, the Microsoft Software Synthesizer with gm.dls.
//
// What follows the Microsoft synthesizer (measured against it, docs/client/ADAPTATIONS.md, music): it renders at
// 22050 Hz (the default port's rate), its velocity, volume (CC 7) and expression (CC 11) curves are the DLS ones
// (gain falls with the square of each), every channel starts at GM's defaults (volume 100), one reverb takes the
// whole mix whatever CC 91 says, the mod wheel (CC 1) adds vibrato, and the mix is scaled to the level DirectMusic
// played at. gm.dls itself is
// Microsoft's and is never used; the bank is GeneralUser GS (its licence ships beside it).
#pragma once

#include <verity/audio/Music.h>

#include <cstdint>
#include <memory>
#include <span>

namespace verity::audio {

// A level offset for every note of a preset (bank as TinySoundFont numbers it: 128 for drum kits), and on top of it
// one for a key: in a drum kit that key's instrument; in an instrument a point of a curve over its keys (the keys
// between two points take the line between them, the keys beyond the ends the end's value).
struct PresetTrim {
    int bank = 0;
    int program = 0;
    float db = 0.0F;
};
struct KeyTrim {
    int bank = 0;
    int program = 0;
    int key = 0;
    float db = 0.0F;
};

// GeneralUser GS against the Microsoft synthesizer: each preset the game's music plays, and each drum key, at the
// loudness gm.dls gave it (measured note by note; GeneralUserVoicing.cpp).
std::span<const PresetTrim> GeneralUserPresetTrims();
std::span<const KeyTrim> GeneralUserKeyTrims();

struct SoundFontVoicing {
    int render_rate = 22050;      // Hz; the result is resampled to the mixer's rate
    float gain_db = -5.7F;        // the whole mix: the game's songs as loud as the Microsoft synthesizer made them
    bool dls_curves = true;       // squared velocity, volume and expression; false: TinySoundFont's own curves
    float reverb_wet = 0.027F;    // the reverb's share of the whole mix (0 turns the reverb off)
    float reverb_seconds = 0.9F;  // decay to -60 dB
    float reverb_damping = 0.85F; // 0..1, high frequencies lost per pass
    float modwheel_cents = 50.0F; // vibrato depth at CC 1 = 127
    float vibrato_hz = 6.0F;
    int max_voices = 64;
    std::span<const PresetTrim> preset_trims = GeneralUserPresetTrims();
    std::span<const KeyTrim> key_trims = GeneralUserKeyTrims();
};

// The voicing for the player's own gm.dls (DlsSoundFont.h): its instruments are the original's, so no trims; the
// mod wheel's depth and LFO come from each instrument.
SoundFontVoicing GmDlsVoicing();

class SoundFontSynthesizer final : public Synthesizer {
public:
    // nullptr when the bytes are neither a SoundFont nor a DLS collection (which is converted in memory).
    static std::shared_ptr<SoundFontSynthesizer> Create(std::span<const std::uint8_t> soundfont,
                                                        const SoundFontVoicing& voicing = {});
    ~SoundFontSynthesizer() override;
    SoundFontSynthesizer(const SoundFontSynthesizer&) = delete;
    SoundFontSynthesizer& operator=(const SoundFontSynthesizer&) = delete;

    bool Start(std::span<const std::uint8_t> midi, double from_seconds) override;
    void Halt() override;
    void MixInto(std::span<float> out, int rate) override;

    // The peak of the music this synthesizer added to the mix since the last call (for the tests).
    float TakePeak();

private:
    struct State;
    explicit SoundFontSynthesizer(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

} // namespace verity::audio
