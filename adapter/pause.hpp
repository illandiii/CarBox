// VISE stops every other thread of the game for a moment each time it puts in a hook. A
// thread that is ending just then can no longer be stopped, is not yet reported as gone, and
// VISE leaves that hook out for the whole session. Which one it hits is chance: once it was
// the one for pictures, and CarBox was on nobody's phone until the game was started again.
//
// So the two calls VISE asks with wait a moment for such a thread to be gone. VISE then finds
// it gone, which it handles. Nothing of VISE is changed, only where its two imports lead.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace pause {

inline constexpr DWORD kWait = 250; // ms. It takes far less than one, a stuck one must not hold the game.

// Windows' own ones, also when this very module's imports are led here.
inline FARPROC own(const char* name) noexcept { return GetProcAddress(GetModuleHandleW(L"kernel32.dll"), name); }
inline const auto g_suspend = reinterpret_cast<DWORD(WINAPI*)(HANDLE)>(own("SuspendThread"));
inline const auto g_context = reinterpret_cast<BOOL(WINAPI*)(HANDLE, LPCONTEXT)>(own("GetThreadContext"));

inline DWORD WINAPI suspend(HANDLE thread) noexcept
{
    const auto before = g_suspend(thread);
    if (before == static_cast<DWORD>(-1)) {
        const auto why = GetLastError();
        WaitForSingleObject(thread, kWait);
        SetLastError(why);
    }
    return before;
}

// Its registers cannot be read either when the thread was stopped on its way out, and stopped
// it never gets there. So it may go on, and is gone. One that stays is stopped again.
inline BOOL WINAPI context(HANDLE thread, LPCONTEXT out) noexcept
{
    auto ok = g_context(thread, out);
    if (!ok) {
        const auto why = GetLastError();
        ResumeThread(thread);
        if (WaitForSingleObject(thread, kWait) != WAIT_OBJECT_0 && g_suspend(thread) != static_cast<DWORD>(-1))
            ok = g_context(thread, out);
        SetLastError(why);
    }
    return ok;
}

// Leads the two imports of a loaded module here, or only counts those that already do.
inline int walk(HMODULE module, bool change) noexcept
{
    int found = 0;
    __try {
        auto* base = reinterpret_cast<uint8_t*>(module);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (!g_suspend || !g_context || !base || dos->e_magic != IMAGE_DOS_SIGNATURE)
            return 0;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE)
            return 0;
        const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress)
            return 0;
        for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
            if (!d->OriginalFirstThunk)
                continue;
            const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + d->OriginalFirstThunk);
            auto* calls = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->FirstThunk);
            for (; names->u1.AddressOfData; ++names, ++calls) {
                if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal))
                    continue;
                const auto* name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
                const auto to = std::strcmp(name, "SuspendThread") == 0      ? reinterpret_cast<uintptr_t>(&suspend)
                                : std::strcmp(name, "GetThreadContext") == 0 ? reinterpret_cast<uintptr_t>(&context)
                                                                             : 0;
                DWORD old = 0;
                if (to && calls->u1.Function == to) {
                    ++found;
                    continue;
                }
                if (!to || !change || !VirtualProtect(&calls->u1.Function, sizeof(calls->u1.Function), PAGE_READWRITE, &old))
                    continue;
                calls->u1.Function = to;
                VirtualProtect(&calls->u1.Function, sizeof(calls->u1.Function), old, &old);
                ++found;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return found;
}
inline int guard(HMODULE module) noexcept { return walk(module, true); }
inline int led(HMODULE module) noexcept { return walk(module, false); }

// VISE loads vise-vfs.asi, the part that streams the cars, on its own and that one puts in
// hooks at once. Windows tells about it before any of its code runs.
struct Loaded { // LDR_DLL_LOADED_NOTIFICATION_DATA, as documented by Microsoft
    ULONG flags;
    const struct Text { USHORT length, room; const wchar_t* text; } *full, *name;
    void* base;
    ULONG size;
};
inline void CALLBACK arrived(ULONG reason, const Loaded* what, void*) noexcept
{
    constexpr wchar_t vfs[] = L"vise-vfs.asi";
    constexpr size_t n = sizeof(vfs) / sizeof(*vfs) - 1;
    if (reason == 1 && what && what->name && what->name->length == n * sizeof(wchar_t) && _wcsnicmp(what->name->text, vfs, n) == 0)
        guard(static_cast<HMODULE>(what->base));
}
// Stays for the whole session, like this module.
inline bool watch() noexcept
{
    using Register = LONG(NTAPI*)(ULONG, void(CALLBACK*)(ULONG, const Loaded*, void*), void*, void**);
    const auto add = reinterpret_cast<Register>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification"));
    static void* cookie = nullptr;
    return add && add(0, &arrived, nullptr, &cookie) == 0;
}

} // namespace pause
