#include "fast_load_api.h"
#include "logger.h"

#include <Windows.h>
#include <cwchar>

namespace {

bool g_started = false;

bool IsTargetGameProcess() {
    wchar_t exePath[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return false;
    }

    const wchar_t* base = exePath;
    for (const wchar_t* p = exePath; *p != L'\0'; ++p) {
        if (*p == L'\\' || *p == L'/') {
            base = p + 1;
        }
    }
    return _wcsicmp(base, L"call_to_arms.exe") == 0;
}

void StandaloneLogLine(const char* line) {
    if (line) {
        goh::log::Write("%s", line);
    }
}

DWORD WINAPI StandaloneWorkerProc(LPVOID param) {
    HMODULE selfMod = reinterpret_cast<HMODULE>(param);
    goh::log::Init();
    goh::fastload::HostOptions opts{};
    opts.installModParseSpec    = true;
    opts.patchAllocCounters     = true;
    opts.useOwnMinHookLifecycle = true;
    opts.logFn                  = &StandaloneLogLine;
    goh::fastload::InstallIntoHost(
        reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),
        selfMod,
        opts
    );
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReason, LPVOID lpReserved) {
    switch (ulReason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        if (IsTargetGameProcess()) {
            g_started = true;
            HANDLE hThread = CreateThread(nullptr, 0, StandaloneWorkerProc, hModule, 0, nullptr);
            if (hThread) {
                CloseHandle(hThread);
            }
        }
        break;
    case DLL_PROCESS_DETACH:
        if (g_started) {
            goh::fastload::Shutdown(lpReserved != nullptr);
            goh::log::Shutdown();
            g_started = false;
        }
        break;
    default:
        break;
    }
    return TRUE;
}
