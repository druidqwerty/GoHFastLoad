#include "fast_load.h"

#include "fast_load_offsets.h"
#include "logger.h"
#include "seh_mem.h"

#include "MinHook.h"

#include <Windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cwchar>

namespace goh::fastload {
namespace {

using VoidNoArgFn = void(__fastcall*)();

uintptr_t g_base = 0;
HMODULE   g_selfModule = nullptr;

std::atomic<bool>     g_shuttingDown{ false };
std::atomic<bool>     g_enabled{ true };
std::atomic<bool>     g_hooksInstalled{ false };
std::atomic<bool>     g_ieCached{ false };
std::atomic<int>      g_inDoneForModDepth{ 0 };
std::atomic<uint32_t> g_ieLoadCount{ 0 };
std::atomic<uint32_t> g_ieSkipCount{ 0 };
std::atomic<uint64_t> g_ieLastLoadMs{ 0 };
std::atomic<uint64_t> g_ieTotalSavedMs{ 0 };

VoidNoArgFn g_origCoreDoneForMod = nullptr;
VoidNoArgFn g_origIeDone         = nullptr;
VoidNoArgFn g_origIeReload       = nullptr;

bool ReadOptionalConfigEnabled(HMODULE selfMod) {
    if (!selfMod) {
        return true;
    }
    wchar_t dllPath[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(selfMod, dllPath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return true;
    }
    wchar_t* slash = wcsrchr(dllPath, L'\\');
    if (!slash) {
        return true;
    }
    *(slash + 1) = L'\0';

    wchar_t iniPath[MAX_PATH]{};
    if (swprintf_s(iniPath, MAX_PATH, L"%lsgoh_fast_load.ini", dllPath) <= 0) {
        return true;
    }
    DWORD attrs = GetFileAttributesW(iniPath);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return true;
    }
    UINT val = GetPrivateProfileIntW(L"FastLoad", L"enabled", 1, iniPath);
    log::Write("[FastLoad] Config goh_fast_load.ini found: enabled=%u", val);
    return val != 0;
}

bool VerifyPrologue(const char* name, uintptr_t rva, const uint8_t* sig, size_t len) {
    const uintptr_t addr = g_base + rva;
    if (GohSeh_MatchBytes(addr, sig, len) != 0) {
        return true;
    }
    uint8_t actual[16]{};
    if (GohSeh_ReadBytes(addr, actual, sizeof(actual)) != 0) {
        log::Write("[FastLoad] Prologue mismatch for %s at 0x%p (got %02X %02X %02X %02X %02X %02X %02X %02X)",
                   name, reinterpret_cast<void*>(addr),
                   actual[0], actual[1], actual[2], actual[3],
                   actual[4], actual[5], actual[6], actual[7]);
    } else {
        log::Write("[FastLoad] Prologue unreadable for %s at 0x%p", name, reinterpret_cast<void*>(addr));
    }
    return false;
}

bool IsInteractionEntityPopulated() {
    if (!g_base) {
        return false;
    }
    uintptr_t vecBegin = 0;
    uintptr_t vecEnd   = 0;
    if (!GohSeh_ReadBytes(g_base + offsets::kRvaGlobalIeVecBegin,
                          reinterpret_cast<uint8_t*>(&vecBegin), sizeof(vecBegin))) {
        return false;
    }
    if (!GohSeh_ReadBytes(g_base + offsets::kRvaGlobalIeVecEnd,
                          reinterpret_cast<uint8_t*>(&vecEnd), sizeof(vecEnd))) {
        return false;
    }
    return vecBegin != 0 && vecEnd > vecBegin;
}

void __fastcall Hook_CoreDoneForMod() {
    g_inDoneForModDepth.fetch_add(1);
    const bool wasCached = g_ieCached.exchange(false);
    log::Write("[FastLoad] Core::DoneForMod -> cache invalidated (wasCached=%d)", wasCached ? 1 : 0);
    g_origCoreDoneForMod();
    g_inDoneForModDepth.fetch_sub(1);
}

void __fastcall Hook_IeDone() {
    const bool enabled      = g_enabled.load();
    const bool shuttingDown = g_shuttingDown.load();
    const bool inModReset   = (g_inDoneForModDepth.load() > 0);
    if (enabled && !shuttingDown && !inModReset && g_ieCached.load() && IsInteractionEntityPopulated()) {
        log::Write("[FastLoad] InteractionEntity::Done skipped (keeping cached scripts in RAM)");
        return;
    }
    g_ieCached.store(false);
    g_origIeDone();
}

void __fastcall Hook_IeReload() {
    const bool enabled      = g_enabled.load();
    const bool shuttingDown = g_shuttingDown.load();
    const bool inModReset   = (g_inDoneForModDepth.load() > 0);
    if (enabled && !shuttingDown && !inModReset && g_ieCached.load() && IsInteractionEntityPopulated()) {
        const uint32_t skips      = g_ieSkipCount.fetch_add(1) + 1;
        const uint64_t estSaved   = g_ieLastLoadMs.load();
        const uint64_t totalSaved = g_ieTotalSavedMs.fetch_add(estSaved) + estSaved;
        log::Write("[FastLoad] InteractionEntity::Reload skipped (#%u, saved ~%llu ms, total ~%llu ms)",
                   skips,
                   static_cast<unsigned long long>(estSaved),
                   static_cast<unsigned long long>(totalSaved));
        return;
    }

    const uint64_t t0 = GetTickCount64();
    g_origIeReload();
    const uint64_t elapsed   = GetTickCount64() - t0;
    const bool     populated = IsInteractionEntityPopulated();
    const uint32_t loads     = g_ieLoadCount.fetch_add(1) + 1;
    g_ieLastLoadMs.store(elapsed);
    g_ieCached.store(populated);
    log::Write("[FastLoad] InteractionEntity::Reload executed (#%u, wall=%llu ms, populated=%d)",
               loads,
               static_cast<unsigned long long>(elapsed),
               populated ? 1 : 0);
}

bool InstallHook(const char* name, void* target, void* detour, void** orig) {
    MH_STATUS st = MH_CreateHook(target, detour, orig);
    if (st != MH_OK) {
        log::Write("[FastLoad] MH_CreateHook failed for %s (0x%p): status=%d",
                   name, target, static_cast<int>(st));
        return false;
    }
    log::Write("[FastLoad] MH_CreateHook ok: %s -> 0x%p", name, target);
    return true;
}

DWORD WINAPI WorkerProc(LPVOID) {
    log::Init();
    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    log::Write("[FastLoad] Module base=0x%p (expected=0x%p)",
               reinterpret_cast<void*>(g_base),
               reinterpret_cast<void*>(offsets::kExpectedImageBase));

    const bool cfgEnabled = ReadOptionalConfigEnabled(g_selfModule);
    g_enabled.store(cfgEnabled);
    if (!cfgEnabled) {
        log::Write("[FastLoad] Disabled via goh_fast_load.ini -> passive proxy mode");
        return 0;
    }

    const bool prologuesOk =
        VerifyPrologue("Core::DoneForMod", offsets::kRvaCoreDoneForMod,
                       offsets::kSigCoreDoneForMod, sizeof(offsets::kSigCoreDoneForMod)) &&
        VerifyPrologue("InteractionEntity::Done", offsets::kRvaIeDone,
                       offsets::kSigIeDone, sizeof(offsets::kSigIeDone)) &&
        VerifyPrologue("InteractionEntity::Reload", offsets::kRvaIeReload,
                       offsets::kSigIeReload, sizeof(offsets::kSigIeReload));

    if (!prologuesOk) {
        log::Write("[FastLoad] Game version mismatch detected: hooks skipped, running in safe passive proxy mode");
        return 0;
    }

    MH_STATUS mhInit = MH_Initialize();
    if (mhInit != MH_OK) {
        log::Write("[FastLoad] MH_Initialize failed: status=%d", static_cast<int>(mhInit));
        return 0;
    }

    bool h1 = InstallHook("Core::DoneForMod",
                          reinterpret_cast<void*>(g_base + offsets::kRvaCoreDoneForMod),
                          reinterpret_cast<void*>(&Hook_CoreDoneForMod),
                          reinterpret_cast<void**>(&g_origCoreDoneForMod));
    bool h2 = InstallHook("InteractionEntity::Done",
                          reinterpret_cast<void*>(g_base + offsets::kRvaIeDone),
                          reinterpret_cast<void*>(&Hook_IeDone),
                          reinterpret_cast<void**>(&g_origIeDone));
    bool h3 = InstallHook("InteractionEntity::Reload",
                          reinterpret_cast<void*>(g_base + offsets::kRvaIeReload),
                          reinterpret_cast<void*>(&Hook_IeReload),
                          reinterpret_cast<void**>(&g_origIeReload));

    if (!h1 || !h2 || !h3) {
        log::Write("[FastLoad] Partial hook creation failed -> aborting hooks");
        MH_Uninitialize();
        return 0;
    }

    MH_STATUS enSt = MH_EnableHook(MH_ALL_HOOKS);
    if (enSt != MH_OK) {
        log::Write("[FastLoad] MH_EnableHook failed: status=%d", static_cast<int>(enSt));
        MH_Uninitialize();
        return 0;
    }

    g_hooksInstalled.store(true);
    log::Write("[FastLoad] Active: all 3 hooks enabled cleanly");
    return 0;
}

} // namespace

void InitializeWorker(HMODULE selfModule) {
    g_selfModule = selfModule;
    HANDLE hThread = CreateThread(nullptr, 0, WorkerProc, nullptr, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
    }
}

void Shutdown(bool processTerminating) {
    g_shuttingDown.store(true);
    if (processTerminating) {
        log::Shutdown();
        return;
    }
    if (g_hooksInstalled.exchange(false)) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    log::Shutdown();
}

} // namespace goh::fastload
