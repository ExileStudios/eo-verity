#include <verity/audio/Mixer.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace verity::audio {

namespace {

constexpr long kSilentAttenuation = -10000;
constexpr double kHundredthsPerDecibel = 100.0;
constexpr double kDecibelsPerAmplitudeDecade = 20.0;
constexpr float kSampleScale = 32768.0F;

std::uint16_t Read16(std::span<const std::uint8_t> b, std::size_t at)
{
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8));
}

std::uint32_t Read32(std::span<const std::uint8_t> b, std::size_t at)
{
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) |
           (static_cast<std::uint32_t>(b[at + 2]) << 16) | (static_cast<std::uint32_t>(b[at + 3]) << 24);
}

} // namespace

bool DecodeWave(std::span<const std::uint8_t> bytes, Clip& clip)
{
    constexpr std::size_t kRiffHeader = 12;
    constexpr std::size_t kChunkHeader = 8;
    constexpr std::uint16_t kFormatPcm = 1;
    if (bytes.size() < kRiffHeader || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        return false;
    int channels = 0;
    int rate = 0;
    int bits = 0;
    std::size_t at = kRiffHeader;
    while (at + kChunkHeader <= bytes.size()) {
        const std::uint32_t size = Read32(bytes, at + 4);
        const std::size_t body = at + kChunkHeader;
        if (body + size > bytes.size())
            return false;
        if (std::memcmp(bytes.data() + at, "fmt ", 4) == 0 && size >= 16) {
            if (Read16(bytes, body) != kFormatPcm)
                return false;
            channels = Read16(bytes, body + 2);
            rate = static_cast<int>(Read32(bytes, body + 4));
            bits = Read16(bytes, body + 14);
        } else if (std::memcmp(bytes.data() + at, "data", 4) == 0) {
            if (channels <= 0 || rate <= 0 || (bits != 8 && bits != 16))
                return false;
            clip.rate = rate;
            clip.channels = channels;
            clip.samples.clear();
            if (bits == 8)
                for (std::size_t i = 0; i < size; ++i)
                    clip.samples.push_back(static_cast<std::int16_t>((bytes[body + i] - 128) << 8));
            else
                for (std::size_t i = 0; i + 1 < size; i += 2)
                    clip.samples.push_back(static_cast<std::int16_t>(Read16(bytes, body + i)));
            return true;
        }
        at = body + size + (size & 1U);
    }
    return false;
}

void Voice::Play(bool looping)
{
    std::lock_guard lock(mutex_);
    if (!playing_)
        position_ = position_ >= static_cast<double>(clip_->Frames()) ? 0.0 : position_;
    playing_ = true;
    looping_ = looping;
}

void Voice::Stop()
{
    std::lock_guard lock(mutex_);
    playing_ = false;
}

bool Voice::Playing() const
{
    std::lock_guard lock(mutex_);
    return playing_;
}

void Voice::SetVolume(long attenuation)
{
    std::lock_guard lock(mutex_);
    attenuation = std::clamp(attenuation, kSilentAttenuation, 0L);
    gain_ = attenuation <= kSilentAttenuation
                ? 0.0F
                : static_cast<float>(std::pow(10.0, static_cast<double>(attenuation) / kHundredthsPerDecibel /
                                                        kDecibelsPerAmplitudeDecade));
}

void Voice::SetFrequency(long hertz)
{
    std::lock_guard lock(mutex_);
    frequency_ = std::max(hertz, 0L);
}

void Voice::MixInto(std::span<float> out, int rate)
{
    std::lock_guard lock(mutex_);
    if (!playing_ || clip_->Frames() == 0)
        return;
    const double step = static_cast<double>(frequency_ > 0 ? frequency_ : clip_->rate) / rate;
    const std::size_t frames = clip_->Frames();
    for (std::size_t i = 0; i + 1 < out.size(); i += 2) {
        if (position_ >= static_cast<double>(frames)) {
            if (!looping_) {
                playing_ = false;
                return;
            }
            position_ -= static_cast<double>(frames);
        }
        const std::size_t frame = static_cast<std::size_t>(position_);
        const std::size_t base = frame * static_cast<std::size_t>(clip_->channels);
        const float left = clip_->samples[base] / kSampleScale;
        const float right = clip_->channels > 1 ? clip_->samples[base + 1] / kSampleScale : left;
        out[i] += left * gain_;
        out[i + 1] += right * gain_;
        position_ += step;
    }
}

Mixer& Mixer::Instance()
{
    static Mixer mixer;
    return mixer;
}

void Mixer::Add(const std::shared_ptr<Voice>& voice)
{
    std::lock_guard lock(mutex_);
    if (std::find(voices_.begin(), voices_.end(), voice) == voices_.end())
        voices_.push_back(voice);
}

void Mixer::Remove(const std::shared_ptr<Voice>& voice)
{
    std::lock_guard lock(mutex_);
    voices_.erase(std::remove(voices_.begin(), voices_.end(), voice), voices_.end());
}

void Mixer::SetMusic(std::shared_ptr<Source> music)
{
    std::lock_guard lock(mutex_);
    music_ = std::move(music);
}

void Mixer::SetMusicVolume(long hundredths_of_db)
{
    // DirectMusic's master volume runs from -200 dB to +20 dB.
    constexpr long kLowest = -20000;
    constexpr long kHighest = 2000;
    constexpr double kHundredthsPerAmplitudeDecade = 2000.0;
    hundredths_of_db = std::clamp(hundredths_of_db, kLowest, kHighest);
    std::lock_guard lock(mutex_);
    music_gain_ =
        hundredths_of_db == 0
            ? 1.0F
            : static_cast<float>(std::pow(10.0, static_cast<double>(hundredths_of_db) / kHundredthsPerAmplitudeDecade));
}

void Mixer::Render(std::span<std::int16_t> out)
{
    std::lock_guard lock(mutex_);
    scratch_.assign(out.size(), 0.0F);
    for (const auto& voice : voices_)
        voice->MixInto(scratch_, kOutputRate);
    if (music_ && music_gain_ == 1.0F) {
        music_->MixInto(scratch_, kOutputRate);
    } else if (music_) {
        music_scratch_.assign(out.size(), 0.0F);
        music_->MixInto(music_scratch_, kOutputRate);
        for (std::size_t i = 0; i < out.size(); ++i)
            scratch_[i] += music_scratch_[i] * music_gain_;
    }
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<std::int16_t>(std::clamp(scratch_[i], -1.0F, 32767.0F / kSampleScale) * kSampleScale);
}

} // namespace verity::audio
