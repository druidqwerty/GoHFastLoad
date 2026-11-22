#include "seh_mem.h"

#include <Windows.h>
#include <string.h>

int GohSeh_MatchBytes(uintptr_t addr, const uint8_t* expected, size_t len) {
    if (!addr || !expected || len == 0) {
        return 0;
    }
    __try {
        return memcmp((const void*)addr, expected, len) == 0 ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int GohSeh_ReadBytes(uintptr_t addr, uint8_t* outBuf, size_t len) {
    if (!addr || !outBuf || len == 0) {
        return 0;
    }
    __try {
        memcpy(outBuf, (const void*)addr, len);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
