#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int GohFlSeh_ReadBytes(uintptr_t addr, uint8_t* outBuf, size_t len);
int GohFlSeh_MatchBytes(uintptr_t addr, const uint8_t* expected, size_t len);
int GohFlSeh_WriteInt32(uintptr_t addr, int32_t value);
int GohFlSeh_PatchByte(uintptr_t addr, uint8_t expected, uint8_t replacement);
int GohFlSeh_PatchBytes(uintptr_t addr, const uint8_t* expected, const uint8_t* replacement, size_t len);

// SEH-safe zero-copy ZIP Central Directory + Local File Header parser over memory-mapped .pak view.
// Returns 1 on valid STORED/DEFLATE entry matching expectedSize, 0 on mismatch/unsupported/page-error.
typedef struct GohFlMappedZipMeta {
    uint64_t dataOffset;
    uint64_t lfhOffset;
    uint32_t compSize;
    uint32_t crc;
    uint16_t method;
} GohFlMappedZipMeta;

int GohFlSeh_ParseMappedZipByCd(const uint8_t* view, uint64_t fileSize,
                                uint64_t byteBeforeZip, uint64_t cdOffset,
                                uint32_t expectedSize, GohFlMappedZipMeta* outMeta);

int GohFlSeh_ParseMappedZipByLfh(const uint8_t* view, uint64_t fileSize,
                                 uint64_t lfhOffset, uint16_t expectedMethod,
                                 uint32_t compSize, uint32_t crc,
                                 GohFlMappedZipMeta* outMeta);

// SEH-safe zero-copy STORED memcpy or libdeflate_deflate_decompress directly from mapped .pak view.
// Returns 1 on success, 0 on error or EXCEPTION_IN_PAGE_ERROR.
int GohFlSeh_ExtractMappedZip(const uint8_t* view, const GohFlMappedZipMeta* meta,
                              void* dstBuf, uint32_t expectedSize,
                              int verifyCrc, void* libdeflateDecomp);

#ifdef __cplusplus
}
#endif
