#include "seh_mem.h"
#include "libdeflate.h"

#include <Windows.h>
#include <string.h>

int GohFlSeh_ReadBytes(uintptr_t addr, uint8_t* outBuf, size_t len) {
    if (addr < 0x10000ULL || !outBuf || len == 0) {
        return 0;
    }
    __try {
        memcpy(outBuf, (const void*)addr, len);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int GohFlSeh_MatchBytes(uintptr_t addr, const uint8_t* expected, size_t len) {
    if (addr < 0x10000ULL || !expected || len == 0) {
        return 0;
    }
    __try {
        return memcmp((const void*)addr, expected, len) == 0 ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int GohFlSeh_WriteInt32(uintptr_t addr, int32_t value) {
    if (addr < 0x10000ULL) {
        return 0;
    }
    __try {
        *(volatile int32_t*)addr = value;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int GohFlSeh_PatchByte(uintptr_t addr, uint8_t expected, uint8_t replacement) {
    return GohFlSeh_PatchBytes(addr, &expected, &replacement, 1);
}

int GohFlSeh_PatchBytes(uintptr_t addr, const uint8_t* expected, const uint8_t* replacement, size_t len) {
    if (addr < 0x10000ULL || !expected || !replacement || len == 0) {
        return 0;
    }
    __try {
        uint8_t* ptr = (uint8_t*)addr;
        if (memcmp(ptr, expected, len) != 0) {
            return 0;
        }
        DWORD oldProt = 0;
        if (!VirtualProtect(ptr, len, PAGE_EXECUTE_READWRITE, &oldProt)) {
            return 0;
        }
        memcpy(ptr, replacement, len);
        FlushInstructionCache(GetCurrentProcess(), ptr, len);
        DWORD dummy = 0;
        VirtualProtect(ptr, len, oldProt, &dummy);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static uint16_t ReadU16Le(const uint8_t* p) {
    uint16_t v = 0;
    memcpy(&v, p, 2);
    return v;
}

static uint32_t ReadU32Le(const uint8_t* p) {
    uint32_t v = 0;
    memcpy(&v, p, 4);
    return v;
}

static uint64_t ReadU64Le(const uint8_t* p) {
    uint64_t v = 0;
    memcpy(&v, p, 8);
    return v;
}

int GohFlSeh_ParseMappedZipByLfh(const uint8_t* view, uint64_t fileSize,
                                 uint64_t lfhOffset, uint16_t expectedMethod,
                                 uint32_t compSize, uint32_t crc,
                                 GohFlMappedZipMeta* outMeta) {
    if (!view || !outMeta || lfhOffset > fileSize || (fileSize - lfhOffset) < 30ULL) {
        return 0;
    }
    __try {
        const uint8_t* lfh = view + lfhOffset;
        if (ReadU32Le(lfh + 0) != 0x04034B50u) {
            return 0;
        }
        const uint16_t flags  = ReadU16Le(lfh + 6);
        const uint16_t method = ReadU16Le(lfh + 8);
        if ((flags & 1u) != 0u || method != expectedMethod) {
            return 0;
        }
        const uint16_t fnameLen = ReadU16Le(lfh + 26);
        const uint16_t extraLen = ReadU16Le(lfh + 28);
        const uint64_t dataOff  = lfhOffset + 30ULL + (uint64_t)fnameLen + (uint64_t)extraLen;
        if (dataOff > fileSize || (fileSize - dataOff) < (uint64_t)compSize) {
            return 0;
        }
        outMeta->dataOffset = dataOff;
        outMeta->lfhOffset  = lfhOffset;
        outMeta->compSize   = compSize;
        outMeta->crc        = crc;
        outMeta->method     = method;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int GohFlSeh_ParseMappedZipByCd(const uint8_t* view, uint64_t fileSize,
                                uint64_t byteBeforeZip, uint64_t cdOffset,
                                uint32_t expectedSize, GohFlMappedZipMeta* outMeta) {
    if (!view || !outMeta || byteBeforeZip > fileSize || cdOffset > (fileSize - byteBeforeZip)) {
        return 0;
    }
    const uint64_t cdPos = byteBeforeZip + cdOffset;
    if ((fileSize - cdPos) < 46ULL) {
        return 0;
    }
    __try {
        const uint8_t* cd = view + cdPos;
        if (ReadU32Le(cd + 0) != 0x02014B50u) {
            return 0;
        }
        const uint16_t flags  = ReadU16Le(cd + 8);
        const uint16_t method = ReadU16Le(cd + 10);
        if ((flags & 1u) != 0u || (method != 0u && method != 8u)) {
            return 0;
        }
        const uint32_t crc          = ReadU32Le(cd + 16);
        uint64_t       compSize     = ReadU32Le(cd + 20);
        uint64_t       uncompSize   = ReadU32Le(cd + 24);
        const uint16_t fnameLen     = ReadU16Le(cd + 28);
        const uint16_t extraLen     = ReadU16Le(cd + 30);
        uint64_t       localHdrOff  = ReadU32Le(cd + 42);

        if (uncompSize == 0xFFFFFFFFULL || compSize == 0xFFFFFFFFULL || localHdrOff == 0xFFFFFFFFULL) {
            const uint64_t extraPos = cdPos + 46ULL + (uint64_t)fnameLen;
            if (extraPos > fileSize || (fileSize - extraPos) < (uint64_t)extraLen) {
                return 0;
            }
            const uint8_t* ep = view + extraPos;
            const uint8_t* eEnd = ep + extraLen;
            int foundZip64 = 0;
            while (ep + 4 <= eEnd) {
                const uint16_t hdrId = ReadU16Le(ep + 0);
                const uint16_t sz    = ReadU16Le(ep + 2);
                ep += 4;
                if (ep + sz > eEnd) {
                    return 0;
                }
                if (hdrId == 0x0001u) {
                    const uint8_t* p = ep;
                    const uint8_t* zEnd = ep + sz;
                    if (uncompSize == 0xFFFFFFFFULL) {
                        if (p + 8 > zEnd) return 0;
                        uncompSize = ReadU64Le(p);
                        p += 8;
                    }
                    if (compSize == 0xFFFFFFFFULL) {
                        if (p + 8 > zEnd) return 0;
                        compSize = ReadU64Le(p);
                        p += 8;
                    }
                    if (localHdrOff == 0xFFFFFFFFULL) {
                        if (p + 8 > zEnd) return 0;
                        localHdrOff = ReadU64Le(p);
                        p += 8;
                    }
                    foundZip64 = 1;
                    break;
                }
                ep += sz;
            }
            if (!foundZip64) {
                return 0;
            }
        }

        if (uncompSize != (uint64_t)expectedSize) {
            return 0;
        }
        if (method == 0u && compSize != uncompSize) {
            return 0;
        }
        if (compSize == 0 || compSize > 256ULL * 1024ULL * 1024ULL) {
            return 0;
        }
        if (localHdrOff > fileSize || byteBeforeZip > (fileSize - localHdrOff)) {
            return 0;
        }
        const uint64_t lfhOffset = byteBeforeZip + localHdrOff;
        if ((fileSize - lfhOffset) < 30ULL) {
            return 0;
        }
        const uint8_t* lfh = view + lfhOffset;
        if (ReadU32Le(lfh + 0) != 0x04034B50u) {
            return 0;
        }
        const uint16_t lfhFlags  = ReadU16Le(lfh + 6);
        const uint16_t lfhMethod = ReadU16Le(lfh + 8);
        if ((lfhFlags & 1u) != 0u || lfhMethod != method) {
            return 0;
        }
        const uint16_t lfhFnameLen = ReadU16Le(lfh + 26);
        const uint16_t lfhExtraLen = ReadU16Le(lfh + 28);
        const uint64_t dataOff     = lfhOffset + 30ULL + (uint64_t)lfhFnameLen + (uint64_t)lfhExtraLen;
        if (dataOff > fileSize || (fileSize - dataOff) < compSize) {
            return 0;
        }

        outMeta->dataOffset = dataOff;
        outMeta->lfhOffset  = lfhOffset;
        outMeta->compSize   = (uint32_t)compSize;
        outMeta->crc        = crc;
        outMeta->method     = method;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int GohFlSeh_ExtractMappedZip(const uint8_t* view, const GohFlMappedZipMeta* meta,
                              void* dstBuf, uint32_t expectedSize,
                              int verifyCrc, void* libdeflateDecomp) {
    if (!view || !meta || !dstBuf || expectedSize == 0) {
        return 0;
    }
    __try {
        const uint8_t* payload = view + meta->dataOffset;
        if (meta->method == 0u) {
            memcpy(dstBuf, payload, expectedSize);
        } else {
            size_t actualOut = 0;
            enum libdeflate_result r = libdeflate_deflate_decompress(
                (struct libdeflate_decompressor*)libdeflateDecomp,
                payload, (size_t)meta->compSize,
                dstBuf, (size_t)expectedSize, &actualOut);
            if (r != LIBDEFLATE_SUCCESS || actualOut != (size_t)expectedSize) {
                return 0;
            }
        }
        if (verifyCrc && libdeflate_crc32(0, dstBuf, expectedSize) != meta->crc) {
            return 0;
        }
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
