// ole32 and DirectMusic stand-ins: CoCreateInstance hands out a performance and a loader; a segment is a Standard
// MIDI File played by the platform's music source (verity/audio/Music.h).
#include <vcl.h>

#include <dmusici.h>

#include <verity/asset/Assets.h>
#include <verity/audio/Music.h>
#include <verity/audio/SoundFontSynth.h>

#include <compat/Paths.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>
#endif

// Class, interface and parameter GUIDs. The client only passes them back to these stand-ins, which compare them;
// the values follow the DirectX 7 headers.
const GUID CLSID_DirectMusicPerformance = {
    0xd2ac2881, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID CLSID_DirectMusicLoader = {0xd2ac2892, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID CLSID_DirectMusicSegment = {0xd2ac2882, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID IID_IDirectMusicPerformance = {0x07d43d03, 0x6523, 0x11d2, {0x87, 0x1d, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID IID_IDirectMusicLoader = {0x2ffaaca2, 0x5dca, 0x11d2, {0xaf, 0xa6, 0x00, 0xaa, 0x00, 0x24, 0xd8, 0xb6}};
const GUID IID_IDirectMusicSegment = {0xf96029a2, 0x4282, 0x11d2, {0x87, 0x17, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID GUID_DirectMusicAllTypes = {0xd2ac2893, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID GUID_StandardMIDIFile = {0x06621075, 0xe92e, 0x11d1, {0xa8, 0xc5, 0x00, 0xc0, 0x4f, 0xa3, 0x72, 0x6e}};
const GUID GUID_Download = {0xd2ac28a7, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID GUID_Unload = {0xd2ac28a8, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID GUID_PerfMasterVolume = {0xd2ac28b1, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};

#if defined(__EMSCRIPTEN__) && defined(VERITY_TEST_HOOKS)
// For the page's tests (tests/e2e/music.mjs): where the bank is and the loudest sample the synthesizer has added to
// the mix since the last report. The body is JavaScript.
// clang-format off
// NOLINTNEXTLINE: emscripten's macro
EM_JS(void, ShowMusic, (int bank, double peak, int playing), {
    const music = Module.verityMusic || (Module.verityMusic = { peak: 0, peaks: 0 });
    music.bank = ['none', 'coming', 'here', 'failed'][bank];
    music.peak = Math.max(music.peak, peak);
    music.last = peak;
    music.playing = !!playing;
    if (peak > 0) music.peaks += 1;
});
// clang-format on
#endif

namespace {

constexpr HRESULT kClassNotRegistered = static_cast<HRESULT>(0x80040154U); // REGDB_E_CLASSNOTREG

// The synthesizer's bank (GeneralUser GS, cut to what the music plays: verity-soundfont). It is fetched when
// music first plays, so a player with music off never downloads it; until it is here the music keeps its timing in
// silence, and the synthesizer then joins the tune where it has got to (Music::AttachSynthesizer).
constexpr const char* kMusicBank = "verity/music/GeneralUser-GS.sf2";

// The player's own bank, preferred when there is one: the original's sound is the Microsoft synthesizer playing
// Windows' gm.dls, which is never shipped here. Natively it is read where Windows keeps it; empty when there is none
// (and always on the web).
std::vector<std::uint8_t> PlayerBank()
{
    std::vector<std::uint8_t> bytes;
#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
    const char* windows = std::getenv("SystemRoot");
    std::ifstream file(std::string(windows ? windows : "C:\\Windows") + "\\System32\\drivers\\gm.dls",
                       std::ios::binary);
    if (file)
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
#endif
    return bytes;
}

class MusicBank {
public:
    enum class State { kNone, kComing, kHere, kFailed };

    // Called whenever the game touches the music: takes the player's own bank, or starts the fetch the first time and
    // attaches the synthesizer once the bytes are here.
    void Poll()
    {
        if (state_ == State::kNone) {
            const std::vector<std::uint8_t> own = PlayerBank();
            if (!own.empty()) {
                synthesizer_ = verity::audio::SoundFontSynthesizer::Create(own, verity::audio::GmDlsVoicing());
                if (synthesizer_) {
                    Attach();
                    return;
                }
                std::fprintf(stderr, "verity: music: the player's gm.dls did not load; using %s\n", kMusicBank);
            }
            path_ = compat::ResolvePath(kMusicBank);
            verity::asset::StartFetch(path_);
            state_ = State::kComing;
        }
        if (state_ == State::kComing) {
            std::vector<std::uint8_t> bytes;
            const verity::asset::Fetched fetched = verity::asset::TakeFetched(path_, bytes);
            if (fetched == verity::asset::Fetched::kComing)
                return;
            synthesizer_ =
                fetched == verity::asset::Fetched::kHere ? verity::audio::SoundFontSynthesizer::Create(bytes) : nullptr;
            if (!synthesizer_) {
                std::fprintf(stderr, "verity: music: no bank at %s; the music stays silent\n", path_.c_str());
                state_ = State::kFailed;
                return;
            }
            Attach();
        }
#if defined(__EMSCRIPTEN__) && defined(VERITY_TEST_HOOKS)
        ShowMusic(static_cast<int>(state_), synthesizer_ ? synthesizer_->TakePeak() : 0.0,
                  verity::audio::Music::Instance().Playing() ? 1 : 0);
#endif
    }

private:
    void Attach()
    {
        verity::audio::Music::Instance().AttachSynthesizer(synthesizer_);
        state_ = State::kHere;
    }

    State state_ = State::kNone;
    std::string path_;
    std::shared_ptr<verity::audio::SoundFontSynthesizer> synthesizer_;
};

MusicBank& Bank()
{
    static MusicBank bank;
    return bank;
}

template <class Interface> class RefCounted : public Interface {
public:
    unsigned long __stdcall AddRef() override { return ++references_; }
    unsigned long __stdcall Release() override
    {
        const unsigned long left = --references_;
        if (left == 0)
            delete this;
        return left;
    }

protected:
    virtual ~RefCounted() = default;

private:
    std::atomic<unsigned long> references_{1};
};

class Segment final : public RefCounted<IDirectMusicSegment> {
public:
    explicit Segment(std::vector<std::uint8_t> midi) : midi_(std::move(midi)) {}
    HRESULT __stdcall SetParam(REFGUID, DWORD, DWORD, MUSIC_TIME, void*) override { return S_OK; }
    const std::vector<std::uint8_t>& midi() const { return midi_; }

private:
    std::vector<std::uint8_t> midi_;
};

class Performance final : public RefCounted<IDirectMusicPerformance> {
public:
    HRESULT __stdcall Init(IDirectMusic**, IDirectSound*, HWND) override { return S_OK; }
    HRESULT __stdcall AddPort(IDirectMusicPort*) override { return S_OK; }
    HRESULT __stdcall PlaySegment(IDirectMusicSegment* segment, DWORD, REFERENCE_TIME,
                                  IDirectMusicSegmentState**) override
    {
        if (!segment)
            return E_POINTER;
        const auto* played = static_cast<Segment*>(segment);
        playing_ = segment;
        Bank().Poll();
        return verity::audio::Music::Instance().Play(played->midi()) ? S_OK : E_FAIL;
    }
    HRESULT __stdcall Stop(IDirectMusicSegment* segment, IDirectMusicSegmentState*, MUSIC_TIME, DWORD) override
    {
        if (!segment || segment == playing_) {
            verity::audio::Music::Instance().Stop();
            playing_ = nullptr;
        }
        return S_OK;
    }
    HRESULT __stdcall IsPlaying(IDirectMusicSegment* segment, IDirectMusicSegmentState*) override
    {
        Bank().Poll();
        const bool playing = segment && segment == playing_ && verity::audio::Music::Instance().Playing();
        return playing ? S_OK : S_FALSE;
    }
    HRESULT __stdcall CloseDown() override
    {
        verity::audio::Music::Instance().Stop();
        playing_ = nullptr;
        return S_OK;
    }
    HRESULT __stdcall SetGlobalParam(REFGUID parameter, void* data, DWORD size) override
    {
        if (!(parameter == GUID_PerfMasterVolume))
            return E_FAIL;
        if (!data || size < sizeof(std::int32_t))
            return E_POINTER;
        std::int32_t level = 0;
        std::memcpy(&level, data, sizeof(level));
        verity::audio::Mixer::Instance().SetMusicVolume(level);
        return S_OK;
    }

private:
    IDirectMusicSegment* playing_ = nullptr;
};

class Loader final : public RefCounted<IDirectMusicLoader> {
public:
    HRESULT __stdcall GetObject(DMUS_OBJECTDESC* desc, REFIID interface_id, void** object) override
    {
        if (!desc || !object || !(interface_id == IID_IDirectMusicSegment) || !(desc->dwValidData & DMUS_OBJ_FILENAME))
            return E_FAIL;
        std::string name;
        for (const WCHAR* c = desc->wszFileName; *c; ++c)
            name += static_cast<char>(*c);
        // DMUS_OBJ_FULLPATH absent: the name is relative to the search directory.
        if (!(desc->dwValidData & DMUS_OBJ_FULLPATH) && !directory_.empty())
            name = directory_ + "\\" + name;
        std::vector<std::uint8_t> bytes;
        if (!verity::asset::ReadFile(compat::ResolvePath(name), bytes))
            return DMUS_E_LOADER_FAILEDOPEN;
        *object = static_cast<IDirectMusicSegment*>(new Segment(std::move(bytes)));
        return S_OK;
    }
    HRESULT __stdcall SetSearchDirectory(REFGUID, WCHAR* path, BOOL) override
    {
        directory_.clear();
        for (const WCHAR* c = path; c && *c; ++c)
            directory_ += static_cast<char>(*c);
        return S_OK;
    }

private:
    std::string directory_;
};

} // namespace

HRESULT CoInitialize(LPVOID)
{
    return S_OK;
}

void CoUninitialize() {}

HRESULT CoCreateInstance(const GUID& class_id, void*, DWORD, const GUID& interface_id, void** object)
{
    if (!object)
        return E_POINTER;
    *object = nullptr;
    if (class_id == CLSID_DirectMusicPerformance && interface_id == IID_IDirectMusicPerformance)
        *object = static_cast<IDirectMusicPerformance*>(new Performance());
    else if (class_id == CLSID_DirectMusicLoader && interface_id == IID_IDirectMusicLoader)
        *object = static_cast<IDirectMusicLoader*>(new Loader());
    else
        return kClassNotRegistered;
    return S_OK;
}
