#pragma once

#include <Windows.h>
#include <cstdint>

namespace goh::fastload {

using LogLineFn = void (*)(const char* line);

struct HostOptions {
    bool      installModParseSpec    = true; // Set false if host already hooks Mod::ParseSpec (0x6ADF90)
    bool      patchAllocCounters     = true; // Set false if host hooks operator new/delete or reads 0x1566E60
    bool      useOwnMinHookLifecycle = true; // Set false if host calls MH_Initialize / MH_EnableHook
    LogLineFn logFn                  = nullptr;
};

struct HostStats {
    bool     hooksInstalled = false;
    bool     enabled        = true;
    bool     ieCached       = false;
    uint32_t loadCount      = 0;
    uint32_t skipCount      = 0;
    uint64_t lastLoadMs     = 0;
    uint64_t totalSavedMs   = 0;
};

// Standalone worker entry point (spawns init thread, manages own MinHook & logger)
void InitializeWorker(HMODULE selfModule);

// Host-embedded entry point (runs synchronously inside host's MinHook worker before MH_EnableHook)
bool InstallIntoHost(uintptr_t moduleBase, HMODULE selfModule, const HostOptions& opts);

void Shutdown(bool processTerminating);

bool IsEnabled();
void SetEnabled(bool enabled);
HostStats GetStats();

} // namespace goh::fastload
