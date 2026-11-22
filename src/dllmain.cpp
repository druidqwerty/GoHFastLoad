#include "fast_load.h"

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

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReason, LPVOID lpReserved) {
    switch (ulReason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        if (IsTargetGameProcess()) {
            g_started = true;
            goh::fastload::InitializeWorker(hModule);
        }
        break;
    case DLL_PROCESS_DETACH:
        if (g_started) {
            goh::fastload::Shutdown(lpReserved != nullptr);
            g_started = false;
        }
        break;
    default:
        break;
    }
    return TRUE;
}
