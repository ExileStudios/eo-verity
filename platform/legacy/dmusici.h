// <dmusici.h> of DirectX 7: the DirectMusic interfaces the 0.0.28 client's Midiplayer.cpp uses, with their
// original names, GUIDs and HRESULT meanings. CoCreateInstance hands out the platform's implementations, which
// play Standard MIDI Files through a software synthesizer loaded with the Microsoft GS Wavetable instruments
// (gm.dls) the asset step copies from the user's Windows (docs/client/ARCHITECTURE.md, "Music and sound").
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include "verity_legacy_win32.h"

#include <cstdint>

typedef long MUSIC_TIME;             // NOLINT(modernize-use-using): the DirectMusic spelling
typedef std::int64_t REFERENCE_TIME; // NOLINT(modernize-use-using)
typedef const GUID& REFGUID;         // NOLINT(modernize-use-using)
typedef const GUID& REFIID;          // NOLINT(modernize-use-using)
typedef const GUID& REFCLSID;        // NOLINT(modernize-use-using)

#define S_OK ((HRESULT)0L)
#define S_FALSE ((HRESULT)1L)
#define E_FAIL ((HRESULT)0x80004005L)
#define E_POINTER ((HRESULT)0x80004003L)
#define E_NOINTERFACE ((HRESULT)0x80004002L)
#define DMUS_E_LOADER_FAILEDOPEN ((HRESULT)0x88781170L)

#define DMUS_MAX_NAME 64
#define DMUS_MAX_CATEGORY 64
#define DMUS_MAX_FILENAME MAX_PATH

#define DMUS_OBJ_OBJECT (1 << 0)
#define DMUS_OBJ_CLASS (1 << 1)
#define DMUS_OBJ_NAME (1 << 2)
#define DMUS_OBJ_CATEGORY (1 << 3)
#define DMUS_OBJ_FILENAME (1 << 4)
#define DMUS_OBJ_FULLPATH (1 << 5)

struct DMUS_VERSION {
    DWORD dwVersionMS;
    DWORD dwVersionLS;
};

struct FILETIME {
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
};

// The DirectX 7 layout. The original sets dwSize = 848, the size of this structure on Win32 (UTF-16 names);
// the platform loader checks dwValidData, not dwSize, as DirectMusic did for this call.
struct DMUS_OBJECTDESC {
    DWORD dwSize;
    DWORD dwValidData;
    GUID guidObject;
    GUID guidClass;
    FILETIME ftDate;
    DMUS_VERSION vVersion;
    WCHAR wszName[DMUS_MAX_NAME];
    WCHAR wszCategory[DMUS_MAX_CATEGORY];
    WCHAR wszFileName[DMUS_MAX_FILENAME];
    std::int64_t llMemLength;
    BYTE* pbMemData;
};

struct IDirectMusic;
struct IDirectMusicPort;
struct IDirectMusicSegmentState;
struct IDirectSound;

struct IUnknown {
    virtual unsigned long __stdcall AddRef() = 0;
    virtual unsigned long __stdcall Release() = 0;

protected:
    ~IUnknown() = default;
};

struct IDirectMusicSegment : IUnknown {
    virtual HRESULT __stdcall SetParam(REFGUID type, DWORD group_bits, DWORD index, MUSIC_TIME time, void* param) = 0;

protected:
    ~IDirectMusicSegment() = default;
};

struct IDirectMusicPerformance : IUnknown {
    virtual HRESULT __stdcall Init(IDirectMusic** direct_music, IDirectSound* direct_sound, HWND window) = 0;
    virtual HRESULT __stdcall AddPort(IDirectMusicPort* port) = 0;
    virtual HRESULT __stdcall PlaySegment(IDirectMusicSegment* segment, DWORD flags, REFERENCE_TIME start_time,
                                          IDirectMusicSegmentState** segment_state) = 0;
    virtual HRESULT __stdcall Stop(IDirectMusicSegment* segment, IDirectMusicSegmentState* segment_state,
                                   MUSIC_TIME stop_time, DWORD flags) = 0;
    // S_OK while the segment plays, S_FALSE otherwise.
    virtual HRESULT __stdcall IsPlaying(IDirectMusicSegment* segment, IDirectMusicSegmentState* segment_state) = 0;
    virtual HRESULT __stdcall CloseDown() = 0;
    // GUID_PerfMasterVolume (a long, hundredths of a decibel) is the one parameter the clients set (0.3 only).
    virtual HRESULT __stdcall SetGlobalParam(REFGUID parameter, void* data, DWORD size) = 0;

protected:
    ~IDirectMusicPerformance() = default;
};

struct IDirectMusicLoader : IUnknown {
    virtual HRESULT __stdcall GetObject(DMUS_OBJECTDESC* desc, REFIID interface_id, void** object) = 0;
    virtual HRESULT __stdcall SetSearchDirectory(REFGUID class_id, WCHAR* path, BOOL clear) = 0;

protected:
    ~IDirectMusicLoader() = default;
};

extern const GUID CLSID_DirectMusicPerformance;
extern const GUID CLSID_DirectMusicLoader;
extern const GUID CLSID_DirectMusicSegment;
extern const GUID IID_IDirectMusicPerformance;
extern const GUID IID_IDirectMusicLoader;
extern const GUID IID_IDirectMusicSegment;
extern const GUID GUID_DirectMusicAllTypes;
extern const GUID GUID_StandardMIDIFile;
extern const GUID GUID_Download;
extern const GUID GUID_Unload;
extern const GUID GUID_PerfMasterVolume;
