#include "sdl_lexer_fast.h"

#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <smmintrin.h>
#include <wmmintrin.h>

namespace goh::fastopt {
namespace {

// Character classification bitflags matching GEM2 eSDLParser DFA at 0x14067D2C0:
// - kWs:    \t (9), \n (10), \r (13), ' ' (32), '=' (61)  [r10 = 0x2000000100002600]
// - kIdent: A-Z, a-z, '_', 0xC0..0xFF                     [r11 = 0x3ffffff43ffffff + (uint8)(c+0x40)<=0x3f]
// - kDigit: 0-9
// - kHex:   A-F, a-f (plus digits handled separately)
constexpr uint8_t kWs    = 0x01;
constexpr uint8_t kIdent = 0x02;
constexpr uint8_t kDigit = 0x04;
constexpr uint8_t kHex   = 0x08;
constexpr uint8_t kIdCont = kIdent | kDigit;

constexpr uint8_t MakeCharClass(unsigned c) noexcept {
    uint8_t f = 0;
    if (c == '\t' || c == '\n' || c == '\r' || c == ' ' || c == '=') {
        f |= kWs;
    }
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || (c >= 0xC0 && c <= 0xFF)) {
        f |= kIdent;
    }
    if (c >= '0' && c <= '9') {
        f |= kDigit;
    }
    if ((c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')) {
        f |= kHex;
    }
    return f;
}

struct CharTables {
    uint8_t cls[256]{};
    uint8_t lower[256]{};
    uint8_t upper[256]{};
    uint8_t normPath[256]{};

    constexpr CharTables() noexcept {
        for (unsigned i = 0; i < 256; ++i) {
            cls[i] = MakeCharClass(i);
            lower[i] = (i >= 'A' && i <= 'Z') ? static_cast<uint8_t>(i + 32) : static_cast<uint8_t>(i);
            upper[i] = (i >= 'a' && i <= 'z') ? static_cast<uint8_t>(i - 32) : static_cast<uint8_t>(i);
            normPath[i] = (i == '\\') ? static_cast<uint8_t>('/') : lower[i];
        }
    }
};

constexpr CharTables kTables{};

} // namespace

void AssignEngineString(MsvcStdString* dst, const char* src, size_t len,
                        EngineStringAssignFn engineAssign) noexcept {
    if (len == 0) {
        dst->size = 0;
        dst->data()[0] = '\0';
        return;
    }
    if (len <= dst->cap) {
        char* buf = dst->data();
        if (buf != src) {
            std::memmove(buf, src, len);
        }
        buf[len] = '\0';
        dst->size = len;
        return;
    }
    engineAssign(dst, src, len);
}

static inline void CopyEngineStringFast(MsvcStdString* dst, const MsvcStdString* src,
                                        EngineStringAssignFn engineAssign) noexcept {
    const size_t len = src->size;
    if (len == 0) {
        dst->size = 0;
        dst->data()[0] = '\0';
        return;
    }
    if (src->cap <= 15 && dst->cap <= 15) {
        std::memcpy(dst->buf, src->buf, 16);
        dst->size = len;
        return;
    }
    AssignEngineString(dst, src->data(), len, engineAssign);
}

static inline bool TryFastParseDecimalInt64(const char* s, size_t len, int64_t* outVal) noexcept {
    if (len == 0 || len > 18) {
        return false;
    }
    size_t i = 0;
    bool neg = false;
    if (s[0] == '-') {
        neg = true;
        i = 1;
    } else if (s[0] == '+') {
        i = 1;
    }
    if (i >= len) {
        return false;
    }
    uint64_t acc = 0;
    for (; i < len; ++i) {
        const unsigned d = static_cast<unsigned>(static_cast<unsigned char>(s[i]) - '0');
        if (d > 9u) {
            return false;
        }
        acc = acc * 10u + d;
    }
    *outVal = neg ? -static_cast<int64_t>(acc) : static_cast<int64_t>(acc);
    return true;
}

bool FastSdlNextToken(SdlParserState* p,
                      EngineStringAssignFn engineAssign,
                      EnginePostTokenFn enginePostToken) noexcept {
    // 1. Copy current token state into prev token state (identical to 0x14067D2D8..0x14067D340)
    p->prevTokenType = p->tokenType;
    CopyEngineStringFast(&p->prevTokenText, &p->tokenText, engineAssign);
    p->prevFloatVal   = p->floatVal;
    p->prevIntVal     = p->intVal;
    p->prevLineNumber = p->lineNumber;
    p->prevCursor     = p->cursor;

    const char* cur = p->cursor;
    int32_t line = p->lineNumber;

    // 2. State 0 loop: skip whitespace (\t, \n, \r, ' ', '=') and ';' line comments
    for (;;) {
        unsigned char c = static_cast<unsigned char>(*cur);
        if (c == 0) {
            p->cursor = cur;
            p->lineNumber = line;
            p->tokenType = 0;
            return false;
        }

        // Fast whitespace skip (covers spaces, tabs, newlines, '=')
        if (kTables.cls[c] & kWs) {
            do {
                if (c == '\n') {
                    ++line;
                }
                ++cur;
                c = static_cast<unsigned char>(*cur);
            } while (kTables.cls[c] & kWs);
            if (c == 0) {
                p->cursor = cur;
                p->lineNumber = line;
                p->tokenType = 0;
                return false;
            }
        }

        // State 1: ';' comment until '\n' or '\r' (or EOF)
        if (c == ';') {
            ++cur;
            for (;;) {
                c = static_cast<unsigned char>(*cur);
                if (c == 0) {
                    p->cursor = cur;
                    p->lineNumber = line;
                    p->tokenType = 0;
                    return false;
                }
                if (c == '\n') {
                    ++line;
                    ++cur;
                    break;
                }
                if (c == '\r') {
                    ++cur;
                    break;
                }
                ++cur;
            }
            continue;
        }

        // Now dispatch the first non-ws, non-comment byte in exact state-0 rule order!
        const char* tokStart = nullptr;
        const char* tokEnd   = nullptr;
        int32_t tokType      = -1;

        if ((kTables.cls[c] & kIdent) || c == '%') {
            // State 8: identifier (starts with kIdent or '%', continues with kIdent | kDigit)
            tokStart = cur;
            ++cur;
            while (kTables.cls[static_cast<unsigned char>(*cur)] & kIdCont) {
                ++cur;
            }
            tokEnd = cur;
            tokType = 1;
        } else if (c == '{') {
            // State 11: '{' consumed (act=1); if next is '#', enter state 12 and collect '#'/+-/ident/digit
            ++cur;
            if (*cur == '#') {
                tokStart = cur;
                ++cur;
                for (;;) {
                    unsigned char nc = static_cast<unsigned char>(*cur);
                    if ((kTables.cls[nc] & kIdCont) || nc == '#' || nc == '-' || nc == '+') {
                        ++cur;
                    } else {
                        break;
                    }
                }
                tokEnd = cur;
            }
            tokType = 4;
        } else if (c == '}') {
            ++cur;
            tokType = 5;
        } else if (c == '"') {
            // State 2 / State 3: double-quoted string with '\' escape
            ++cur;
            tokStart = cur;
            for (;;) {
                unsigned char nc = static_cast<unsigned char>(*cur);
                if (nc == '"') {
                    tokEnd = cur;
                    ++cur;
                    tokType = 3;
                    break;
                }
                if (nc == '\\') {
                    ++cur;
                    unsigned char esc = static_cast<unsigned char>(*cur);
                    if (esc == 0) {
                        // Matches original: state 3 on '\0' consumes nothing, stays in state 2, exits loop as EOF
                        p->cursor = cur;
                        p->lineNumber = line;
                        p->tokenType = 0;
                        return false;
                    }
                    if (esc == '\n') {
                        ++line;
                    }
                    ++cur;
                    continue;
                }
                if (nc == '\n' || nc == '\r') {
                    // Unterminated string before newline -> error token -1, newline NOT consumed
                    tokEnd = cur;
                    tokType = -1;
                    break;
                }
                if (nc == 0) {
                    p->cursor = cur;
                    p->lineNumber = line;
                    p->tokenType = 0;
                    return false;
                }
                ++cur;
            }
            if (tokEnd == tokStart) {
                tokStart = nullptr;
            }
        } else if (c == '(') {
            ++cur;
            tokType = 7;
        } else if (c == ')') {
            ++cur;
            tokType = 8;
        } else if (c == '0') {
            // State 9: '0' -> 'x' (state 10 hex) | digit (state 5 int) | '.' (state 6 float) | else int '0'
            tokStart = cur;
            ++cur;
            unsigned char nc = static_cast<unsigned char>(*cur);
            if (nc == 'x') {
                // Note: state 9 rule (4, 'x', 10, act=1, 0) consumes 'x' WITHOUT adding 'x' to tokEnd!
                // Wait: in original DFA: tokStart='0', tokEnd='0', 'x' has act=1 (not added),
                // then hex digits have act=2 so tokEnd advances past 'x' (token text is "0x..." if digits follow,
                // or "0" if no hex digits follow!). Replicate that exact pointer span!
                ++cur;
                const char* afterX = cur;
                while (kTables.cls[static_cast<unsigned char>(*cur)] & (kDigit | kHex)) {
                    ++cur;
                }
                tokEnd = (cur > afterX) ? cur : (tokStart + 1);
                tokType = 12;
            } else if (nc >= '0' && nc <= '9') {
                // State 5
                goto parse_state_5;
            } else if (nc == '.') {
                // State 6
                ++cur;
                goto parse_state_6;
            } else {
                tokEnd = cur;
                tokType = 11;
            }
        } else if (c >= '1' && c <= '9') {
            tokStart = cur;
            ++cur;
        parse_state_5:
            while (static_cast<unsigned char>(*cur) >= '0' && static_cast<unsigned char>(*cur) <= '9') {
                ++cur;
            }
            if (*cur == '.') {
                ++cur;
            parse_state_6:
                while (static_cast<unsigned char>(*cur) >= '0' && static_cast<unsigned char>(*cur) <= '9') {
                    ++cur;
                }
                if (*cur == 'e' || *cur == 'E') {
                    ++cur;
                parse_state_7:
                    for (;;) {
                        unsigned char ec = static_cast<unsigned char>(*cur);
                        if ((ec >= '0' && ec <= '9') || ec == '-' || ec == '+') {
                            ++cur;
                        } else {
                            break;
                        }
                    }
                }
                tokEnd = cur;
                tokType = 10;
            } else if (*cur == 'e' || *cur == 'E') {
                ++cur;
                goto parse_state_7;
            } else {
                tokEnd = cur;
                tokType = 11;
            }
        } else if (c == '-' || c == '+') {
            // State 4: if next char is digit -> State 5, else operator token 13
            tokStart = cur;
            ++cur;
            if (static_cast<unsigned char>(*cur) >= '0' && static_cast<unsigned char>(*cur) <= '9') {
                goto parse_state_5;
            }
            tokEnd = cur;
            tokType = 13;
        } else if (c == '*' || c == '/') {
            tokStart = cur;
            ++cur;
            tokEnd = cur;
            tokType = 13;
        } else {
            // State 0 catch-all: (6, 32, 13, act=0, tok=-1) -> does NOT advance cursor!
            tokStart = nullptr;
            tokEnd = nullptr;
            tokType = -1;
        }

        // Commit state
        p->cursor = cur;
        p->lineNumber = line;
        const size_t tokLen = (tokStart && tokEnd > tokStart) ? static_cast<size_t>(tokEnd - tokStart) : 0;
        if (tokLen > 0) {
            if (tokLen <= p->tokenText.cap) {
                char* dstBuf = p->tokenText.data();
                std::memcpy(dstBuf, tokStart, tokLen);
                dstBuf[tokLen] = '\0';
                p->tokenText.size = tokLen;
            } else {
                engineAssign(&p->tokenText, tokStart, tokLen);
            }
        } else {
            p->tokenText.size = 0;
            p->tokenText.data()[0] = '\0';
        }
        p->tokenType = tokType;

        // PostToken (0x14067DA10) only acts on token types 1, 4, 10, 11, 12.
        // Inline the ultra-hot no-op / simple-int cases to avoid millions of indirect calls:
        if (tokType == 1) {
            const SdlKeywordVec* kw = p->kwTableVec;
            if (kw && kw->begin != kw->end && *(kw->end - 1) != nullptr) {
                enginePostToken(p);
            }
        } else if (tokType == 4) {
            if (tokLen > 0) {
                enginePostToken(p);
            }
        } else if (tokType == 11) {
            int64_t iv = 0;
            if (tokLen > 0 && TryFastParseDecimalInt64(tokStart, tokLen, &iv)) {
                p->intVal = static_cast<uint64_t>(iv);
                p->floatVal = static_cast<float>(iv);
            } else {
                enginePostToken(p);
            }
        } else if (tokType == 10 || tokType == 12) {
            enginePostToken(p);
        }
        return true;
    }
}

bool TryPeekSdlTokenType(const SdlReaderState* reader,
                         int32_t expectedType,
                         bool* outMatch) noexcept {
    if (!reader || !outMatch) {
        return false;
    }
    // Bail out on active macro/skip state or empty parser stack
    if (reader->skipDepth != 0 || reader->inMacroFlag != 0) {
        return false;
    }
    if (!reader->stackBegin || !reader->stackEnd || reader->stackEnd <= reader->stackBegin) {
        return false;
    }
    const SdlParserState* p = *(reader->stackEnd - 1);
    if (!p || !p->cursor) {
        return false;
    }

    const char* cur = p->cursor;
    for (;;) {
        unsigned char c = static_cast<unsigned char>(*cur);
        if (kTables.cls[c] & kWs) {
            do {
                ++cur;
                c = static_cast<unsigned char>(*cur);
            } while (kTables.cls[c] & kWs);
        }
        if (c == ';') {
            ++cur;
            while (*cur != '\0' && *cur != '\n' && *cur != '\r') {
                ++cur;
            }
            if (*cur == '\n' || *cur == '\r') {
                ++cur;
            }
            continue;
        }
        break;
    }

    const unsigned char c = static_cast<unsigned char>(*cur);
    if (c == 0) {
        // If nested include stack > 1, EOF pops parent file and continues -> fallback
        if ((reader->stackEnd - reader->stackBegin) > 1) {
            return false;
        }
        *outMatch = (expectedType == 0);
        return true;
    }
    if (c == '(' || c == ')') {
        // Preprocessor / macro expansion -> fallback
        return false;
    }
    if (c == '{') {
        if (cur[1] == '#') {
            // Preprocessor directive {#ifdef/...} -> fallback
            return false;
        }
        *outMatch = (expectedType == 4);
        return true;
    }
    if (c == '}') {
        *outMatch = (expectedType == 5);
        return true;
    }
    if (c == '"') {
        // Verify string terminates cleanly on this line (not syntax error -1 or EOF)
        const char* q = cur + 1;
        for (;;) {
            const unsigned char nc = static_cast<unsigned char>(*q);
            if (nc == '"') {
                *outMatch = (expectedType == 3);
                return true;
            }
            if (nc == '\\') {
                if (q[1] == '\0') {
                    return false;
                }
                q += 2;
                continue;
            }
            if (nc == '\0' || nc == '\n' || nc == '\r') {
                return false;
            }
            ++q;
        }
    }
    if ((kTables.cls[c] & kIdent) || c == '%') {
        // Identifier becomes tokenType 1 or 2 (if keyword).
        // In 0x14067EE90: expectedType==1 matches (1 || 2); expectedType==2 requires kwId match.
        if (expectedType == 2) {
            return false;
        }
        *outMatch = (expectedType == 1);
        return true;
    }
    if ((c >= '0' && c <= '9') ||
        ((c == '-' || c == '+') && static_cast<unsigned char>(cur[1]) >= '0' && static_cast<unsigned char>(cur[1]) <= '9')) {
        // Number becomes tokenType 10 (float) or 11 (int/hex-converted-to-int).
        // In 0x14067EE90: expectedType==9 matches (10 || 11).
        if (expectedType == 10 || expectedType == 11) {
            return false;
        }
        *outMatch = (expectedType == 9);
        return true;
    }
    if (c == '-' || c == '+' || c == '*' || c == '/') {
        *outMatch = (expectedType == 13);
        return true;
    }
    // Catch-all unknown char -> tokenType -1
    *outMatch = (expectedType == -1);
    return true;
}

uint64_t HashLowerAsciiFnv1a(const char* s, size_t len) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= static_cast<uint64_t>(kTables.lower[static_cast<unsigned char>(s[i])]);
        h *= 1099511628211ULL;
    }
    return h;
}

bool EqualsIgnoreCaseAscii(const char* a, size_t aLen, const char* b) noexcept {
    for (size_t i = 0; i < aLen; ++i) {
        const unsigned char bc = static_cast<unsigned char>(b[i]);
        if (bc == 0 || kTables.lower[static_cast<unsigned char>(a[i])] != kTables.lower[bc]) {
            return false;
        }
    }
    return b[aLen] == '\0';
}

MacroSubScratch::~MacroSubScratch() {
    std::free(bufA);
    std::free(bufB);
}

static inline void ScratchAppend(char** buf, size_t* cap, size_t* len, const char* src, size_t n) noexcept {
    if (n == 0) {
        return;
    }
    const size_t need = *len + n;
    if (need > *cap) {
        size_t newCap = (*cap == 0) ? 4096 : (*cap * 2);
        while (newCap < need) {
            newCap *= 2;
        }
        char* next = static_cast<char*>(std::realloc(*buf, newCap));
        if (!next) {
            return;
        }
        *buf = next;
        *cap = newCap;
    }
    std::memcpy(*buf + *len, src, n);
    *len = need;
}

bool FastSubstituteMacroParams(const char* body, size_t bodyLen,
                               const MacroParamKV* revParams, size_t paramCount,
                               char** outPtr, size_t* outLen,
                               void* scratchState) noexcept {
    if (bodyLen == 0 || paramCount == 0 || !scratchState) {
        return false;
    }
    const char* firstPct = static_cast<const char*>(std::memchr(body, '%', bodyLen));
    if (!firstPct) {
        return false;
    }

    auto* sc = static_cast<MacroSubScratch*>(scratchState);

    // Check if single-pass O(N) is 100% mathematically equivalent to multi-pass reverse-order replacement:
    // Safe when: no key is empty, no value contains '%', AND (paramCount == 1 OR body has no "%%").
    bool canSinglePass = true;
    for (size_t i = 0; i < paramCount; ++i) {
        if (revParams[i].keyLen == 0) {
            canSinglePass = false;
            break;
        }
        if (paramCount > 1 && revParams[i].valLen > 0 &&
            std::memchr(revParams[i].val, '%', revParams[i].valLen) != nullptr) {
            canSinglePass = false;
            break;
        }
    }
    if (canSinglePass && paramCount > 1) {
        // Check if body contains "%%"
        const char* p = firstPct;
        const char* end = body + bodyLen;
        while (p < end) {
            if (p + 1 < end && p[1] == '%') {
                canSinglePass = false;
                break;
            }
            p = static_cast<const char*>(std::memchr(p + 1, '%', static_cast<size_t>(end - (p + 1))));
            if (!p) {
                break;
            }
        }
    }

    if (canSinglePass) {
        size_t lenA = 0;
        const char* end = body + bodyLen;
        const char* lastCopied = body;
        const char* cur = firstPct;
        bool changed = false;

        while (cur < end) {
            const size_t remAfterPct = static_cast<size_t>(end - (cur + 1));
            size_t matchedIdx = paramCount;
            for (size_t i = 0; i < paramCount; ++i) {
                const size_t kLen = revParams[i].keyLen;
                if (kLen <= remAfterPct && std::memcmp(cur + 1, revParams[i].key, kLen) == 0) {
                    matchedIdx = i;
                    break;
                }
            }
            if (matchedIdx < paramCount) {
                if (!changed) {
                    changed = true;
                }
                ScratchAppend(&sc->bufA, &sc->capA, &lenA, lastCopied, static_cast<size_t>(cur - lastCopied));
                ScratchAppend(&sc->bufA, &sc->capA, &lenA, revParams[matchedIdx].val, revParams[matchedIdx].valLen);
                cur += 1 + revParams[matchedIdx].keyLen;
                lastCopied = cur;
            } else {
                ++cur;
            }
            if (cur >= end) {
                break;
            }
            cur = static_cast<const char*>(std::memchr(cur, '%', static_cast<size_t>(end - cur)));
            if (!cur) {
                break;
            }
        }

        if (!changed) {
            return false;
        }
        ScratchAppend(&sc->bufA, &sc->capA, &lenA, lastCopied, static_cast<size_t>(end - lastCopied));
        *outPtr = sc->bufA;
        *outLen = lenA;
        return true;
    }

    // General multi-pass O(N * paramCount) ping-pong streaming (zero quadratic memmove, 100% bit-exact!)
    const char* curSrc = body;
    size_t curLen = bodyLen;
    bool usingAAsDst = true;
    bool anyChanged = false;

    for (size_t i = 0; i < paramCount; ++i) {
        const char* p = static_cast<const char*>(std::memchr(curSrc, '%', curLen));
        if (!p) {
            break;
        }
        const char* k = revParams[i].key;
        const size_t kLen = revParams[i].keyLen;
        const char* v = revParams[i].val;
        const size_t vLen = revParams[i].valLen;

        char** dstBuf = usingAAsDst ? &sc->bufA : &sc->bufB;
        size_t* dstCap = usingAAsDst ? &sc->capA : &sc->capB;
        size_t dstLen = 0;
        const char* end = curSrc + curLen;
        const char* lastCopied = curSrc;
        bool passChanged = false;

        while (p < end) {
            const size_t remAfterPct = static_cast<size_t>(end - (p + 1));
            if (kLen <= remAfterPct && (kLen == 0 || std::memcmp(p + 1, k, kLen) == 0)) {
                passChanged = true;
                ScratchAppend(dstBuf, dstCap, &dstLen, lastCopied, static_cast<size_t>(p - lastCopied));
                ScratchAppend(dstBuf, dstCap, &dstLen, v, vLen);
                p += 1 + kLen;
                lastCopied = p;
            } else {
                ++p;
            }
            if (p >= end) {
                break;
            }
            p = static_cast<const char*>(std::memchr(p, '%', static_cast<size_t>(end - p)));
            if (!p) {
                break;
            }
        }

        if (passChanged) {
            ScratchAppend(dstBuf, dstCap, &dstLen, lastCopied, static_cast<size_t>(end - lastCopied));
            curSrc = *dstBuf;
            curLen = dstLen;
            usingAAsDst = !usingAAsDst;
            anyChanged = true;
        }
    }

    if (!anyChanged) {
        return false;
    }
    *outPtr = const_cast<char*>(curSrc);
    *outLen = curLen;
    return true;
}

bool FastToLowerAsciiInPlace(char* data, size_t len) noexcept {
    uint8_t orAll = 0;
    for (size_t i = 0; i < len; ++i) {
        orAll |= static_cast<uint8_t>(data[i]);
    }
    if (orAll & 0x80u) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        data[i] = static_cast<char>(kTables.lower[static_cast<uint8_t>(data[i])]);
    }
    return true;
}

bool FastToUpperAsciiInPlace(char* data, size_t len) noexcept {
    uint8_t orAll = 0;
    for (size_t i = 0; i < len; ++i) {
        orAll |= static_cast<uint8_t>(data[i]);
    }
    if (orAll & 0x80u) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        data[i] = static_cast<char>(kTables.upper[static_cast<uint8_t>(data[i])]);
    }
    return true;
}

bool FastNormalizePathAsciiInPlace(char* data, size_t len) noexcept {
    uint8_t orAll = 0;
    for (size_t i = 0; i < len; ++i) {
        orAll |= static_cast<uint8_t>(data[i]);
    }
    if (orAll & 0x80u) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        data[i] = static_cast<char>(kTables.normPath[static_cast<uint8_t>(data[i])]);
    }
    return true;
}

bool FastToLowerAsciiCopy(const char* src, size_t srcLen, char* dst, size_t dstCap) noexcept {
    if (srcLen >= dstCap) {
        return false;
    }
    uint8_t orAll = 0;
    for (size_t i = 0; i < srcLen; ++i) {
        const uint8_t b = static_cast<uint8_t>(src[i]);
        orAll |= b;
        dst[i] = static_cast<char>(kTables.lower[b]);
    }
    if (orAll & 0x80u) {
        return false;
    }
    dst[srcLen] = '\0';
    return true;
}

bool FastToUpperAsciiCopy(const char* src, size_t srcLen, char* dst, size_t dstCap) noexcept {
    if (srcLen >= dstCap) {
        return false;
    }
    uint8_t orAll = 0;
    for (size_t i = 0; i < srcLen; ++i) {
        const uint8_t b = static_cast<uint8_t>(src[i]);
        orAll |= b;
        dst[i] = static_cast<char>(kTables.upper[b]);
    }
    if (orAll & 0x80u) {
        return false;
    }
    dst[srcLen] = '\0';
    return true;
}

bool UnescapeNeedsWork(const char* data, size_t len) noexcept {
    return len > 0 && std::memchr(data, '\\', len) != nullptr;
}

bool TryHashLowerAsciiMurmur2(const char* src, size_t len, uint64_t* outHash) noexcept {
    if (len == 0) {
        *outHash = 0;
        return true;
    }
    // Check pure ASCII while hashing in 4-byte blocks (exact replica of 0x14055E730).
    constexpr uint32_t kM = 0x5bd1e995u;
    uint32_t h = static_cast<uint32_t>(len);
    const uint8_t* p = reinterpret_cast<const uint8_t*>(src);
    size_t rem = len;
    uint8_t orAll = 0;

    while (rem >= 4) {
        const uint8_t b0 = p[0];
        const uint8_t b1 = p[1];
        const uint8_t b2 = p[2];
        const uint8_t b3 = p[3];
        orAll |= (b0 | b1 | b2 | b3);
        uint32_t k = static_cast<uint32_t>(kTables.lower[b0])
                   | (static_cast<uint32_t>(kTables.lower[b1]) << 8)
                   | (static_cast<uint32_t>(kTables.lower[b2]) << 16)
                   | (static_cast<uint32_t>(kTables.lower[b3]) << 24);
        k *= kM;
        k ^= (k >> 24);
        k *= kM;
        h *= kM;
        h ^= k;
        p += 4;
        rem -= 4;
    }

    switch (rem) {
    case 3: {
        const uint8_t b2 = p[2];
        orAll |= b2;
        h ^= static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(kTables.lower[b2]))) << 16;
        [[fallthrough]];
    }
    case 2: {
        const uint8_t b1 = p[1];
        orAll |= b1;
        h ^= static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(kTables.lower[b1]))) << 8;
        [[fallthrough]];
    }
    case 1: {
        const uint8_t b0 = p[0];
        orAll |= b0;
        h ^= static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(kTables.lower[b0])));
        h *= kM;
        break;
    }
    default:
        break;
    }

    if (orAll & 0x80u) {
        return false;
    }

    h ^= (h >> 13);
    h *= kM;
    h ^= (h >> 15);
    *outHash = static_cast<uint64_t>(h);
    return true;
}

namespace {

struct Crc32Table {
    uint32_t t[256]{};
    constexpr Crc32Table() noexcept {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            t[i] = c;
        }
    }
};

constexpr Crc32Table kCrc32Tbl{};

inline uint32_t Crc32TailScalar(uint32_t crc, const uint8_t* p, uint32_t len) noexcept {
    while (len-- > 0) {
        crc = kCrc32Tbl.t[(crc ^ *p++) & 0xFFu] ^ (crc >> 8);
    }
    return crc;
}

inline __m128i Fold128(__m128i x, __m128i next, __m128i k) noexcept {
    const __m128i lo = _mm_clmulepi64_si128(x, k, 0x00);
    const __m128i hi = _mm_clmulepi64_si128(x, k, 0x11);
    return _mm_xor_si128(_mm_xor_si128(lo, hi), next);
}

} // namespace

bool HasPclmulCrc32Support() noexcept {
    int info[4]{};
    __cpuid(info, 1);
    // ECX bit 1 = PCLMULQDQ, bit 19 = SSE4.1
    const bool pclmul = (info[2] & (1 << 1)) != 0;
    const bool sse41  = (info[2] & (1 << 19)) != 0;
    return pclmul && sse41;
}

uint32_t FastCrc32Pclmul(uint32_t initCrc, const uint8_t* buf, uint32_t len) noexcept {
    uint32_t crc = ~initCrc;
    if (len == 0 || !buf) {
        return ~crc;
    }
    if (len < 64) {
        return ~Crc32TailScalar(crc, buf, len);
    }

    // Load initial 64 bytes and fold crc into lane 0
    __m128i x0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf + 0));
    __m128i x1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf + 16));
    __m128i x2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf + 32));
    __m128i x3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf + 48));
    x0 = _mm_xor_si128(x0, _mm_cvtsi32_si128(static_cast<int>(crc)));
    buf += 64;
    len -= 64;

    // 4-way 64-byte parallel fold: k1 = x^544 mod P, k2 = x^480 mod P (bit-reflected << 1)
    const __m128i k1k2 = _mm_set_epi64x(0x1C6E41596LL, 0x154442BD4LL);
    while (len >= 64) {
        x0 = Fold128(x0, _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf + 0)),  k1k2);
        x1 = Fold128(x1, _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf + 16)), k1k2);
        x2 = Fold128(x2, _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf + 32)), k1k2);
        x3 = Fold128(x3, _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf + 48)), k1k2);
        buf += 64;
        len -= 64;
    }

    // Fold 4x128 -> 1x128: k3 = x^160 mod P, k4 = x^96 mod P
    const __m128i k3k4 = _mm_set_epi64x(0x0CCAA009ELL, 0x1751997D0LL);
    x0 = Fold128(x0, x1, k3k4);
    x0 = Fold128(x0, x2, k3k4);
    x0 = Fold128(x0, x3, k3k4);

    // Fold remaining 16-byte chunks
    while (len >= 16) {
        x0 = Fold128(x0, _mm_loadu_si128(reinterpret_cast<const __m128i*>(buf)), k3k4);
        buf += 16;
        len -= 16;
    }

    // Fold 128 -> 64 bits: k5 = x^96 mod P (hi lane of k3k4), k6 = x^64 mod P
    const __m128i mask32 = _mm_set_epi32(0, 0, 0, -1);
    const __m128i k6     = _mm_set_epi64x(0, 0x163CD6124LL);
    __m128i r = _mm_xor_si128(_mm_clmulepi64_si128(x0, k3k4, 0x10), _mm_srli_si128(x0, 8));
    r = _mm_xor_si128(_mm_clmulepi64_si128(_mm_and_si128(r, mask32), k6, 0x00), _mm_srli_si128(r, 4));

    // Barrett reduction 64 -> 32 bits: mu = floor(x^64 / P), poly = P (bit-reflected 33-bit)
    const __m128i muPoly = _mm_set_epi64x(0x1DB710641LL, 0x1F7011641LL);
    __m128i q = _mm_clmulepi64_si128(_mm_and_si128(r, mask32), muPoly, 0x00);
    q = _mm_clmulepi64_si128(_mm_and_si128(q, mask32), muPoly, 0x10);
    crc = static_cast<uint32_t>(_mm_extract_epi32(_mm_xor_si128(r, q), 1));

    if (len > 0) {
        crc = Crc32TailScalar(crc, buf, len);
    }
    return ~crc;
}

} // namespace goh::fastopt
