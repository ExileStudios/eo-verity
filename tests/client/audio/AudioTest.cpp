#include <verity/audio/DlsSoundFont.h>
#include <verity/audio/Mixer.h>
#include <verity/audio/Music.h>
#include <verity/audio/SoundFontSynth.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

void Put(std::vector<std::uint8_t>& out, std::initializer_list<int> bytes)
{
    for (const int b : bytes)
        out.push_back(static_cast<std::uint8_t>(b));
}

// One track at 96 ticks per quarter note: tempo 1,000,000 us per quarter, a note on at 0 and off at tick 192.
std::vector<std::uint8_t> TwoSecondMidi()
{
    std::vector<std::uint8_t> midi;
    Put(midi, {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 96});
    std::vector<std::uint8_t> track;
    Put(track, {0x00, 0xFF, 0x51, 0x03, 0x0F, 0x42, 0x40}); // tempo
    Put(track, {0x00, 0x90, 60, 100});                      // note on
    Put(track, {0x81, 0x40, 0x80, 60, 0});                  // delta 192, note off
    Put(track, {0x00, 0xFF, 0x2F, 0x00});                   // end of track
    Put(midi, {'M', 'T', 'r', 'k', 0, 0, 0, static_cast<int>(track.size())});
    midi.insert(midi.end(), track.begin(), track.end());
    return midi;
}

} // namespace

TEST_CASE("MIDI length follows the tempo map")
{
    const std::vector<std::uint8_t> midi = TwoSecondMidi();
    CHECK(verity::audio::MidiDurationSeconds(midi) == doctest::Approx(2.0));
    const std::vector<std::uint8_t> junk{1, 2, 3};
    CHECK(verity::audio::MidiDurationSeconds(junk) < 0);
}

TEST_CASE("A RIFF MIDI file plays its data chunk")
{
    const std::vector<std::uint8_t> midi = TwoSecondMidi();
    std::vector<std::uint8_t> rmid;
    const int riff = static_cast<int>(4 + 8 + midi.size());
    Put(rmid, {'R', 'I', 'F', 'F', riff & 0xFF, riff >> 8, 0, 0, 'R', 'M', 'I', 'D'});
    const int data = static_cast<int>(midi.size());
    Put(rmid, {'d', 'a', 't', 'a', data & 0xFF, data >> 8, 0, 0});
    rmid.insert(rmid.end(), midi.begin(), midi.end());
    const auto inner = verity::audio::StandardMidiFile(rmid);
    REQUIRE(inner.size() == midi.size());
    CHECK(verity::audio::MidiDurationSeconds(inner) == doctest::Approx(2.0));
    CHECK(verity::audio::StandardMidiFile(midi).size() == midi.size());
    const std::vector<std::uint8_t> junk{'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E'};
    CHECK(verity::audio::StandardMidiFile(junk).empty());
}

TEST_CASE("A synthesizer attached while a tune plays joins it where it has got to")
{
    struct Recorder final : verity::audio::Synthesizer {
        double from = -1.0;
        std::size_t bytes = 0;
        bool Start(std::span<const std::uint8_t> midi, double from_seconds) override
        {
            bytes = midi.size();
            from = from_seconds;
            return true;
        }
        void Halt() override {}
        void MixInto(std::span<float>, int) override {}
    };
    auto& music = verity::audio::Music::Instance();
    const std::vector<std::uint8_t> midi = TwoSecondMidi();
    REQUIRE(music.Play(midi));
    auto recorder = std::make_shared<Recorder>();
    music.AttachSynthesizer(recorder);
    CHECK(recorder->bytes == midi.size());
    CHECK(recorder->from >= 0.0);
    CHECK(recorder->from < 2.0);
    REQUIRE(music.Play(midi));
    CHECK(recorder->from == 0.0); // a tune started after the attach starts at its beginning
    music.Stop();
    music.AttachSynthesizer(nullptr);
}

TEST_CASE("The music synthesizer refuses what is not a SoundFont")
{
    const std::vector<std::uint8_t> junk{'R', 'I', 'F', 'F', 4, 0, 0, 0, 's', 'f', 'b', 'k'};
    CHECK(verity::audio::SoundFontSynthesizer::Create(junk) == nullptr);
    CHECK(verity::audio::SoundFontSynthesizer::Create({}) == nullptr);
}

namespace {

void Put32(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    for (int shift = 0; shift < 32; shift += 8)
        out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void Put16(std::vector<std::uint8_t>& out, std::uint16_t value)
{
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
}

std::vector<std::uint8_t> Chunk(const char* id, const std::vector<std::uint8_t>& body)
{
    std::vector<std::uint8_t> out(id, id + 4);
    Put32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    if (body.size() % 2 != 0)
        out.push_back(0);
    return out;
}

std::vector<std::uint8_t> List(const char* id, const char* type, const std::vector<std::vector<std::uint8_t>>& parts)
{
    std::vector<std::uint8_t> body(type, type + 4);
    for (const auto& part : parts)
        body.insert(body.end(), part.begin(), part.end());
    return Chunk(id, body);
}

// A DLS Level 1 collection of one instrument (bank 0, program 0): one region over every key, its wave a looped
// square wave at 22050 Hz, unity note 69, and an art1 volume envelope with a 1 s release.
std::vector<std::uint8_t> TinyDls()
{
    std::vector<std::uint8_t> insh;
    Put32(insh, 1);
    Put32(insh, 0);
    Put32(insh, 0);
    std::vector<std::uint8_t> rgnh;
    Put16(rgnh, 0);
    Put16(rgnh, 127);
    Put16(rgnh, 0);
    Put16(rgnh, 127);
    Put16(rgnh, 0);
    Put16(rgnh, 0);
    std::vector<std::uint8_t> wlnk;
    Put16(wlnk, 0);
    Put16(wlnk, 0);
    Put32(wlnk, 1);
    Put32(wlnk, 0);
    std::vector<std::uint8_t> wsmp;
    Put32(wsmp, 20);
    Put16(wsmp, 69);
    Put16(wsmp, 0);
    Put32(wsmp, 0);
    Put32(wsmp, 0);
    Put32(wsmp, 1);
    Put32(wsmp, 16);
    Put32(wsmp, 0);
    Put32(wsmp, 0);
    Put32(wsmp, 1000);
    std::vector<std::uint8_t> art1;
    Put32(art1, 8);
    Put32(art1, 1);
    Put16(art1, 0);      // no source
    Put16(art1, 0);      // no control
    Put16(art1, 0x0209); // EG1 release time
    Put16(art1, 0);
    Put32(art1, 0); // 0 timecents: 1 s
    std::vector<std::uint8_t> fmt;
    Put16(fmt, 1);
    Put16(fmt, 1);
    Put32(fmt, 22050);
    Put32(fmt, 44100);
    Put16(fmt, 2);
    Put16(fmt, 16);
    std::vector<std::uint8_t> data;
    for (int i = 0; i < 1000; ++i)
        Put16(data, static_cast<std::uint16_t>((i / 25) % 2 != 0 ? 12000 : -12000)); // 441 Hz
    const auto wave = List("LIST", "wave", {Chunk("fmt ", fmt), Chunk("data", data)});
    std::vector<std::uint8_t> ptbl;
    Put32(ptbl, 8);
    Put32(ptbl, 1);
    Put32(ptbl, 0);
    std::vector<std::uint8_t> colh;
    Put32(colh, 1);
    const auto region = List("LIST", "rgn ", {Chunk("rgnh", rgnh), Chunk("wsmp", wsmp), Chunk("wlnk", wlnk)});
    const auto instrument =
        List("LIST", "ins ",
             {Chunk("insh", insh), List("LIST", "lrgn", {region}), List("LIST", "lart", {Chunk("art1", art1)})});
    return List(
        "RIFF", "DLS ",
        {Chunk("colh", colh), List("LIST", "lins", {instrument}), Chunk("ptbl", ptbl), List("LIST", "wvpl", {wave})});
}

// The loudest sample of the first half second of the two-second tune.
float Loudest(verity::audio::Synthesizer& synthesizer)
{
    const std::vector<std::uint8_t> midi = TwoSecondMidi();
    REQUIRE(synthesizer.Start(midi, 0.0));
    std::vector<float> mix(1024 * 2);
    float peak = 0.0F;
    for (int done = 0; done < verity::audio::Mixer::kOutputRate / 2; done += 1024) {
        std::fill(mix.begin(), mix.end(), 0.0F);
        synthesizer.MixInto(mix, verity::audio::Mixer::kOutputRate);
        for (const float sample : mix)
            peak = std::max(peak, std::fabs(sample));
    }
    synthesizer.Halt();
    return peak;
}

} // namespace

TEST_CASE("A DLS collection becomes a SoundFont in memory and plays")
{
    const std::vector<std::uint8_t> dls = TinyDls();
    REQUIRE(verity::audio::IsDls(dls));
    const verity::audio::DlsConversion converted = verity::audio::SoundFontFromDls(dls);
    REQUIRE(!converted.soundfont.empty());
    REQUIRE(converted.extras.size() == 1);
    CHECK(converted.extras[0].region_attenuation_db.size() == 1);
    auto synthesizer = verity::audio::SoundFontSynthesizer::Create(dls, verity::audio::GmDlsVoicing());
    REQUIRE(synthesizer);
    CHECK(Loudest(*synthesizer) > 0.01F);
    std::vector<std::uint8_t> cut(dls.begin(), dls.begin() + 40);
    CHECK(verity::audio::SoundFontFromDls(cut).soundfont.empty());
}

// The player's own gm.dls, read where Windows keeps it, at run time only; it is never copied or kept. Skipped where
// there is none.
TEST_CASE("Windows' gm.dls converts and plays, when this machine has it")
{
#if defined(_WIN32)
    const char* windows = std::getenv("SystemRoot");
    std::ifstream file(std::string(windows ? windows : "C:\\Windows") + "\\System32\\drivers\\gm.dls",
                       std::ios::binary);
    if (!file) {
        MESSAGE("no gm.dls here; skipped");
        return;
    }
    const std::vector<std::uint8_t> dls{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    REQUIRE(verity::audio::IsDls(dls));
    const verity::audio::DlsConversion converted = verity::audio::SoundFontFromDls(dls);
    CHECK(converted.extras.size() > 200); // the General MIDI set and its drum kits
    auto synthesizer = verity::audio::SoundFontSynthesizer::Create(dls, verity::audio::GmDlsVoicing());
    REQUIRE(synthesizer);
    const float peak = Loudest(*synthesizer);
    CHECK(peak > 0.01F);
    CHECK(peak < 1.0F);
#else
    MESSAGE("not Windows; skipped");
#endif
}

TEST_CASE("A wave decodes and a one-shot voice stops at its end")
{
    std::vector<std::uint8_t> wave;
    Put(wave, {'R', 'I', 'F', 'F', 40, 0, 0, 0, 'W', 'A', 'V', 'E'});
    Put(wave, {'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0, 0x44, 0xAC, 0, 0, 0x88, 0x58, 1, 0, 2, 0, 16, 0});
    Put(wave, {'d', 'a', 't', 'a', 4, 0, 0, 0, 0x00, 0x40, 0x00, 0x40});
    auto clip = std::make_shared<verity::audio::Clip>();
    REQUIRE(verity::audio::DecodeWave(wave, *clip));
    CHECK(clip->rate == 44100);
    CHECK(clip->Frames() == 2);
    verity::audio::Voice voice(clip);
    voice.Play(false);
    std::vector<float> out(8, 0.0F);
    voice.MixInto(out, 44100);
    CHECK(out[0] == doctest::Approx(0.5));
    CHECK_FALSE(voice.Playing());
}

TEST_CASE("SetFrequency plays a clip at that many samples a second; 0 is its own rate")
{
    auto clip = std::make_shared<verity::audio::Clip>();
    clip->rate = 22050;
    clip->channels = 1;
    clip->samples = {1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000};
    verity::audio::Voice voice(clip);
    voice.Play(false);
    std::vector<float> own(4, 0.0F); // two output frames at 44100: half a source frame each
    voice.MixInto(own, 44100);
    CHECK(own[0] == doctest::Approx(1000 / 32768.0));
    CHECK(own[2] == doctest::Approx(1000 / 32768.0));
    voice.Stop();

    verity::audio::Voice faster(clip);
    faster.SetFrequency(88200); // twice the output rate: every second source frame
    faster.Play(false);
    std::vector<float> out(4, 0.0F);
    faster.MixInto(out, 44100);
    CHECK(out[0] == doctest::Approx(1000 / 32768.0));
    CHECK(out[2] == doctest::Approx(3000 / 32768.0));
    faster.SetFrequency(0);
    std::vector<float> back(2, 0.0F);
    faster.MixInto(back, 44100);
    CHECK(back[0] == doctest::Approx(5000 / 32768.0)); // its own rate again: half a frame on from frame 4
}

TEST_CASE("DirectSound volume is an attenuation in hundredths of a decibel")
{
    auto clip = std::make_shared<verity::audio::Clip>();
    clip->rate = 44100;
    clip->channels = 1;
    clip->samples = {16384, 16384};
    verity::audio::Voice voice(clip);
    voice.SetVolume(-600); // -6 dB
    voice.Play(true);
    std::vector<float> out(2, 0.0F);
    voice.MixInto(out, 44100);
    CHECK(out[0] == doctest::Approx(0.5 * 0.501187).epsilon(0.001));
    voice.SetVolume(-10000);
    std::vector<float> silent(2, 0.0F);
    voice.MixInto(silent, 44100);
    CHECK(silent[0] == 0.0F);
}
