// The music player behind the DirectMusic stand-in: one Standard MIDI File at a time.
//
// Playing() follows the file's own length (its tempo map and last event), as a DirectMusic segment stopped after its
// last event. Sound comes from the synthesizer (SoundFontSynth.h), attached once its bank has arrived; until then the
// music is silent but keeps its timing, so the game's music logic runs as it did, and a synthesizer attached while a
// tune plays joins it where it has got to.
#pragma once

#include <verity/audio/Mixer.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace verity::audio {

// The Standard MIDI File in `file`: the file itself, or the "data" chunk of a RIFF MIDI file (RMID: two of the
// jukebox songs are), which DirectMusic's loader read too. Empty when it is neither.
std::span<const std::uint8_t> StandardMidiFile(std::span<const std::uint8_t> file);

// The length of a Standard MIDI File in seconds: the time of its last event under its tempo map. Negative when the
// bytes are not an SMF.
double MidiDurationSeconds(std::span<const std::uint8_t> midi);

// A synthesizer that renders a MIDI file into the mix.
class Synthesizer : public Source {
public:
    // Starts the file `from_seconds` into it.
    virtual bool Start(std::span<const std::uint8_t> midi, double from_seconds) = 0;
    virtual void Halt() = 0;
};

class Music {
public:
    static Music& Instance();

    // Starts the file (SMF or RMID) from its beginning; false when it is not a MIDI file.
    bool Play(std::span<const std::uint8_t> file);
    void Stop();
    bool Playing() const;

    void AttachSynthesizer(std::shared_ptr<Synthesizer> synthesizer);

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point started_{};
    double duration_seconds_ = 0.0;
    bool playing_ = false;
    std::vector<std::uint8_t> midi_;
    std::shared_ptr<Synthesizer> synthesizer_;
};

} // namespace verity::audio
