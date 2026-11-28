#include <verity/audio/Music.h>

#include <algorithm>
#include <cstring>
#include <map>

namespace verity::audio {

namespace {

constexpr std::uint32_t kDefaultTempo = 500000; // microseconds per quarter note (120 bpm)
constexpr double kMicrosecondsPerSecond = 1e6;
constexpr std::uint8_t kMetaEvent = 0xFF;
constexpr std::uint8_t kSysEx = 0xF0;
constexpr std::uint8_t kSysExEscape = 0xF7;
constexpr std::uint8_t kSetTempo = 0x51;

std::uint32_t Read32(std::span<const std::uint8_t> b, std::size_t at)
{
    return (static_cast<std::uint32_t>(b[at]) << 24) | (static_cast<std::uint32_t>(b[at + 1]) << 16) |
           (static_cast<std::uint32_t>(b[at + 2]) << 8) | b[at + 3];
}

bool ReadVarLen(std::span<const std::uint8_t> b, std::size_t& at, std::size_t end, std::uint32_t& value)
{
    value = 0;
    for (int i = 0; i < 4; ++i) {
        if (at >= end)
            return false;
        const std::uint8_t byte = b[at++];
        value = (value << 7) | (byte & 0x7FU);
        if (!(byte & 0x80U))
            return true;
    }
    return false;
}

int DataBytes(std::uint8_t status)
{
    const std::uint8_t kind = status & 0xF0U;
    return (kind == 0xC0U || kind == 0xD0U) ? 1 : 2;
}

} // namespace

std::span<const std::uint8_t> StandardMidiFile(std::span<const std::uint8_t> file)
{
    constexpr std::size_t kRiffHeader = 12;
    constexpr std::size_t kChunkHeader = 8;
    if (file.size() >= 4 && std::memcmp(file.data(), "MThd", 4) == 0)
        return file;
    if (file.size() < kRiffHeader || std::memcmp(file.data(), "RIFF", 4) != 0 ||
        std::memcmp(file.data() + 8, "RMID", 4) != 0)
        return {};
    std::size_t at = kRiffHeader;
    while (at + kChunkHeader <= file.size()) {
        const std::uint32_t size = file[at + 4] | (file[at + 5] << 8) | (file[at + 6] << 16) |
                                   (static_cast<std::uint32_t>(file[at + 7]) << 24);
        const std::size_t body = at + kChunkHeader;
        if (std::memcmp(file.data() + at, "data", 4) == 0)
            return file.subspan(body, std::min<std::size_t>(size, file.size() - body));
        at = body + size + (size & 1U);
    }
    return {};
}

double MidiDurationSeconds(std::span<const std::uint8_t> midi)
{
    constexpr std::size_t kHeaderSize = 14;
    if (midi.size() < kHeaderSize || std::memcmp(midi.data(), "MThd", 4) != 0)
        return -1.0;
    const int tracks = (midi[10] << 8) | midi[11];
    const int division = (midi[12] << 8) | midi[13];
    if (division <= 0 || (division & 0x8000))
        return -1.0; // SMPTE time is not used by the client's files
    std::map<std::uint64_t, std::uint32_t> tempo_changes{{0, kDefaultTempo}};
    std::uint64_t last_tick = 0;
    std::size_t at = 8 + Read32(midi, 4);
    for (int track = 0; track < tracks && at + 8 <= midi.size(); ++track) {
        if (std::memcmp(midi.data() + at, "MTrk", 4) != 0)
            return -1.0;
        const std::size_t end = std::min(midi.size(), at + 8 + Read32(midi, at + 4));
        at += 8;
        std::uint64_t tick = 0;
        std::uint8_t running = 0;
        while (at < end) {
            std::uint32_t delta = 0;
            if (!ReadVarLen(midi, at, end, delta) || at >= end)
                break;
            tick += delta;
            std::uint8_t status = midi[at];
            if (status == kMetaEvent) {
                if (at + 1 >= end)
                    break;
                const std::uint8_t type = midi[at + 1];
                at += 2;
                std::uint32_t length = 0;
                if (!ReadVarLen(midi, at, end, length) || at + length > end)
                    break;
                if (type == kSetTempo && length == 3)
                    tempo_changes[tick] =
                        (static_cast<std::uint32_t>(midi[at]) << 16) | (midi[at + 1] << 8) | midi[at + 2];
                at += length;
            } else if (status == kSysEx || status == kSysExEscape) {
                ++at;
                std::uint32_t length = 0;
                if (!ReadVarLen(midi, at, end, length))
                    break;
                at += length;
            } else {
                if (status & 0x80U) {
                    running = status;
                    ++at;
                } else
                    status = running;
                at += static_cast<std::size_t>(DataBytes(status));
            }
            last_tick = std::max(last_tick, tick);
        }
        at = end;
    }
    double seconds = 0.0;
    std::uint64_t previous_tick = 0;
    std::uint32_t tempo = kDefaultTempo;
    for (const auto& [tick, new_tempo] : tempo_changes) {
        if (tick >= last_tick)
            break;
        seconds += static_cast<double>(tick - previous_tick) * tempo / division / kMicrosecondsPerSecond;
        previous_tick = tick;
        tempo = new_tempo;
    }
    seconds += static_cast<double>(last_tick - previous_tick) * tempo / division / kMicrosecondsPerSecond;
    return seconds;
}

Music& Music::Instance()
{
    static Music music;
    return music;
}

bool Music::Play(std::span<const std::uint8_t> file)
{
    const std::span<const std::uint8_t> midi = StandardMidiFile(file);
    const double duration = MidiDurationSeconds(midi);
    if (duration < 0)
        return false;
    duration_seconds_ = duration;
    started_ = Clock::now();
    playing_ = true;
    midi_.assign(midi.begin(), midi.end());
    if (synthesizer_)
        synthesizer_->Start(midi_, 0.0);
    return true;
}

void Music::Stop()
{
    playing_ = false;
    if (synthesizer_)
        synthesizer_->Halt();
}

bool Music::Playing() const
{
    if (!playing_)
        return false;
    const std::chrono::duration<double> elapsed = Clock::now() - started_;
    return elapsed.count() < duration_seconds_;
}

void Music::AttachSynthesizer(std::shared_ptr<Synthesizer> synthesizer)
{
    synthesizer_ = std::move(synthesizer);
    if (synthesizer_ && Playing()) {
        const std::chrono::duration<double> elapsed = Clock::now() - started_;
        synthesizer_->Start(midi_, elapsed.count());
    }
    Mixer::Instance().SetMusic(synthesizer_);
}

} // namespace verity::audio
