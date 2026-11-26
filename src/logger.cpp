#include "logger.h"

#include <Windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <share.h>

namespace goh::log {
namespace {

CRITICAL_SECTION g_logCs{};
bool g_csReady = false;
FILE* g_file = nullptr;

void EnsureDirRecursive(const wchar_t* path) {
    wchar_t buf[MAX_PATH]{};
    size_t len = wcslen(path);
    if (len == 0 || len >= MAX_PATH) {
        return;
    }
    wcsncpy_s(buf, path, _TRUNCATE);

    for (size_t i = 0; i < len; ++i) {
        if ((buf[i] == L'\\' || buf[i] == L'/') && i > 2) {
            wchar_t saved = buf[i];
            buf[i] = L'\0';
            CreateDirectoryW(buf, nullptr);
            buf[i] = saved;
        }
    }
    CreateDirectoryW(buf, nullptr);
}

bool BuildLogPath(wchar_t* outPath, size_t outChars) {
    wchar_t baseDir[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", baseDir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        n = GetTempPathW(MAX_PATH, baseDir);
        if (n == 0 || n >= MAX_PATH) {
            return false;
        }
    }
    wchar_t logDir[MAX_PATH]{};
    if (swprintf_s(logDir, MAX_PATH, L"%ls\\digitalmindsoft\\gates of hell\\log", baseDir) <= 0) {
        return false;
    }
    EnsureDirRecursive(logDir);
    return swprintf_s(outPath, outChars, L"%ls\\goh_fast_load.log", logDir) > 0;
}

} // namespace

void Init() {
    if (!g_csReady) {
        InitializeCriticalSection(&g_logCs);
        g_csReady = true;
    }
    EnterCriticalSection(&g_logCs);
    if (!g_file) {
        wchar_t path[MAX_PATH]{};
        if (BuildLogPath(path, MAX_PATH)) {
            g_file = _wfsopen(path, L"w", _SH_DENYNO);
        }
    }
    LeaveCriticalSection(&g_logCs);
    Write("=== GoH Fast-Load Cache v2.0.0 initialized (pid=%lu) ===", GetCurrentProcessId());
}

void Shutdown() {
    if (!g_csReady) {
        return;
    }
    Write("=== GoH Fast-Load Cache shutdown ===");
    EnterCriticalSection(&g_logCs);
    if (g_file) {
        fflush(g_file);
        fclose(g_file);
        g_file = nullptr;
    }
    LeaveCriticalSection(&g_logCs);
}

void Write(const char* fmt, ...) {
    if (!g_csReady || !fmt) {
        return;
    }
    SYSTEMTIME st{};
    GetLocalTime(&st);

    char msg[1536]{};
    va_list args;
    va_start(args, fmt);
    vsnprintf_s(msg, sizeof(msg), _TRUNCATE, fmt, args);
    va_end(args);

    EnterCriticalSection(&g_logCs);
    if (g_file) {
        fprintf(g_file, "[%02u:%02u:%02u.%03u][tid=%lu] %s\n",
                st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                GetCurrentThreadId(), msg);
        fflush(g_file);
    }
    LeaveCriticalSection(&g_logCs);
}

} // namespace goh::log
