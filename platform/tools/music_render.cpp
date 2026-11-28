// Renders a Standard MIDI File through the client's music synthesizer (SoundFontSynth.h) to a 16-bit stereo WAV at
// the mixer's rate, as the game plays it. For voicing the synthesizer against a reference recording.
//
// Usage: verity_music_render BANK.sf2|BANK.dls SONG.mid OUT.wav [--seconds S] [--rate HZ] [--gain DB]
//                           [--curves dls|tsf] [--reverb WET,SECONDS,DAMPING] [--vibrato CENTS,HZ] [--trims FILE]
//                           [--voices N]
// A DLS bank (a gm.dls, read where it is and never copied) starts from GmDlsVoicing(); the flags override it.
#include <verity/audio/DlsSoundFont.h>
#include <verity/audio/Mixer.h>
#include <verity/audio/SoundFontSynth.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> ReadAll(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void Put32(std::ofstream& out, std::uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        out.put(static_cast<char>((value >> (8 * i)) & 0xFFU));
}

void Put16(std::ofstream& out, std::uint16_t value)
{
    out.put(static_cast<char>(value & 0xFFU));
    out.put(static_cast<char>(value >> 8));
}

bool WriteWave(const char* path, const std::vector<std::int16_t>& samples, int rate)
{
    std::ofstream out(path, std::ios::binary);
    if (!out)
        return false;
    const auto data = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    out.write("RIFF", 4);
    Put32(out, 36 + data);
    out.write("WAVEfmt ", 8);
    Put32(out, 16);
    Put16(out, 1);
    Put16(out, 2);
    Put32(out, static_cast<std::uint32_t>(rate));
    Put32(out, static_cast<std::uint32_t>(rate * 4));
    Put16(out, 4);
    Put16(out, 16);
    out.write("data", 4);
    Put32(out, data);
    for (const std::int16_t s : samples)
        Put16(out, static_cast<std::uint16_t>(s));
    return static_cast<bool>(out);
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: verity_music_render BANK.sf2 SONG.mid OUT.wav [--seconds S] [--rate HZ] "
                             "[--gain DB] [--curves dls|tsf] [--reverb WET,SECONDS,DAMPING] [--vibrato CENTS,HZ] "
                             "[--voices N]\n");
        return 2;
    }
    const std::vector<std::uint8_t> bank = ReadAll(argv[1]);
    verity::audio::SoundFontVoicing voicing =
        verity::audio::IsDls(bank) ? verity::audio::GmDlsVoicing() : verity::audio::SoundFontVoicing{};
    std::vector<verity::audio::PresetTrim> preset_trims;
    std::vector<verity::audio::KeyTrim> key_trims;
    double seconds = 40.0;
    for (int i = 4; i + 1 < argc; i += 2) {
        const std::string flag = argv[i];
        const char* value = argv[i + 1];
        if (flag == "--seconds")
            seconds = std::atof(value);
        else if (flag == "--rate")
            voicing.render_rate = std::atoi(value);
        else if (flag == "--gain")
            voicing.gain_db = static_cast<float>(std::atof(value));
        else if (flag == "--curves")
            voicing.dls_curves = std::strcmp(value, "tsf") != 0;
        else if (flag == "--reverb") {
            float wet = 0.0F;
            float decay = 1.0F;
            float damping = 0.3F;
            if (std::sscanf(value, "%f,%f,%f", &wet, &decay, &damping) < 1)
                return 2;
            voicing.reverb_wet = wet;
            voicing.reverb_seconds = decay;
            voicing.reverb_damping = damping;
        } else if (flag == "--vibrato") {
            if (std::sscanf(value, "%f,%f", &voicing.modwheel_cents, &voicing.vibrato_hz) != 2)
                return 2;
        } else if (flag == "--trims") {
            // Lines "BANK PROGRAM DB" (a preset) or "BANK PROGRAM KEY DB" (one key); "none" for no trims.
            preset_trims.clear();
            key_trims.clear();
            std::ifstream file(value);
            std::string line;
            while (std::getline(file, line)) {
                float a = 0.0F;
                float b = 0.0F;
                float c = 0.0F;
                float d = 0.0F;
                const int n = std::sscanf(line.c_str(), "%f %f %f %f", &a, &b, &c, &d);
                if (n == 3)
                    preset_trims.push_back({static_cast<int>(a), static_cast<int>(b), c});
                else if (n == 4)
                    key_trims.push_back({static_cast<int>(a), static_cast<int>(b), static_cast<int>(c), d});
            }
            voicing.preset_trims = preset_trims;
            voicing.key_trims = key_trims;
        } else if (flag == "--voices")
            voicing.max_voices = std::atoi(value);
        else {
            std::fprintf(stderr, "unknown option %s\n", flag.c_str());
            return 2;
        }
    }
    const std::vector<std::uint8_t> file = ReadAll(argv[2]);
    const std::span<const std::uint8_t> song = verity::audio::StandardMidiFile(file);
    const auto synthesizer = verity::audio::SoundFontSynthesizer::Create(bank, voicing);
    if (!synthesizer) {
        std::fprintf(stderr, "%s is not a SoundFont or a DLS collection\n", argv[1]);
        return 1;
    }
    const double length = std::min(seconds, verity::audio::MidiDurationSeconds(song) + 1.0);
    if (length <= 0 || !synthesizer->Start(song, 0.0)) {
        std::fprintf(stderr, "%s is not a MIDI file\n", argv[2]);
        return 1;
    }
    constexpr int kRate = verity::audio::Mixer::kOutputRate;
    constexpr std::size_t kPeriod = 1024;
    const auto frames = static_cast<std::size_t>(length * kRate);
    std::vector<std::int16_t> samples;
    samples.reserve(frames * 2);
    std::vector<float> mix(kPeriod * 2);
    float peak = 0.0F;
    for (std::size_t done = 0; done < frames; done += kPeriod) {
        std::fill(mix.begin(), mix.end(), 0.0F);
        synthesizer->MixInto(mix, kRate);
        const std::size_t n = std::min(kPeriod, frames - done) * 2;
        for (std::size_t i = 0; i < n; ++i) {
            peak = std::max(peak, std::fabs(mix[i]));
            samples.push_back(static_cast<std::int16_t>(std::lround(std::clamp(mix[i], -1.0F, 1.0F) * 32767.0F)));
        }
    }
    if (!WriteWave(argv[3], samples, kRate))
        return 1;
    std::printf("%s: %.1f s, peak %.3f\n", argv[3], static_cast<double>(frames) / kRate, static_cast<double>(peak));
    return 0;
}
