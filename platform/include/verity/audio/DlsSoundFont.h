// A DLS Level 1 collection (the player's own Windows gm.dls) turned into a SoundFont 2 in memory, for the music
// synthesizer. Nothing is written anywhere: the result lives as long as the caller keeps it, and the synthesizer
// copies what it needs when it loads it.
//
// What carries over: every wave (16-bit PCM), every instrument as a preset (drum kits at bank 128, melodic ones at
// their bank's MSB), every region with its key and velocity range, its key group (exclusive class), its sample's
// unity note, fine tune and loop, and its articulation (the instrument's, or the region's own):
// - volume envelope (EG1): attack, decay, sustain, release, and key-number scaling of the decay;
// - pitch envelope (EG2): attack, decay, sustain, release, key scaling, and its depth on pitch;
// - the LFO: frequency and delay, its depth on pitch and on volume (as both SoundFont LFOs), and the pan.
// What a SoundFont cannot hold, or TinySoundFont misreads, comes back beside it for the synthesizer to apply itself:
// the mod wheel's depth on pitch (DLS's CC 1 -> pitch connection) with that instrument's LFO, the velocity's effect on
// attack time, and each region's gain (TinySoundFont reads initialAttenuation a tenth too small, up to 14.4 dB).
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace verity::audio {

// Per preset (bank as TinySoundFont numbers it: 128 for drum kits): what the synthesizer applies on top of the
// SoundFont.
struct DlsPresetExtras {
    int bank = 0;
    int program = 0;
    float modwheel_cents = 0.0F;              // vibrato depth at CC 1 = 127
    float lfo_hz = 5.0F;                      // the instrument's LFO
    float lfo_delay_seconds = 0.0F;           // from note on
    float velocity_attack_tc = 0.0F;          // attack timecents added at velocity 127 (scaled by velocity / 128)
    std::vector<float> region_attenuation_db; // each region's, in the preset's region order
};

struct DlsConversion {
    std::vector<std::uint8_t> soundfont; // empty when the input is not a DLS collection this reads
    std::vector<DlsPresetExtras> extras;
};

// True when the bytes are a RIFF DLS file.
bool IsDls(std::span<const std::uint8_t> bytes);

DlsConversion SoundFontFromDls(std::span<const std::uint8_t> dls);

} // namespace verity::audio
