#include "logger.h"

#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <share.h>

namespace {

constexpr const char* kAllVersionExports[17] = {
    "GetFileVersionInfoA",
    "GetFileVersionInfoByHandle",
    "GetFileVersionInfoExA",
    "GetFileVersionInfoExW",
    "GetFileVersionInfoSizeA",
    "GetFileVersionInfoSizeExA",
    "GetFileVersionInfoSizeExW",
    "GetFileVersionInfoSizeW",
    "GetFileVersionInfoW",
    "VerFindFileA",
    "VerFindFileW",
    "VerInstallFileA",
    "VerInstallFileW",
    "VerLanguageNameA",
    "VerLanguageNameW",
    "VerQueryValueA",
    "VerQueryValueW"
};

bool GetLogFileStamp(FILETIME* outTime, ULONGLONG* outSize, bool* outExists) {
    *outExists = false;
    wchar_t appData[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", appData, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return false;
    }
    wchar_t logPath[MAX_PATH]{};
    swprintf_s(logPath, MAX_PATH, L"%ls\\digitalmindsoft\\gates of hell\\log\\goh_fast_load.log", appData);

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(logPath, GetFileExInfoStandard, &fad)) {
        return true;
    }
    *outExists = true;
    *outTime   = fad.ftLastWriteTime;
    *outSize   = (static_cast<ULONGLONG>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    return true;
}

bool SameStamp(bool exA, FILETIME ftA, ULONGLONG szA, bool exB, FILETIME ftB, ULONGLONG szB) {
    if (exA != exB) return false;
    if (!exA) return true;
    return ftA.dwLowDateTime == ftB.dwLowDateTime &&
           ftA.dwHighDateTime == ftB.dwHighDateTime &&
           szA == szB;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    const wchar_t* targetExe = L"G:\\Steam\\steamapps\\common\\Call to Arms - Gates of Hell\\binaries\\x64\\call_to_arms.exe";
    if (argc >= 2 && argv[1] && argv[1][0] != L'\0') {
        targetExe = argv[1];
    }

    wchar_t selfPath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, selfPath, MAX_PATH) == 0) {
        fprintf(stderr, "FAIL: GetModuleFileNameW failed (%lu)\n", GetLastError());
        return 1;
    }
    wchar_t* slash = wcsrchr(selfPath, L'\\');
    if (!slash) {
        fprintf(stderr, "FAIL: cannot resolve directory\n");
        return 1;
    }
    *(slash + 1) = L'\0';

    wchar_t proxyPath[MAX_PATH]{};
    swprintf_s(proxyPath, MAX_PATH, L"%lsVERSION.dll", selfPath);

    FILETIME logTimeBefore{};
    ULONGLONG logSizeBefore = 0;
    bool logExistedBefore   = false;
    GetLogFileStamp(&logTimeBefore, &logSizeBefore, &logExistedBefore);

    HMODULE proxyMod = LoadLibraryW(proxyPath);
    if (!proxyMod) {
        fprintf(stderr, "FAIL: LoadLibraryW(%ls) failed (%lu)\n", proxyPath, GetLastError());
        return 2;
    }

    wchar_t loadedPath[MAX_PATH]{};
    GetModuleFileNameW(proxyMod, loadedPath, MAX_PATH);
    if (_wcsicmp(loadedPath, proxyPath) != 0) {
        fprintf(stderr, "FAIL: loaded module path mismatch: got %ls, expected %ls\n", loadedPath, proxyPath);
        FreeLibrary(proxyMod);
        return 3;
    }
    printf("PASS: Loaded local proxy %ls\n", loadedPath);

    // 1. Verify all 17 exports resolve non-null
    for (int i = 0; i < 17; ++i) {
        FARPROC fn = GetProcAddress(proxyMod, kAllVersionExports[i]);
        if (!fn) {
            fprintf(stderr, "FAIL: Export #%d (%s) resolved to NULL (%lu)\n", i + 1, kAllVersionExports[i], GetLastError());
            FreeLibrary(proxyMod);
            return 4;
        }
    }
    printf("PASS: All 17 version.dll exports resolved cleanly\n");

    // 2. Verify GoH's 3 static imports on call_to_arms.exe -> 1.0.6.9
    using FnGetFileVersionInfoSizeW = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
    using FnGetFileVersionInfoW     = BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
    using FnVerQueryValueW          = BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
    using FnVerLanguageNameW        = DWORD(WINAPI*)(DWORD, LPWSTR, DWORD);

    auto pGetSize = reinterpret_cast<FnGetFileVersionInfoSizeW>(reinterpret_cast<void*>(GetProcAddress(proxyMod, "GetFileVersionInfoSizeW")));
    auto pGetInfo = reinterpret_cast<FnGetFileVersionInfoW>(reinterpret_cast<void*>(GetProcAddress(proxyMod, "GetFileVersionInfoW")));
    auto pQuery   = reinterpret_cast<FnVerQueryValueW>(reinterpret_cast<void*>(GetProcAddress(proxyMod, "VerQueryValueW")));
    auto pLang    = reinterpret_cast<FnVerLanguageNameW>(reinterpret_cast<void*>(GetProcAddress(proxyMod, "VerLanguageNameW")));

    DWORD dummyHandle = 0;
    DWORD infoSize = pGetSize(targetExe, &dummyHandle);
    if (infoSize == 0) {
        fprintf(stderr, "FAIL: GetFileVersionInfoSizeW(%ls) returned 0 (err=%lu)\n", targetExe, GetLastError());
        FreeLibrary(proxyMod);
        return 5;
    }

    BYTE* buf = new BYTE[infoSize]{};
    if (!pGetInfo(targetExe, 0, infoSize, buf)) {
        fprintf(stderr, "FAIL: GetFileVersionInfoW returned FALSE (err=%lu)\n", GetLastError());
        delete[] buf;
        FreeLibrary(proxyMod);
        return 6;
    }

    VS_FIXEDFILEINFO* ffi = nullptr;
    UINT ffiLen = 0;
    if (!pQuery(buf, L"\\", reinterpret_cast<LPVOID*>(&ffi), &ffiLen) || !ffi || ffiLen < sizeof(VS_FIXEDFILEINFO)) {
        fprintf(stderr, "FAIL: VerQueryValueW(\"\\\\\") failed\n");
        delete[] buf;
        FreeLibrary(proxyMod);
        return 7;
    }

    WORD vMaj   = HIWORD(ffi->dwFileVersionMS);
    WORD vMin   = LOWORD(ffi->dwFileVersionMS);
    WORD vBuild = HIWORD(ffi->dwFileVersionLS);
    WORD vRev   = LOWORD(ffi->dwFileVersionLS);
    printf("PASS: call_to_arms.exe VS_FIXEDFILEINFO = %u.%u.%u.%u (bytes=%lu)\n", vMaj, vMin, vBuild, vRev, infoSize);

    if (vMaj != 1 || vMin != 0 || vBuild != 6 || vRev != 9) {
        fprintf(stderr, "FAIL: Expected 1.0.6.9, got %u.%u.%u.%u\n", vMaj, vMin, vBuild, vRev);
        delete[] buf;
        FreeLibrary(proxyMod);
        return 8;
    }

    wchar_t langBuf[128]{};
    DWORD langLen = pLang(0x0409, langBuf, 128);
    if (langLen == 0) {
        fprintf(stderr, "FAIL: VerLanguageNameW(0x0409) returned 0\n");
        delete[] buf;
        FreeLibrary(proxyMod);
        return 9;
    }
    char langUtf8[256]{};
    WideCharToMultiByte(CP_UTF8, 0, langBuf, -1, langUtf8, static_cast<int>(sizeof(langUtf8)), nullptr, nullptr);
    SetConsoleOutputCP(CP_UTF8);
    printf("PASS: VerLanguageNameW(0x0409) = \"%s\"\n", langUtf8);

    delete[] buf;

    // 3. Prove hooks NEVER activate in non-game process and no DX11/graphics DLLs are loaded
    Sleep(150);
    if (GetModuleHandleW(L"d3d11.dll") != nullptr ||
        GetModuleHandleW(L"dxgi.dll") != nullptr) {
        fprintf(stderr, "FAIL: Unexpected DX11/DXGI DLL loaded!\n");
        FreeLibrary(proxyMod);
        return 10;
    }

    FILETIME logTimeAfter{};
    ULONGLONG logSizeAfter = 0;
    bool logExistedAfter   = false;
    GetLogFileStamp(&logTimeAfter, &logSizeAfter, &logExistedAfter);
    if (!SameStamp(logExistedBefore, logTimeBefore, logSizeBefore, logExistedAfter, logTimeAfter, logSizeAfter)) {
        fprintf(stderr, "FAIL: goh_fast_load.log was modified in non-game process!\n");
        FreeLibrary(proxyMod);
        return 11;
    }

    printf("PASS: Passive proxy confirmed in non-game process (no hooks, no log touched)\n");
    FreeLibrary(proxyMod);

    // 4. Smoke-test logger.cpp with _SH_DENYNO and UTF-8
    wchar_t origLocalAppData[MAX_PATH]{};
    DWORD hadOrigEnv = GetEnvironmentVariableW(L"LOCALAPPDATA", origLocalAppData, MAX_PATH);
    wchar_t tempAppData[MAX_PATH]{};
    swprintf_s(tempAppData, MAX_PATH, L"%ls_logtest_%lu", selfPath, GetCurrentProcessId());
    if (!SetEnvironmentVariableW(L"LOCALAPPDATA", tempAppData)) {
        fprintf(stderr, "FAIL: SetEnvironmentVariableW(LOCALAPPDATA) failed\n");
        return 12;
    }

    wchar_t testLogFile[MAX_PATH]{};
    swprintf_s(testLogFile, MAX_PATH, L"%ls\\digitalmindsoft\\gates of hell\\log\\goh_fast_load.log", tempAppData);

    goh::log::Init();
    goh::log::Write("UTF-8 smoke: Fast-Load Cache / Быстрая загрузка");

    FILE* fShared = _wfsopen(testLogFile, L"rb", _SH_DENYNO);
    if (!fShared) {
        goh::log::Shutdown();
        if (hadOrigEnv > 0 && hadOrigEnv < MAX_PATH) {
            SetEnvironmentVariableW(L"LOCALAPPDATA", origLocalAppData);
        }
        fprintf(stderr, "FAIL: _wfsopen(_SH_DENYNO) could not read open log file concurrently\n");
        return 13;
    }
    fclose(fShared);
    goh::log::Shutdown();

    if (hadOrigEnv > 0 && hadOrigEnv < MAX_PATH) {
        SetEnvironmentVariableW(L"LOCALAPPDATA", origLocalAppData);
    }

    FILE* fCheck = nullptr;
    _wfopen_s(&fCheck, testLogFile, L"rb");
    if (!fCheck) {
        fprintf(stderr, "FAIL: logger did not create log file\n");
        return 14;
    }
    char logBuf[4096]{};
    size_t nRead = fread(logBuf, 1, sizeof(logBuf) - 1, fCheck);
    fclose(fCheck);
    logBuf[nRead] = '\0';

    const bool hasInit     = strstr(logBuf, "GoH Fast-Load Cache v1.0.0 initialized") != nullptr;
    const bool hasUtf8Msg  = strstr(logBuf, "Fast-Load Cache") != nullptr;
    const bool hasShutdown = strstr(logBuf, "GoH Fast-Load Cache shutdown") != nullptr;

    DeleteFileW(testLogFile);
    wchar_t dirBuf[MAX_PATH]{};
    swprintf_s(dirBuf, MAX_PATH, L"%ls\\digitalmindsoft\\gates of hell\\log", tempAppData);
    RemoveDirectoryW(dirBuf);
    swprintf_s(dirBuf, MAX_PATH, L"%ls\\digitalmindsoft\\gates of hell", tempAppData);
    RemoveDirectoryW(dirBuf);
    swprintf_s(dirBuf, MAX_PATH, L"%ls\\digitalmindsoft", tempAppData);
    RemoveDirectoryW(dirBuf);
    RemoveDirectoryW(tempAppData);

    if (!hasInit || !hasUtf8Msg || !hasShutdown) {
        fprintf(stderr, "FAIL: logger output incomplete (init=%d utf8=%d shutdown=%d)\n",
                hasInit ? 1 : 0, hasUtf8Msg ? 1 : 0, hasShutdown ? 1 : 0);
        return 15;
    }

    printf("PASS: Logger UTF-8 narrow fprintf test passed (bytes=%zu)\n", nRead);
    return 0;
}
