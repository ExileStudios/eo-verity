// TDx Input stand-in: the DirectInput keyboard the 0.0.28 client polls every multimedia-timer tick.
//
// GetDeviceState fills TDIKeyboardState::Keys[256] with DIK scan codes, bit 0x80 set while a key is down, from the
// platform's keyboard state (SDL scancodes mapped to DIK codes, verity/input/DikMap.h). DISCL_BACKGROUND kept the
// original reading keys when its window had no focus; the browser only reports keys to the focused page.
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include "verity_legacy_win32.h"
#include <compat/Classes.h>

#define DISCL_EXCLUSIVE 0x00000001
#define DISCL_NONEXCLUSIVE 0x00000002
#define DISCL_FOREGROUND 0x00000004
#define DISCL_BACKGROUND 0x00000008

// DirectInput keyboard scan codes (dinput.h), the ones the client reads.
#define DIK_ESCAPE 0x01
#define DIK_1 0x02
#define DIK_2 0x03
#define DIK_3 0x04
#define DIK_4 0x05
#define DIK_5 0x06
#define DIK_6 0x07
#define DIK_7 0x08
#define DIK_8 0x09
#define DIK_9 0x0A
#define DIK_0 0x0B
#define DIK_MINUS 0x0C
#define DIK_EQUALS 0x0D
#define DIK_BACK 0x0E
#define DIK_TAB 0x0F
#define DIK_Q 0x10
#define DIK_W 0x11
#define DIK_E 0x12
#define DIK_R 0x13
#define DIK_T 0x14
#define DIK_Y 0x15
#define DIK_U 0x16
#define DIK_I 0x17
#define DIK_O 0x18
#define DIK_P 0x19
#define DIK_LBRACKET 0x1A
#define DIK_RBRACKET 0x1B
#define DIK_RETURN 0x1C
#define DIK_LCONTROL 0x1D
#define DIK_A 0x1E
#define DIK_S 0x1F
#define DIK_D 0x20
#define DIK_F 0x21
#define DIK_G 0x22
#define DIK_H 0x23
#define DIK_J 0x24
#define DIK_K 0x25
#define DIK_L 0x26
#define DIK_SEMICOLON 0x27
#define DIK_APOSTROPHE 0x28
#define DIK_GRAVE 0x29
#define DIK_LSHIFT 0x2A
#define DIK_BACKSLASH 0x2B
#define DIK_Z 0x2C
#define DIK_X 0x2D
#define DIK_C 0x2E
#define DIK_V 0x2F
#define DIK_B 0x30
#define DIK_N 0x31
#define DIK_M 0x32
#define DIK_COMMA 0x33
#define DIK_PERIOD 0x34
#define DIK_SLASH 0x35
#define DIK_RSHIFT 0x36
#define DIK_MULTIPLY 0x37
#define DIK_LMENU 0x38
#define DIK_SPACE 0x39
#define DIK_CAPITAL 0x3A
#define DIK_F1 0x3B
#define DIK_F2 0x3C
#define DIK_F3 0x3D
#define DIK_F4 0x3E
#define DIK_F5 0x3F
#define DIK_F6 0x40
#define DIK_F7 0x41
#define DIK_F8 0x42
#define DIK_F9 0x43
#define DIK_F10 0x44
#define DIK_NUMLOCK 0x45
#define DIK_SCROLL 0x46
#define DIK_NUMPAD7 0x47
#define DIK_NUMPAD8 0x48
#define DIK_NUMPAD9 0x49
#define DIK_SUBTRACT 0x4A
#define DIK_NUMPAD4 0x4B
#define DIK_NUMPAD5 0x4C
#define DIK_NUMPAD6 0x4D
#define DIK_ADD 0x4E
#define DIK_NUMPAD1 0x4F
#define DIK_NUMPAD2 0x50
#define DIK_NUMPAD3 0x51
#define DIK_NUMPAD0 0x52
#define DIK_DECIMAL 0x53
#define DIK_F11 0x57
#define DIK_F12 0x58
#define DIK_NUMPADENTER 0x9C
#define DIK_RCONTROL 0x9D
#define DIK_DIVIDE 0xB5
#define DIK_RMENU 0xB8
#define DIK_HOME 0xC7
#define DIK_UP 0xC8
#define DIK_PRIOR 0xC9
#define DIK_LEFT 0xCB
#define DIK_RIGHT 0xCD
#define DIK_END 0xCF
#define DIK_DOWN 0xD0
#define DIK_NEXT 0xD1
#define DIK_INSERT 0xD2
#define DIK_DELETE 0xD3

extern const GUID GUID_SysKeyboard;

class TDx_Input;
class TDIData; // TDx 1.70's device-state block, only ever a cast TDIKeyboardState here

class TDIDevCaps : public Classes::TComponent {
public:
    explicit TDIDevCaps(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
};

class TDIKeyboardState : public Classes::TComponent {
public:
    explicit TDIKeyboardState(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    static constexpr int kKeyCount = 256;
    BYTE Keys[kKeyCount] = {};
};

class TDx_Input : public Classes::TComponent {
public:
    explicit TDx_Input(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    ~TDx_Input() override;
    Classes::TNotifyEvent OnCreate;
    Classes::TNotifyEvent OnDestroy;
    bool Created = false;
    HRESULT ErrorValue = 0;
    bool __fastcall Create();
    bool __fastcall Destroy();
};

class TDx_InputDevice : public Classes::TComponent {
public:
    explicit TDx_InputDevice(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
    ~TDx_InputDevice() override;
    Classes::TNotifyEvent OnCreate;
    Classes::TNotifyEvent OnDestroy;
    bool Created = false;
    HRESULT ErrorValue = 0;
    bool __fastcall Create(const GUID& device, TDx_Input* input);
    bool __fastcall Destroy();
    bool __fastcall SetDataFormat(TDIKeyboardState* format);
    bool __fastcall SetDataFormat(TDIData* format)
    {
        return SetDataFormat(reinterpret_cast<TDIKeyboardState*>(format));
    }
    bool __fastcall SetCooperativeLevel(HWND window, DWORD flags);
    bool __fastcall Acquire();
    bool __fastcall Unacquire();
    bool __fastcall Poll();
    bool __fastcall GetDeviceState(TDIKeyboardState* state);
    // TDx 1.70 takes the state as its untyped TDIData; the 0.3 clients cast their TDIKeyboardState to one.
    bool __fastcall GetDeviceState(TDIData* state)
    {
        return GetDeviceState(reinterpret_cast<TDIKeyboardState*>(state));
    }

private:
    bool acquired_ = false;
};
