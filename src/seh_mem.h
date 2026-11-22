#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int GohSeh_MatchBytes(uintptr_t addr, const uint8_t* expected, size_t len);
int GohSeh_ReadBytes(uintptr_t addr, uint8_t* outBuf, size_t len);

#ifdef __cplusplus
}
#endif
