// TDx Sound and TDx Input stand-ins: DirectSound buffers on the software mixer, the DirectInput keyboard on the
// key state the application loop keeps (legacy::Keyboard).
#include "Runtime.h"

#include <TDx_Input_Library_Install.H>
#include <TDx_Sound_Library_Install.H>

#include <verity/asset/Assets.h>
#include <verity/audio/Mixer.h>
#include <verity/host/Host.h>

#include <compat/Paths.h>

#include <vector>

namespace {
constexpr HRESULT kDsOk = 0;
constexpr HRESULT kDsGeneric = static_cast<HRESULT>(0x80004005U);
constexpr HRESULT kDsInvalidCall = static_cast<HRESULT>(0x88780032U); // DSERR_INVALIDCALL
constexpr HRESULT kDiNotAcquired = static_cast<HRESULT>(0x8007000CU); // DIERR_NOTACQUIRED
constexpr BYTE kKeyDown = 0x80;

// The one sound device: its GUID as DirectSound reported the primary driver (all zeros).
GUID g_default_device{};
} // namespace

const GUID GUID_SysKeyboard = {0x6F1D2B61, 0xD5A0, 0x11CF, {0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

// TDx_Sound

TDx_Sound::~TDx_Sound()
{
    if (Created)
        Destroy();
}

bool __fastcall TDx_Sound::DSEnumerate(void* context)
{
    // DirectSoundEnumerate listed the "Primary Sound Driver" (null GUID) first, then the devices.
    if (OnDSEnumerate) {
        bool finished = false;
        OnDSEnumerate(this, nullptr, "Primary Sound Driver", "", context, finished);
        if (!finished)
            OnDSEnumerate(this, &g_default_device, "Default Audio Device", "verity", context, finished);
    }
    ErrorValue = kDsOk;
    return true;
}

bool __fastcall TDx_Sound::Create(GUID*)
{
    if (Created)
        Destroy();
    Created = true;
    ErrorValue = kDsOk;
    if (OnCreate)
        OnCreate(this);
    return true;
}

bool __fastcall TDx_Sound::Destroy()
{
    if (!Created)
        return false;
    if (OnDestroy)
        OnDestroy(this);
    Created = false;
    return true;
}

bool __fastcall TDx_Sound::SetCooperativeLevel(HWND, DWORD)
{
    ErrorValue = Created ? kDsOk : kDsInvalidCall;
    return Created;
}

// TDx_SoundBuffer

TDx_SoundBuffer::~TDx_SoundBuffer()
{
    if (Created)
        Destroy();
}

TDx_SoundBuffer::PlayingProperty::operator bool() const
{
    return owner_->voice_ && owner_->voice_->Playing();
}

bool __fastcall TDx_SoundBuffer::CreateFromFile(AnsiString file_name, TDSBufferDesc*, TDx_Sound* sound)
{
    if (Created)
        Destroy();
    if (!sound || !sound->Created) {
        ErrorValue = kDsInvalidCall;
        return false;
    }
    std::vector<std::uint8_t> bytes;
    const bool read = verity::asset::ReadFile(compat::ResolvePath(file_name.c_str()), bytes);
    auto clip = std::make_shared<verity::audio::Clip>();
    if (!read && bytes.empty()) {
        ErrorValue = kDsGeneric;
        return false;
    }
    if (!verity::audio::DecodeWave(bytes, *clip)) {
        ErrorValue = kDsGeneric;
        return false;
    }
    voice_ = std::make_shared<verity::audio::Voice>(clip);
    voice_->SetVolume(volume_);
    verity::audio::Mixer::Instance().Add(voice_);
    Created = true;
    ErrorValue = kDsOk;
    return true;
}

bool __fastcall TDx_SoundBuffer::Destroy()
{
    if (!Created)
        return false;
    verity::audio::Mixer::Instance().Remove(voice_);
    voice_.reset();
    Created = false;
    return true;
}

bool __fastcall TDx_SoundBuffer::Play(DWORD, DWORD flags)
{
    if (!Created) {
        ErrorValue = kDsInvalidCall;
        return false;
    }
    voice_->Play((flags & DSBPLAY_LOOPING) != 0);
    ErrorValue = kDsOk;
    return true;
}

bool __fastcall TDx_SoundBuffer::Stop()
{
    if (!Created) {
        ErrorValue = kDsInvalidCall;
        return false;
    }
    voice_->Stop();
    ErrorValue = kDsOk;
    return true;
}

bool __fastcall TDx_SoundBuffer::SetVolume(long volume)
{
    volume_ = volume;
    if (voice_)
        voice_->SetVolume(volume);
    ErrorValue = Created ? kDsOk : kDsInvalidCall;
    return Created;
}

bool __fastcall TDx_SoundBuffer::SetFrequency(DWORD frequency)
{
    if (voice_)
        voice_->SetFrequency(static_cast<long>(frequency));
    ErrorValue = Created ? kDsOk : kDsInvalidCall;
    return Created;
}

// TDx_Input

TDx_Input::~TDx_Input()
{
    if (Created)
        Destroy();
}

bool __fastcall TDx_Input::Create()
{
    if (Created)
        Destroy();
    Created = true;
    ErrorValue = 0;
    if (OnCreate)
        OnCreate(this);
    return true;
}

bool __fastcall TDx_Input::Destroy()
{
    if (!Created)
        return false;
    if (OnDestroy)
        OnDestroy(this);
    Created = false;
    return true;
}

// TDx_InputDevice

TDx_InputDevice::~TDx_InputDevice()
{
    if (Created)
        Destroy();
}

bool __fastcall TDx_InputDevice::Create(const GUID&, TDx_Input* input)
{
    if (Created)
        Destroy();
    if (!input || !input->Created) {
        ErrorValue = kDsGeneric;
        return false;
    }
    Created = true;
    acquired_ = false;
    ErrorValue = 0;
    if (OnCreate)
        OnCreate(this);
    return true;
}

bool __fastcall TDx_InputDevice::Destroy()
{
    if (!Created)
        return false;
    if (OnDestroy)
        OnDestroy(this);
    Created = false;
    acquired_ = false;
    return true;
}

bool __fastcall TDx_InputDevice::SetDataFormat(TDIKeyboardState*)
{
    ErrorValue = Created ? 0 : kDsGeneric;
    return Created;
}

bool __fastcall TDx_InputDevice::SetCooperativeLevel(HWND, DWORD)
{
    ErrorValue = Created ? 0 : kDsGeneric;
    return Created;
}

bool __fastcall TDx_InputDevice::Acquire()
{
    acquired_ = Created;
    ErrorValue = Created ? 0 : kDsGeneric;
    return Created;
}

bool __fastcall TDx_InputDevice::Unacquire()
{
    acquired_ = false;
    ErrorValue = 0;
    return Created;
}

bool __fastcall TDx_InputDevice::Poll()
{
    ErrorValue = 0;
    return Created;
}

bool __fastcall TDx_InputDevice::GetDeviceState(TDIKeyboardState* state)
{
    if (!Created || !acquired_ || !state) {
        ErrorValue = kDiNotAcquired;
        return false;
    }
    const verity::legacy::Keyboard& keys = verity::legacy::Keyboard::Instance();
    for (int i = 0; i < TDIKeyboardState::kKeyCount; ++i)
        state->Keys[i] = keys.Down(i) ? kKeyDown : 0;
    ErrorValue = 0;
    return true;
}
