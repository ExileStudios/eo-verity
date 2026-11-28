// A software mixer: the voices DirectSound mixed (the client's seven wave buffers) and the music synthesizer, mixed
// to 16-bit stereo at the output rate. The host's audio device pulls mixed frames from it.
#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace verity::audio {

// A decoded .wav: interleaved signed 16-bit samples.
struct Clip {
    int rate = 0;
    int channels = 0;
    std::vector<std::int16_t> samples;
    std::size_t Frames() const { return channels > 0 ? samples.size() / static_cast<std::size_t>(channels) : 0; }
};

// Parses a RIFF WAVE file of 8- or 16-bit PCM. Returns false for anything else.
bool DecodeWave(std::span<const std::uint8_t> bytes, Clip& clip);

// One playing sound. DirectSound semantics: the volume is an attenuation in hundredths of a decibel (0 = as
// recorded, -10000 = silent); a looping voice plays until stopped; a one-shot voice stops at its end.
class Voice {
public:
    explicit Voice(std::shared_ptr<const Clip> clip) : clip_(std::move(clip)) {}

    void Play(bool looping);
    void Stop();
    bool Playing() const;
    void SetVolume(long attenuation);
    // DirectSound's SetFrequency: the clip plays at `hertz` samples a second instead of its own rate (0: its own).
    void SetFrequency(long hertz);

    // Adds this voice to `out` (interleaved stereo at `rate`), advancing its position.
    void MixInto(std::span<float> out, int rate);

private:
    mutable std::mutex mutex_;
    std::shared_ptr<const Clip> clip_;
    double position_ = 0.0; // in source frames
    bool playing_ = false;
    bool looping_ = false;
    float gain_ = 1.0F;
    long frequency_ = 0;
};

// Something that renders into the mix each period (the music synthesizer).
class Source {
public:
    virtual ~Source() = default;
    virtual void MixInto(std::span<float> out, int rate) = 0;
};

class Mixer {
public:
    static constexpr int kOutputRate = 44100;
    static constexpr int kOutputChannels = 2;

    static Mixer& Instance();

    void Add(const std::shared_ptr<Voice>& voice);
    void Remove(const std::shared_ptr<Voice>& voice);
    void SetMusic(std::shared_ptr<Source> music);
    // The music's master volume (DirectMusic's GUID_PerfMasterVolume), in hundredths of a decibel; 0 is as rendered.
    void SetMusicVolume(long hundredths_of_db);

    // Fills `out` (interleaved stereo frames at kOutputRate) with the mix.
    void Render(std::span<std::int16_t> out);

private:
    std::mutex mutex_;
    std::vector<std::shared_ptr<Voice>> voices_;
    std::shared_ptr<Source> music_;
    std::vector<float> scratch_;
    std::vector<float> music_scratch_;
    float music_gain_ = 1.0F;
};

} // namespace verity::audio
