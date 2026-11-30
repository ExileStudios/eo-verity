// kernel32 / user32 / shell32 / winmm stand-ins (verity_legacy_win32.h).
#include <vcl.h>

#include "Runtime.h"

#include <verity/asset/Assets.h>
#include <verity/host/Host.h>

#include <compat/Paths.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

namespace {

constexpr DWORD kErrorFileNotFound = 2;
DWORD g_last_error = 0; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

// Named mutexes: the client takes "EOINST" so that a second copy in the same process space refuses to start.
std::map<std::string, int>& Mutexes()
{
    static std::map<std::string, int> mutexes;
    return mutexes;
}

struct MutexObject {
    std::string name;
};

struct GlobalMemory {
    std::string bytes;
};

} // namespace

// kernel32

HMODULE LoadLibraryA(LPCSTR file_name)
{
    if (!file_name)
        return nullptr;
    const std::string path = compat::ResolvePath(file_name);
    auto module = std::make_unique<verity::legacy::ModuleObject>();
    // NOLINTBEGIN(performance-no-int-to-ptr): an HMODULE is a module table number (Runtime.h, AddModule)
    // In the browser a library in the page's bitmap index opens at once; its bitmaps come as the game loads them.
    if (verity::asset::IsBitmapLibrary(path)) {
        module->bitmap_library = path;
        return reinterpret_cast<HMODULE>(verity::legacy::AddModule(std::move(module)));
    }
    // Otherwise the whole file, read and parsed once per path: Windows mapped a library once and counted its loads.
    static std::map<std::string, std::shared_ptr<const verity::res::PeResources>> opened;
    auto& kept = opened[path];
    if (!kept) {
        std::vector<std::uint8_t> bytes;
        if (!verity::asset::ReadFile(path, bytes)) {
            opened.erase(path);
            g_last_error = kErrorFileNotFound;
            return nullptr;
        }
        auto resources = std::make_shared<const verity::res::PeResources>(std::move(bytes));
        if (resources->error() != verity::res::PeError::None) {
            opened.erase(path);
            g_last_error = ERROR_BAD_EXE_FORMAT;
            return nullptr;
        }
        kept = std::move(resources);
    }
    module->resources = kept;
    return reinterpret_cast<HMODULE>(verity::legacy::AddModule(std::move(module)));
    // NOLINTEND(performance-no-int-to-ptr)
}

BOOL FreeLibrary(HMODULE module)
{
    return verity::legacy::RemoveModule(reinterpret_cast<std::uintptr_t>(module));
}

void Sleep(DWORD milliseconds)
{
    // XP woke a sleeping thread at the first clock interrupt at or after the requested time: with the game's
    // multimedia timer holding the 1 ms resolution, Sleep(1) lasted 1 to 2 ms and Sleep(10) 10 to 11 (SEMANTICS.md
    // #13).
    // Where the host wakes for input and socket messages (the browser), the sleep then goes on until the next timer is
    // due: the loop pass after it could change nothing on screen before then (a frame is drawn for a timer tick, an
    // input or a socket message), and running it a few hundred times a second for nothing costs the page its
    // processor. ADAPTATIONS.md, "One frame per display refresh".
    verity::host::Host& host = verity::host::Current();
    const auto& scheduler = verity::legacy::Scheduler::Instance();
    const double now = static_cast<double>(host.NowMs());
    const double deadline = scheduler.SleepDeadlineMs(now, milliseconds);
    const auto ms = static_cast<std::uint32_t>(std::ceil(deadline - now));
    if (!host.WakesForMessages()) {
        host.Sleep(ms);
        return;
    }
    const double due = scheduler.NextDueMs(now, deadline);
    host.SleepThenIdle(ms, due > deadline ? static_cast<std::uint32_t>(std::ceil(due - deadline)) : 0U);
}

BOOL CloseHandle(HANDLE object)
{
    auto* mutex = static_cast<MutexObject*>(object);
    if (!mutex)
        return 0;
    auto found = Mutexes().find(mutex->name);
    if (found != Mutexes().end() && --found->second <= 0)
        Mutexes().erase(found);
    delete mutex;
    return 1;
}

HANDLE CreateMutexA(void*, BOOL, LPCSTR name)
{
    const std::string key = name ? name : "";
    int& references = Mutexes()[key];
    g_last_error = references > 0 ? ERROR_ALREADY_EXISTS : 0;
    ++references;
    return new MutexObject{key};
}

BOOL ReleaseMutex(HANDLE mutex)
{
    return mutex != nullptr;
}

DWORD GetLastError()
{
    return g_last_error;
}

BOOL GetVolumeInformationA(LPCSTR, LPSTR volume_name, DWORD volume_name_size, DWORD* serial_number,
                           DWORD* max_component_length, DWORD* file_system_flags, LPSTR file_system_name,
                           DWORD file_system_name_size)
{
    // The client reads the system drive's serial number for its login request. The browser has no drive: the
    // platform gives a fixed serial (ADAPTATIONS.md, platform stand-ins).
    constexpr DWORD kSerialNumber = 0x0EB0C0DEU;
    constexpr DWORD kMaxComponentLength = 255;
    if (volume_name && volume_name_size > 0)
        volume_name[0] = '\0';
    if (serial_number)
        *serial_number = kSerialNumber;
    if (max_component_length)
        *max_component_length = kMaxComponentLength;
    if (file_system_flags)
        *file_system_flags = 0;
    if (file_system_name && file_system_name_size > 0)
        std::snprintf(file_system_name, file_system_name_size, "%s", "NTFS");
    return 1;
}

BOOL GetComputerNameA(LPSTR buffer, DWORD* size)
{
    constexpr const char* kComputerName = "VERITY";
    const DWORD needed = static_cast<DWORD>(std::strlen(kComputerName));
    if (!buffer || !size || *size <= needed) {
        if (size)
            *size = needed + 1;
        return 0;
    }
    std::memcpy(buffer, kComputerName, needed + 1);
    *size = needed;
    return 1;
}

DWORD GetCurrentDirectoryA(DWORD buffer_length, LPSTR buffer)
{
    // The program's folder is the asset root, the working directory of every file the client opens.
    constexpr const char* kCurrentDirectory = ".";
    const DWORD needed = static_cast<DWORD>(std::strlen(kCurrentDirectory));
    if (!buffer || buffer_length <= needed)
        return needed + 1;
    std::memcpy(buffer, kCurrentDirectory, needed + 1);
    return needed;
}

int MultiByteToWideChar(UINT, DWORD, LPCSTR multi_byte, int multi_byte_length, WCHAR* wide, int wide_length)
{
    // CP_ACP on the original's systems was Windows-1252; the client passes paths and names, which are ASCII.
    if (!multi_byte)
        return 0;
    const int length = multi_byte_length < 0 ? static_cast<int>(std::strlen(multi_byte)) + 1 : multi_byte_length;
    if (!wide || wide_length == 0)
        return length;
    if (wide_length < length)
        return 0;
    for (int i = 0; i < length; ++i)
        wide[i] = static_cast<WCHAR>(static_cast<unsigned char>(multi_byte[i]));
    return length;
}

LPVOID GlobalLock(HANDLE memory)
{
    auto* block = static_cast<GlobalMemory*>(memory);
    return block ? block->bytes.data() : nullptr;
}

BOOL GlobalUnlock(HANDLE memory)
{
    return memory != nullptr;
}

namespace verity::legacy {

namespace {

struct ModuleTable {
    std::vector<std::unique_ptr<ModuleObject>> slots; // slot i is handle i + 1
    std::vector<std::size_t> free;                    // freed slots, reused last freed first
};

ModuleTable& Modules()
{
    static ModuleTable table;
    return table;
}

} // namespace

std::uintptr_t AddModule(std::unique_ptr<ModuleObject> module)
{
    ModuleTable& table = Modules();
    std::size_t slot = table.slots.size();
    if (!table.free.empty()) {
        slot = table.free.back();
        table.free.pop_back();
        table.slots[slot] = std::move(module);
    } else {
        table.slots.push_back(std::move(module));
    }
    return slot + 1;
}

bool RemoveModule(std::uintptr_t handle)
{
    ModuleTable& table = Modules();
    if (handle == 0 || handle > table.slots.size() || !table.slots[handle - 1])
        return false;
    table.slots[handle - 1].reset();
    table.free.push_back(handle - 1);
    return true;
}

const ModuleObject* FindModule(std::uintptr_t handle)
{
    const ModuleTable& table = Modules();
    if (handle == 0 || handle > table.slots.size())
        return nullptr;
    return table.slots[handle - 1].get();
}

std::span<const std::uint8_t> ModuleObject::FindBitmap(std::uint16_t id, std::vector<std::uint8_t>& holder) const
{
    if (resources)
        return resources->Find(res::kResourceTypeBitmap, id);
    if (!bitmap_library.empty() && asset::ReadBitmap(bitmap_library, id, holder))
        return holder;
    return {};
}
// A CF_TEXT global block holding `text` and its terminating NUL (owned by the clipboard stand-in).
HANDLE MakeTextGlobal(const std::string& text)
{
    return new GlobalMemory{text + '\0'};
}

void FreeTextGlobal(HANDLE memory)
{
    delete static_cast<GlobalMemory*>(memory);
}
} // namespace verity::legacy

// user32 / shell32

short GetAsyncKeyState(int virtual_key)
{
    // The keys the client asks about (VK_F4, VK_SNAPSHOT) as DirectInput codes; the high bit means down now.
    constexpr short kDown = static_cast<short>(0x8000);
    int scan = 0;
    if (virtual_key == VK_F4)
        scan = 0x3E; // DIK_F4
    else if (virtual_key == VK_SNAPSHOT)
        scan = 0xB7; // DIK_SYSRQ
    if (scan == 0)
        return 0;
    return verity::legacy::Keyboard::Instance().Down(scan) ? kDown : 0;
}

HINSTANCE ShellExecuteA(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, int)
{
    // Opening web pages (the password-recovery link): the port opens nothing (ADAPTATIONS.md, platform
    // stand-ins). ShellExecute reports success with a value above 32.
    constexpr std::uintptr_t kSuccess = 33;
    return reinterpret_cast<HINSTANCE>(kSuccess); // NOLINT(performance-no-int-to-ptr): the Win32 contract
}

// winmm

UINT timeSetEvent(UINT delay, UINT, LPTIMECALLBACK callback, DWORD_PTR user, UINT event_type)
{
    if (!callback || delay == 0 || !(event_type & TIME_PERIODIC))
        return 0;
    auto& scheduler = verity::legacy::Scheduler::Instance();
    // The id is filled in after Add returns; the callback reads it when it runs.
    auto id = std::make_shared<UINT>(0);
    *id = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, delay, [callback, user, id] {
        verity::legacy::RunOnTimerThreadSeed([&] { callback(*id, 0, user, 0, 0); });
    });
    return *id;
}

UINT timeKillEvent(UINT timer_id)
{
    constexpr UINT kTimerNoError = 0;
    constexpr UINT kTimerError = 97; // MMSYSERR_INVALPARAM
    return verity::legacy::Scheduler::Instance().Remove(timer_id) ? kTimerNoError : kTimerError;
}
