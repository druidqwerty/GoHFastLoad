#pragma once

#include <cstddef>
#include <cstdint>

namespace goh::fastopt {

// Exact ABI layout of MSVC 14.43 (/MT Release) std::string on x64 (32 bytes).
struct MsvcStdString {
    union {
        char* ptr;
        char  buf[16];
    };
    size_t size;
    size_t cap;

    char* data() noexcept {
        return (cap > 15) ? ptr : buf;
    }
    const char* data() const noexcept {
        return (cap > 15) ? ptr : buf;
    }
};
static_assert(sizeof(MsvcStdString) == 32, "MsvcStdString must be 32 bytes");

// Exact ABI layout of GEM2 eSDLParser (verified at 0x14067D2C0 & 0x14067DA10).
struct SdlKeywordVec {
    void** begin;
    void** end;
    void** cap;
};

struct SdlParserState {
    int32_t        tokenType;      // +0x00
    int32_t        pad04;          // +0x04
    MsvcStdString  tokenText;      // +0x08
    float          floatVal;       // +0x28
    int32_t        pad2C;          // +0x2C
    uint64_t       intVal;         // +0x30
    int32_t        lineNumber;     // +0x38
    int32_t        pad3C;          // +0x3C
    const char*    cursor;         // +0x40
    int32_t        prevTokenType;  // +0x48
    int32_t        pad4C;          // +0x4C
    MsvcStdString  prevTokenText;  // +0x50
    float          prevFloatVal;   // +0x70
    int32_t        pad74;          // +0x74
    uint64_t       prevIntVal;     // +0x78
    int32_t        prevLineNumber; // +0x80
    int32_t        pad84;          // +0x84
    const char*    prevCursor;     // +0x88
    uint8_t        pad90[0x28];    // +0x90..+0xB7
    SdlKeywordVec* kwTableVec;     // +0xB8 (verified at 0x14067DBD8)
};
static_assert(sizeof(SdlParserState) == 0xC0, "SdlParserState must be 0xC0 bytes");
static_assert(offsetof(SdlParserState, tokenText) == 0x08, "tokenText offset");
static_assert(offsetof(SdlParserState, lineNumber) == 0x38, "lineNumber offset");
static_assert(offsetof(SdlParserState, cursor) == 0x40, "cursor offset");
static_assert(offsetof(SdlParserState, prevTokenType) == 0x48, "prevTokenType offset");
static_assert(offsetof(SdlParserState, prevTokenText) == 0x50, "prevTokenText offset");
static_assert(offsetof(SdlParserState, prevCursor) == 0x88, "prevCursor offset");
static_assert(offsetof(SdlParserState, kwTableVec) == 0xB8, "kwTableVec offset");

// Exact ABI layout of GEM2 eSDLReader (verified at 0x140680F10 & 0x14067FFB0).
struct SdlReaderState {
    uint8_t          pad00[0x10];    // +0x00
    int32_t          skipDepth;      // +0x10
    int32_t          pad14;          // +0x14
    SdlParserState** stackBegin;     // +0x18
    SdlParserState** stackEnd;       // +0x20
    uint8_t          pad28[0x22];    // +0x28..+0x49
    uint8_t          inMacroFlag;    // +0x4A
    uint8_t          pad4B[5];       // +0x4B..+0x4F
    int32_t*         condBegin;      // +0x50
    int32_t*         condEnd;        // +0x58
    uint8_t          pad60[8];       // +0x60..+0x67
    MsvcStdString    curDirective;   // +0x68
    MsvcStdString    prevDirective;  // +0x88
};
static_assert(offsetof(SdlReaderState, skipDepth) == 0x10, "skipDepth offset");
static_assert(offsetof(SdlReaderState, stackBegin) == 0x18, "stackBegin offset");
static_assert(offsetof(SdlReaderState, stackEnd) == 0x20, "stackEnd offset");
static_assert(offsetof(SdlReaderState, inMacroFlag) == 0x4A, "inMacroFlag offset");
static_assert(offsetof(SdlReaderState, condBegin) == 0x50, "condBegin offset");
static_assert(offsetof(SdlReaderState, condEnd) == 0x58, "condEnd offset");
static_assert(offsetof(SdlReaderState, curDirective) == 0x68, "curDirective offset");
static_assert(offsetof(SdlReaderState, prevDirective) == 0x88, "prevDirective offset");

using EngineStringAssignFn = MsvcStdString*(__fastcall*)(MsvcStdString* dst, const char* src, size_t len);
using EnginePostTokenFn    = void(__fastcall*)(SdlParserState* parser);

// Assigns [src, src+len) into an engine MsvcStdString in-place if capacity suffices,
// falling back to engineAssign only when reallocation on the engine's CRT heap is required.
void AssignEngineString(MsvcStdString* dst, const char* src, size_t len,
                        EngineStringAssignFn engineAssign) noexcept;

// Compiled 100% bit-exact replacement for GEM2 eSDLParser::NextToken (0x14067D2C0).
bool FastSdlNextToken(SdlParserState* p,
                      EngineStringAssignFn engineAssign,
                      EnginePostTokenFn enginePostToken) noexcept;

// Zero-mutation, zero-allocation read-only peek for eSDLReader::CheckTokenType (0x14067EE50).
// Returns true if the result was determined with 100% certainty (stored in *outMatch),
// or false if caller must fall back to original CheckTokenType (e.g. preprocessor/macro/keyword/EOF-stack).
bool TryPeekSdlTokenType(const SdlReaderState* reader,
                         int32_t expectedType,
                         bool* outMatch) noexcept;

// Fast case-insensitive ASCII FNV-1a hash + equality for action factory lookup.
uint64_t HashLowerAsciiFnv1a(const char* s, size_t len) noexcept;
bool EqualsIgnoreCaseAscii(const char* a, size_t aLen, const char* b) noexcept;

// O(N) linear macro parameter substitution (bit-exact replacement for GEM2 0x14067D620).
// Params must be provided in reverse lexicographical order (same order as std::map rbegin..rend).
struct MacroParamKV {
    const char* key;
    size_t      keyLen;
    const char* val;
    size_t      valLen;
};

// Substitutes "%<key>" -> "<val>" in `body` into `outBuf` (reusable scratch string on DLL heap).
// Returns true if any replacement occurred (caller should assign outBuf to body), false if unchanged.
bool FastSubstituteMacroParams(const char* body, size_t bodyLen,
                               const MacroParamKV* revParams, size_t paramCount,
                               char** outPtr, size_t* outLen,
                               void* scratchState) noexcept;

// Simple reusable scratch buffers (owned by caller / thread_local) to avoid allocations.
struct MacroSubScratch {
    char*  bufA = nullptr;
    size_t capA = 0;
    char*  bufB = nullptr;
    size_t capB = 0;
    ~MacroSubScratch();
};

// Returns false without modifying buffer if any byte >= 0x80 is present (caller falls back to ICU).
bool FastToLowerAsciiInPlace(char* data, size_t len) noexcept;
bool FastToUpperAsciiInPlace(char* data, size_t len) noexcept;
bool FastNormalizePathAsciiInPlace(char* data, size_t len) noexcept;

// Buffer-to-buffer ASCII case fold; returns false if any byte >= 0x80 or srcLen >= dstCap.
bool FastToLowerAsciiCopy(const char* src, size_t srcLen, char* dst, size_t dstCap) noexcept;
bool FastToUpperAsciiCopy(const char* src, size_t srcLen, char* dst, size_t dstCap) noexcept;

// True if unescape needs to run (i.e. string contains '\\').
bool UnescapeNeedsWork(const char* data, size_t len) noexcept;

// Exact bit-for-bit replica of GEM2 eString 32-bit MurmurHash2 (0x14055E730) on ASCII-lowercased bytes.
// Returns false if any byte >= 0x80 (caller falls back to engine eString ctor).
bool TryHashLowerAsciiMurmur2(const char* src, size_t len, uint64_t* outHash) noexcept;

// Runtime CPUID check for SSE4.1 + PCLMULQDQ hardware IEEE 802.3 CRC32 support.
bool HasPclmulCrc32Support() noexcept;

// Hardware PCLMULQDQ IEEE 802.3 CRC32 (100% bit-exact replacement for GEM2 0x1404191F0).
// Caller must ensure HasPclmulCrc32Support() is true before invoking.
uint32_t FastCrc32Pclmul(uint32_t initCrc, const uint8_t* buf, uint32_t len) noexcept;

} // namespace goh::fastopt
