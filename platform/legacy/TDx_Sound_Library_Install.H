// TDx Sound stand-in: the DirectSound component wrappers the 0.0.28 client uses (one device, seven static buffers
// loaded from .wav files), mixed in software by the platform audio backend.
//
// Semantics kept from DirectSound: SetVolume takes hundredths of a decibel of attenuation (0 = full, -10000 =
// silent); Play with DSBPLAY_LOOPING repeats until destroyed; Playing turns false when a one-shot buffer ends.
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include "verity_legacy_win32.h"
#include <compat/Classes.h>

#include <functional>
#include <memory>

#define DSSCL_PRIORITY 0x00000002
#define DSBPLAY_LOOPING 0x00000001
#define DSBVOLUME_MAX 0
#define DSBVOLUME_MIN (-10000)
#define DSBCAPS_CTRLFREQUENCY 0x00000020
#define DSBCAPS_CTRLVOLUME 0x00000080
#define DSBCAPS_GLOBALFOCUS 0x00008000
#define DSBCAPS_GETCURRENTPOSITION2 0x00010000

class TDx_Sound;

namespace verity::audio {
class Voice;
}

class TDSBufferDesc : public Classes::TComponent {
public:
    explicit TDSBufferDesc(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    DWORD Flags = 0;
};

using TDx_DSEnumerateEvent = std::function<void(System::TObject* sender, GUID* guid, AnsiString description,
                                                AnsiString module, void* context, bool& finished)>;

class TDx_Sound : public Classes::TComponent {
public:
    explicit TDx_Sound(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    ~TDx_Sound() override;

    Classes::TNotifyEvent OnCreate;
    Classes::TNotifyEvent OnDestroy;
    TDx_DSEnumerateEvent OnDSEnumerate;

    bool Created = false;
    HRESULT ErrorValue = 0;

    // Lists the sound devices: the platform has one, the browser's or the system's default output.
    bool __fastcall DSEnumerate(void* context);
    bool __fastcall Create(GUID* device);
    bool __fastcall Destroy();
    bool __fastcall SetCooperativeLevel(HWND window, DWORD level);
};

class TDx_SoundBuffer : public Classes::TComponent {
public:
    explicit TDx_SoundBuffer(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    ~TDx_SoundBuffer() override;

    bool Created = false;
    HRESULT ErrorValue = 0;

    // True while the buffer sounds (TDx's Playing property reads the buffer status each time).
    class PlayingProperty {
    public:
        explicit PlayingProperty(const TDx_SoundBuffer* owner) : owner_(owner) {}
        operator bool() const; // NOLINT(google-explicit-constructor): a VCL property read
        bool operator!() const { return !static_cast<bool>(*this); }

    private:
        const TDx_SoundBuffer* owner_;
    };
    PlayingProperty Playing{this};

    bool __fastcall CreateFromFile(AnsiString file_name, TDSBufferDesc* desc, TDx_Sound* sound);
    bool __fastcall Destroy();
    bool __fastcall Play(DWORD priority, DWORD flags);
    bool __fastcall Stop();
    bool __fastcall SetVolume(long volume);
    // The 0.3 clients' pitch: the buffer plays at `frequency` samples a second.
    bool __fastcall SetFrequency(DWORD frequency);

private:
    friend class PlayingProperty;
    std::shared_ptr<verity::audio::Voice> voice_;
    long volume_ = 0;
};
