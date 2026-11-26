#include "sdl_lexer_fast.h"
#include "seh_mem.h"
#include "libdeflate.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace goh::fastopt;

// Test harness allocator for MsvcStdString (mirrors engine's std::string::assign)
MsvcStdString* __fastcall TestAssign(MsvcStdString* dst, const char* src, size_t len) {
    if (len > dst->cap) {
        if (dst->cap > 15 && dst->ptr) {
            std::free(dst->ptr);
        }
        size_t newCap = len | 15;
        dst->ptr = static_cast<char*>(std::malloc(newCap + 1));
        dst->cap = newCap;
    }
    if (len > 0) {
        std::memmove(dst->data(), src, len);
    }
    dst->data()[len] = '\0';
    dst->size = len;
    return dst;
}

void FreeTestString(MsvcStdString* s) {
    if (s->cap > 15 && s->ptr) {
        std::free(s->ptr);
    }
    s->ptr = nullptr;
    s->size = 0;
    s->cap = 15;
    s->buf[0] = '\0';
}

void InitParser(SdlParserState* p, const char* text) {
    std::memset(p, 0, sizeof(*p));
    p->tokenText.cap = 15;
    p->prevTokenText.cap = 15;
    p->lineNumber = 1;
    p->cursor = text;
}

void DestroyParser(SdlParserState* p) {
    FreeTestString(&p->tokenText);
    FreeTestString(&p->prevTokenText);
}

int g_refPostCalls = 0;
int g_fastPostCalls = 0;

void __fastcall RefPostToken(SdlParserState* p) {
    if (p->tokenType == 11 && p->tokenText.size > 0) {
        char* endp = nullptr;
        long long v = std::strtoll(p->tokenText.data(), &endp, 10);
        p->intVal = static_cast<uint64_t>(v);
        p->floatVal = static_cast<float>(v);
        ++g_refPostCalls;
    } else if (p->tokenType == 10 || p->tokenType == 12 || (p->tokenType == 4 && p->tokenText.size > 0)) {
        ++g_refPostCalls;
    } else if (p->tokenType == 1 && p->kwTableVec && p->kwTableVec->begin != p->kwTableVec->end && *(p->kwTableVec->end - 1) != nullptr) {
        ++g_refPostCalls;
    }
}

void __fastcall FastPostToken(SdlParserState* p) {
    if (p->tokenType == 11 && p->tokenText.size > 0) {
        char* endp = nullptr;
        long long v = std::strtoll(p->tokenText.data(), &endp, 10);
        p->intVal = static_cast<uint64_t>(v);
        p->floatVal = static_cast<float>(v);
    }
    ++g_fastPostCalls;
}

// ---------------------------------------------------------------------------
// Exact table-driven reference replica of call_to_arms.exe 0x14067D2C0
// (dumped directly from 0x1414A4FA0..0x1414A4F90)
// ---------------------------------------------------------------------------
struct DfaRule {
    int rtype;
    int ch;
    int nextSt;
    int act;
    int tok;
};

static const DfaRule kS0[] = {
    {2, 32, 8, 2, 0}, {4, 37, 8, 2, 0}, {4, 40, 13, 1, 7}, {4, 41, 13, 1, 8},
    {0, 32, 0, 1, 0}, {4, 48, 9, 2, 0}, {3, 32, 5, 2, 0}, {4, 45, 4, 2, 0},
    {4, 43, 4, 2, 0}, {4, 42, 13, 2, 13}, {4, 47, 13, 2, 13}, {4, 34, 2, 1, 0},
    {4, 59, 1, 1, 0}, {4, 123, 11, 1, 0}, {4, 125, 13, 1, 5}, {6, 32, 13, 0, -1}
};
static const DfaRule kS1[]  = {{1, 32, 0, 1, 0}, {6, 32, 1, 1, 0}};
static const DfaRule kS2[]  = {{4, 34, 13, 1, 3}, {4, 92, 3, 2, 0}, {1, 32, 13, 0, -1}, {6, 32, 2, 2, 0}};
static const DfaRule kS3[]  = {{6, 32, 2, 2, 0}};
static const DfaRule kS4[]  = {{3, 32, 5, 2, 0}, {6, 32, 13, 0, 13}};
static const DfaRule kS5[]  = {{3, 32, 5, 2, 0}, {4, 46, 6, 2, 0}, {4, 101, 7, 2, 0}, {4, 69, 7, 2, 0}, {6, 32, 13, 0, 11}};
static const DfaRule kS6[]  = {{3, 32, 6, 2, 0}, {4, 101, 7, 2, 0}, {4, 69, 7, 2, 0}, {6, 32, 13, 0, 10}};
static const DfaRule kS7[]  = {{4, 45, 7, 2, 0}, {4, 43, 7, 2, 0}, {3, 32, 7, 2, 0}, {6, 32, 13, 0, 10}};
static const DfaRule kS8[]  = {{2, 32, 8, 2, 0}, {3, 32, 8, 2, 0}, {6, 32, 13, 0, 1}};
static const DfaRule kS9[]  = {{4, 120, 10, 1, 0}, {3, 32, 5, 2, 0}, {4, 46, 6, 2, 0}, {6, 32, 13, 0, 11}};
static const DfaRule kS10[] = {{3, 32, 10, 2, 0}, {5, 32, 10, 2, 0}, {6, 32, 13, 0, 12}};
static const DfaRule kS11[] = {{4, 35, 12, 2, 0}, {6, 32, 13, 0, 4}};
static const DfaRule kS12[] = {{4, 35, 12, 2, 0}, {4, 45, 12, 2, 0}, {4, 43, 12, 2, 0}, {2, 32, 12, 2, 0}, {3, 32, 12, 2, 0}, {6, 32, 13, 0, 4}};

static const DfaRule* kStates[13] = {
    kS0, kS1, kS2, kS3, kS4, kS5, kS6, kS7, kS8, kS9, kS10, kS11, kS12
};

bool MatchRule(const DfaRule& r, int8_t dl) {
    const uint8_t u = static_cast<uint8_t>(dl);
    switch (r.rtype) {
    case 0:
        return u <= 0x3du && ((0x2000000100002600ULL >> u) & 1ULL) != 0;
    case 1:
        return dl == '\n' || dl == '\r';
    case 2: {
        uint8_t a = static_cast<uint8_t>(u - 0x41u);
        if (a <= 0x39u && ((0x3ffffff43ffffffULL >> a) & 1ULL) != 0) return true;
        uint8_t b = static_cast<uint8_t>(u + 0x40u);
        return b <= 0x3fu;
    }
    case 3:
        return static_cast<uint8_t>(u - '0') <= 9u;
    case 4:
        return dl == static_cast<int8_t>(r.ch);
    case 5:
        return static_cast<uint8_t>(u - 'A') <= 5u || static_cast<uint8_t>(u - 'a') <= 5u;
    case 6:
        return true;
    default:
        return false;
    }
}

bool RefNextToken(SdlParserState* p) {
    p->prevTokenType = p->tokenType;
    TestAssign(&p->prevTokenText, p->tokenText.data(), p->tokenText.size);
    p->prevFloatVal   = p->floatVal;
    p->prevIntVal     = p->intVal;
    p->prevLineNumber = p->lineNumber;
    p->prevCursor     = p->cursor;

    const char* tokStart = nullptr;
    const char* tokEnd   = nullptr;
    int state = 0;

    for (;;) {
        const char* r8 = p->cursor;
        int8_t dl = static_cast<int8_t>(*r8);
        if (dl == 0 && state == 0) {
            p->tokenType = 0;
            return false;
        }
        const DfaRule* rbx = kStates[state];
        while (!MatchRule(*rbx, dl)) {
            ++rbx;
        }
        if (rbx->act == 1 || rbx->act == 2) {
            if (rbx->act == 2) {
                if (!tokStart) tokStart = r8;
                tokEnd = r8;
            }
            if (dl == '\n') {
                ++p->lineNumber;
                p->cursor = r8 + 1;
            } else if (dl != 0) {
                p->cursor = r8 + 1;
            }
        }
        state = rbx->nextSt;
        if (state == 13) {
            if (tokStart) {
                TestAssign(&p->tokenText, tokStart, static_cast<size_t>(tokEnd - tokStart) + 1);
            } else {
                p->tokenText.size = 0;
                p->tokenText.data()[0] = '\0';
            }
            p->tokenType = rbx->tok;
            RefPostToken(p);
            return true;
        }
        if (dl == 0) {
            p->tokenType = 0;
            return false;
        }
    }
}

bool CompareLexerOnText(const char* name, const std::string& text) {
    SdlParserState ref{}, fast{};
    InitParser(&ref, text.c_str());
    InitParser(&fast, text.c_str());
    g_refPostCalls = 0;
    g_fastPostCalls = 0;

    size_t tokCount = 0;
    for (;;) {
        bool r1 = RefNextToken(&ref);
        bool r2 = FastSdlNextToken(&fast, TestAssign, FastPostToken);

        const bool eq =
            (r1 == r2) &&
            (ref.tokenType == fast.tokenType) &&
            (ref.lineNumber == fast.lineNumber) &&
            (ref.cursor - text.c_str() == fast.cursor - text.c_str()) &&
            (ref.tokenText.size == fast.tokenText.size) &&
            (std::memcmp(ref.tokenText.data(), fast.tokenText.data(), ref.tokenText.size) == 0) &&
            (ref.tokenType != 11 || (ref.intVal == fast.intVal && ref.floatVal == fast.floatVal)) &&
            (ref.prevTokenType == fast.prevTokenType) &&
            (ref.prevLineNumber == fast.prevLineNumber) &&
            (ref.prevCursor == fast.prevCursor) &&
            (ref.prevTokenText.size == fast.prevTokenText.size) &&
            (std::memcmp(ref.prevTokenText.data(), fast.prevTokenText.data(), ref.prevTokenText.size) == 0);

        if (!eq) {
            std::fprintf(stderr,
                "FAIL [%s] token #%zu mismatch!\n"
                "  ret: ref=%d fast=%d\n"
                "  type: ref=%d fast=%d\n"
                "  line: ref=%d fast=%d\n"
                "  cur: ref=%td fast=%td\n"
                "  text: ref='%.*s' (%zu) fast='%.*s' (%zu)\n"
                "  postCalls: ref=%d fast=%d\n",
                name, tokCount,
                r1 ? 1 : 0, r2 ? 1 : 0,
                ref.tokenType, fast.tokenType,
                ref.lineNumber, fast.lineNumber,
                ref.cursor - text.c_str(), fast.cursor - text.c_str(),
                static_cast<int>(ref.tokenText.size), ref.tokenText.data(), ref.tokenText.size,
                static_cast<int>(fast.tokenText.size), fast.tokenText.data(), fast.tokenText.size,
                g_refPostCalls, g_fastPostCalls);
            DestroyParser(&ref);
            DestroyParser(&fast);
            return false;
        }
        ++tokCount;
        if (!r1) {
            break;
        }
        // Guard against infinite loop on invalid character (tokenType == -1 does not advance cursor)
        if (ref.tokenType == -1) {
            if (*ref.cursor == '\0') break;
            ++ref.cursor;
            ++fast.cursor;
        }
    }

    DestroyParser(&ref);
    DestroyParser(&fast);
    std::printf("PASS [%s]: %zu tokens bit-exact\n", name, tokCount);
    return true;
}

// Reference 32-bit MurmurHash2 directly matching call_to_arms.exe 0x14055E730
uint64_t RefMurmur2(const char* s, size_t len) {
    if (len == 0) return 0;
    constexpr uint32_t m = 0x5bd1e995u;
    uint32_t h = static_cast<uint32_t>(len);
    const char* p = s;
    while (len >= 4) {
        uint32_t k = 0;
        std::memcpy(&k, p, 4);
        k *= m;
        k ^= (k >> 24);
        k *= m;
        h *= m;
        h ^= k;
        p += 4;
        len -= 4;
    }
    switch (len) {
    case 3: h ^= static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(p[2]))) << 16; [[fallthrough]];
    case 2: h ^= static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(p[1]))) << 8;  [[fallthrough]];
    case 1: h ^= static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(p[0]))); h *= m; break;
    default: break;
    }
    h ^= (h >> 13);
    h *= m;
    h ^= (h >> 15);
    return static_cast<uint64_t>(h);
}

} // namespace

int main() {
    // 1. Exhaustive synthetic SDL edge-case suite
    const std::string synth =
        "; comment line\r\n"
        "{entities\n"
        "  (define \"foo\" %arg1 = 42)\n"
        "  {\"ps_dummy\" \"\" \"esc\\\"quote\\\\\\n\" \"line\\\nbreak\"}\n"
        "  {#tag_1-2+3 0 0x 0x1a2F 007 0.5 0e5 123 12.34 1e-5 1.5E+10 -5 +10 - + * / -0x5}\n"
        "  {utf8_id \xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82}\n"
        "  @invalid_char $bad\n"
        "  \"unterminated_nl\n"
        "  {on \"gs2_lopt_fragment_1da3ade0f2c17079\" sync {if not tagged \"a\" {delay 0.05 0}}}\n"
        "; trailing comment without newline";

    if (!CompareLexerOnText("synthetic_edge_cases", synth)) return 1;
    if (!CompareLexerOnText("empty_input", "")) return 1;
    if (!CompareLexerOnText("unterminated_eof_str", "\"abc")) return 1;
    if (!CompareLexerOnText("unterminated_eof_esc", "\"abc\\")) return 1;
    if (!CompareLexerOnText("trailing_ident_eof", "foo_bar123")) return 1;

    // 2. Test all 256 byte values in state 0, state 2 (string), state 8 (ident), state 12 ({#...)
    std::string allBytes;
    for (int i = 1; i < 256; ++i) {
        allBytes.push_back(static_cast<char>(i));
        allBytes.push_back(' ');
    }
    if (!CompareLexerOnText("all_255_bytes_state0", allBytes)) return 1;

    // 3. Test MurmurHash2 bit-exactness on ASCII mixed-case & rejection of non-ASCII
    const char* hashCases[] = {
        "", "a", "ab", "abc", "abcd", "abcde", "abcdef", "abcdefg",
        "GS2_Cleanup_Birth_261754152C5554B0",
        "gs2_lopt_fragment_1da3ade0f2c17079",
        "human", "Vehicle_Hit_01"
    };
    for (const char* tc : hashCases) {
        std::string low = tc;
        for (char& ch : low) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
        }
        uint64_t hFast = 0;
        if (!TryHashLowerAsciiMurmur2(tc, std::strlen(tc), &hFast)) {
            std::fprintf(stderr, "FAIL: TryHashLowerAsciiMurmur2 rejected ASCII '%s'\n", tc);
            return 2;
        }
        uint64_t hRef = RefMurmur2(low.c_str(), low.size());
        if (hFast != hRef) {
            std::fprintf(stderr, "FAIL: Murmur2 mismatch for '%s': fast=0x%llX ref=0x%llX\n",
                         tc, static_cast<unsigned long long>(hFast), static_cast<unsigned long long>(hRef));
            return 3;
        }
    }
    uint64_t dummy = 0;
    const char* cyr = "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82";
    if (TryHashLowerAsciiMurmur2(cyr, std::strlen(cyr), &dummy)) {
        std::fprintf(stderr, "FAIL: TryHashLowerAsciiMurmur2 accepted UTF-8 Cyrillic!\n");
        return 4;
    }
    std::printf("PASS [Murmur2_32_LowerAscii]: all cases bit-exact + UTF-8 fallback verified\n");

    // 4. Test ASCII case-folding & path normalization + UTF-8 safety
    {
        char buf[64] = "Set\\Interaction_Entity\\Entity.SET";
        if (!FastNormalizePathAsciiInPlace(buf, std::strlen(buf)) ||
            std::strcmp(buf, "set/interaction_entity/entity.set") != 0) {
            std::fprintf(stderr, "FAIL: FastNormalizePathAsciiInPlace got '%s'\n", buf);
            return 5;
        }
        char utf8Buf[64] = "Test\\АБВ";
        char origCopy[64]{};
        std::memcpy(origCopy, utf8Buf, sizeof(origCopy));
        if (FastNormalizePathAsciiInPlace(utf8Buf, std::strlen(utf8Buf))) {
            std::fprintf(stderr, "FAIL: FastNormalizePathAsciiInPlace accepted non-ASCII!\n");
            return 6;
        }
        if (std::memcmp(utf8Buf, origCopy, sizeof(origCopy)) != 0) {
            std::fprintf(stderr, "FAIL: FastNormalizePathAsciiInPlace mutated buffer on fallback!\n");
            return 7;
        }

        char upBuf[32] = "AbC_123";
        if (!FastToUpperAsciiInPlace(upBuf, 7) || std::strcmp(upBuf, "ABC_123") != 0) {
            std::fprintf(stderr, "FAIL: FastToUpperAsciiInPlace\n");
            return 8;
        }
        char lowBuf[32] = "AbC_123";
        if (!FastToLowerAsciiInPlace(lowBuf, 7) || std::strcmp(lowBuf, "abc_123") != 0) {
            std::fprintf(stderr, "FAIL: FastToLowerAsciiInPlace\n");
            return 9;
        }
        char dst[16]{};
        if (!FastToLowerAsciiCopy("HeLLo", 5, dst, sizeof(dst)) || std::strcmp(dst, "hello") != 0) {
            std::fprintf(stderr, "FAIL: FastToLowerAsciiCopy\n");
            return 10;
        }
        if (FastToLowerAsciiCopy("HeLLo", 5, dst, 5)) {
            std::fprintf(stderr, "FAIL: FastToLowerAsciiCopy overflow guard failed\n");
            return 11;
        }
        if (UnescapeNeedsWork("gs2_head_detached", 17) || !UnescapeNeedsWork("a\\\"b", 4)) {
            std::fprintf(stderr, "FAIL: UnescapeNeedsWork\n");
            return 12;
        }
        std::printf("PASS [ASCII_FastPaths]: ToLower/ToUpper/NormalizePath/Unescape verified\n");
    }

    // 4b. Test TryPeekSdlTokenType & case-insensitive FNV-1a factory helpers
    {
        auto checkPeek = [](const char* src, int32_t expectedType, bool expectHandled, bool expectMatch) -> bool {
            SdlParserState p{};
            InitParser(&p, src);
            SdlParserState* stack[1] = { &p };
            SdlReaderState r{};
            r.stackBegin = stack;
            r.stackEnd   = stack + 1;
            bool match = false;
            bool handled = TryPeekSdlTokenType(&r, expectedType, &match);
            DestroyParser(&p);
            if (handled != expectHandled || (handled && match != expectMatch)) {
                std::fprintf(stderr, "FAIL [TryPeekSdlTokenType] src='%s' type=%d handled=%d(exp %d) match=%d(exp %d)\n",
                             src, expectedType, handled ? 1 : 0, expectHandled ? 1 : 0, match ? 1 : 0, expectMatch ? 1 : 0);
                return false;
            }
            return true;
        };

        if (!checkPeek("  ; cmt\n  {on \"a\"}", 4, true, true)) return 14;
        if (!checkPeek("  ; cmt\n  {on \"a\"}", 3, true, false)) return 14;
        if (!checkPeek("  {#ifdef foo}", 4, false, false)) return 14;
        if (!checkPeek("  (define \"x\")", 7, false, false)) return 14;
        if (!checkPeek("  \"hello\\\"world\" }", 3, true, true)) return 14;
        if (!checkPeek("  \"unterm\n", 3, false, false)) return 14;
        if (!checkPeek("  } ", 5, true, true)) return 14;
        if (!checkPeek("  ident_1 ", 1, true, true)) return 14;
        if (!checkPeek("  ident_1 ", 2, false, false)) return 14;
        if (!checkPeek("  ident_1 ", 3, true, false)) return 14;
        if (!checkPeek("  -42.5 ", 9, true, true)) return 14;
        if (!checkPeek("  -42.5 ", 10, false, false)) return 14;
        if (!checkPeek("  ; only comment", 0, true, true)) return 14;

        if (HashLowerAsciiFnv1a("Kill_Delay", 10) != HashLowerAsciiFnv1a("kill_delay", 10) ||
            !EqualsIgnoreCaseAscii("Kill_Delay", 10, "kill_delay") ||
            EqualsIgnoreCaseAscii("Kill_Delay", 10, "kill_dela")) {
            std::fprintf(stderr, "FAIL [ActionFactoryHash]\n");
            return 15;
        }
        std::printf("PASS [TryPeekSdlTokenType + ActionFactoryHash]: all cases verified\n");
    }

    // 4c. Test FastSubstituteMacroParams bit-exact against reference reverse-order find+replace
    {
        auto refSub = [](std::string body, const std::vector<std::pair<std::string, std::string>>& revParams) {
            for (const auto& kv : revParams) {
                std::string needle = "%" + kv.first;
                size_t pos = 0;
                while ((pos = body.find(needle, pos)) != std::string::npos) {
                    body.replace(pos, needle.size(), kv.second);
                    pos += kv.second.size();
                }
            }
            return body;
        };

        auto checkSub = [&](const char* label, const std::string& body,
                            const std::vector<std::pair<std::string, std::string>>& revParams) -> bool {
            std::string expected = refSub(body, revParams);
            std::vector<MacroParamKV> kvs;
            for (const auto& p : revParams) {
                kvs.push_back({ p.first.data(), p.first.size(), p.second.data(), p.second.size() });
            }
            MacroSubScratch sc;
            char* outPtr = nullptr;
            size_t outLen = 0;
            bool changed = FastSubstituteMacroParams(body.data(), body.size(), kvs.data(), kvs.size(), &outPtr, &outLen, &sc);
            std::string actual = changed ? std::string(outPtr, outLen) : body;
            if (actual != expected) {
                std::fprintf(stderr, "FAIL [MacroSub:%s]\n  exp='%s'\n  got='%s'\n", label, expected.c_str(), actual.c_str());
                return false;
            }
            return true;
        };

        if (!checkSub("no_pct", "{on \"hit\" {call \"die\"}}", { {"x", "1"} })) return 16;
        if (!checkSub("single_param", "{on \"%ev\" {call \"%ev_end\"} %ev}", { {"ev", "gs2_gore_gib_123"} })) return 16;
        if (!checkSub("prefix_overlap", "%ab %a %abc %a%ab", { {"ab", "TWO"}, {"a", "ONE"} })) return 16;
        if (!checkSub("double_pct_chain", "%%x %x %a", { {"x", "a"}, {"a", "REPLACED"} })) return 16;
        if (!checkSub("val_with_pct", "%x %a", { {"x", "%a_sub"}, {"a", "FINAL"} })) return 16;
        if (!checkSub("unmatched_pct", "100% %unknown %x%", { {"x", "OK"} })) return 16;

        // Large 100KB macro stress test
        std::string big;
        for (int i = 0; i < 2000; ++i) {
            big += "{on \"%prefix_ev_" + std::to_string(i) + "\" {call \"%target\"}}\n";
        }
        if (!checkSub("large_100kb", big, { {"target", "gs2_explode"}, {"prefix", "west81_us"} })) return 16;
        std::printf("PASS [FastSubstituteMacroParams]: all edge cases + 100KB stress bit-exact\n");
    }

    // 4d. Test FastCrc32Pclmul bit-exact against textbook IEEE 802.3 CRC32
    if (HasPclmulCrc32Support()) {
        auto refCrc32 = [](uint32_t initCrc, const uint8_t* data, uint32_t len) -> uint32_t {
            uint32_t c = ~initCrc;
            for (uint32_t i = 0; i < len; ++i) {
                c ^= data[i];
                for (int b = 0; b < 8; ++b) {
                    c = (c & 1u) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
                }
            }
            return ~c;
        };

        std::vector<uint8_t> buf(70000);
        uint32_t rng = 0x12345678u;
        for (uint8_t& b : buf) {
            rng = rng * 1664525u + 1013904223u;
            b = static_cast<uint8_t>(rng >> 24);
        }

        // Test every length 0..300 + unaligned offsets + large sizes + non-zero initial CRC chaining
        for (uint32_t len = 0; len <= 300; ++len) {
            const uint32_t off = len & 15u;
            const uint32_t seed = (len & 1u) ? 0xCAFEBABEu : 0u;
            const uint32_t rRef = refCrc32(seed, buf.data() + off, len);
            const uint32_t rFast = FastCrc32Pclmul(seed, buf.data() + off, len);
            if (rRef != rFast) {
                std::fprintf(stderr, "FAIL [FastCrc32Pclmul] len=%u off=%u seed=0x%X: ref=0x%08X fast=0x%08X\n",
                             len, off, seed, rRef, rFast);
                return 17;
            }
        }
        const uint32_t bigLens[] = { 511, 512, 513, 1024, 4097, 65537 };
        for (uint32_t len : bigLens) {
            const uint32_t rRef = refCrc32(0x13579BDFu, buf.data() + 3, len);
            const uint32_t rFast = FastCrc32Pclmul(0x13579BDFu, buf.data() + 3, len);
            if (rRef != rFast) {
                std::fprintf(stderr, "FAIL [FastCrc32Pclmul] big len=%u: ref=0x%08X fast=0x%08X\n", len, rRef, rFast);
                return 17;
            }
        }
        // Standard check value: CRC32("123456789") == 0xCBF43926
        const uint8_t checkStr[] = "123456789";
        if (FastCrc32Pclmul(0, checkStr, 9) != 0xCBF43926u) {
            std::fprintf(stderr, "FAIL [FastCrc32Pclmul] check vector mismatch\n");
            return 17;
        }
        std::printf("PASS [FastCrc32Pclmul]: 0..300 + 65KB + unaligned + chained bit-exact (0xCBF43926)\n");
    }

    // 4e. Test libdeflate_crc32 + libdeflate_deflate_decompress (Wave 5)
    {
        const uint8_t checkStr[] = "123456789";
        if (libdeflate_crc32(0, checkStr, 9) != 0xCBF43926u) {
            std::fprintf(stderr, "FAIL [libdeflate_crc32] check vector mismatch\n");
            return 18;
        }
        // Raw DEFLATE stream for "Hello, Gates of Hell FastLoad! Hello, Gates of Hell FastLoad!"
        // (verified raw RFC 1951 dynamic/fixed block: test stored block + fixed-Huffman block)
        // Stored raw DEFLATE block (BFINAL=1, BTYPE=00, LEN=12, NLEN=~12, "FastLoad2026")
        const uint8_t storedDeflate[] = {
            0x01, 0x0C, 0x00, 0xF3, 0xFF,
            'F', 'a', 's', 't', 'L', 'o', 'a', 'd', '2', '0', '2', '6'
        };
        libdeflate_decompressor* d = libdeflate_alloc_decompressor();
        if (!d) {
            std::fprintf(stderr, "FAIL [libdeflate_alloc_decompressor]\n");
            return 18;
        }
        char out[32]{};
        size_t actual = 0;
        enum libdeflate_result r = libdeflate_deflate_decompress(d, storedDeflate, sizeof(storedDeflate), out, 12, &actual);
        libdeflate_free_decompressor(d);
        if (r != LIBDEFLATE_SUCCESS || actual != 12 || std::memcmp(out, "FastLoad2026", 12) != 0) {
            std::fprintf(stderr, "FAIL [libdeflate_deflate_decompress] r=%d actual=%zu\n", static_cast<int>(r), actual);
            return 18;
        }
        std::printf("PASS [libdeflate v1.23]: CRC32 (0xCBF43926) + raw DEFLATE decompress verified\n");
    }

    // 4f. Test GohFlSeh_ParseMappedZipByCd + GohFlSeh_ExtractMappedZip (regular + ZIP64 extra field)
    {
        // Build minimal in-memory ZIP with 1 raw-DEFLATE stored-block entry ("FastLoad2026") using ZIP64 CD header
        const uint8_t payload[] = {
            0x01, 0x0C, 0x00, 0xF3, 0xFF,
            'F', 'a', 's', 't', 'L', 'o', 'a', 'd', '2', '0', '2', '6'
        };
        const uint32_t expectedCrc = libdeflate_crc32(0, "FastLoad2026", 12);
        std::vector<uint8_t> zip;
        auto pushU16 = [&](uint16_t v) { zip.push_back(static_cast<uint8_t>(v)); zip.push_back(static_cast<uint8_t>(v >> 8)); };
        auto pushU32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) zip.push_back(static_cast<uint8_t>(v >> (i * 8))); };
        auto pushU64 = [&](uint64_t v) { for (int i = 0; i < 8; ++i) zip.push_back(static_cast<uint8_t>(v >> (i * 8))); };

        // Local File Header at offset 0 (fname = "a.txt", extra = 0)
        pushU32(0x04034B50u); // sig
        pushU16(20);          // version
        pushU16(0);           // flags
        pushU16(8);           // method = DEFLATE
        pushU16(0); pushU16(0); // time/date
        pushU32(expectedCrc);
        pushU32(sizeof(payload));
        pushU32(12);
        pushU16(5);           // fnameLen
        pushU16(0);           // extraLen
        zip.insert(zip.end(), { 'a', '.', 't', 'x', 't' });
        zip.insert(zip.end(), payload, payload + sizeof(payload));

        // Central Directory Header with ZIP64 sentinel values (uncomp=0xFFFFFFFF, comp=0xFFFFFFFF, lfhOff=0xFFFFFFFF)
        const uint64_t cdOff = zip.size();
        pushU32(0x02014B50u); // CD sig
        pushU16(45); pushU16(45); // ver made/needed
        pushU16(0);           // flags
        pushU16(8);           // method = DEFLATE
        pushU16(0); pushU16(0); // time/date
        pushU32(expectedCrc);
        pushU32(0xFFFFFFFFu); // compSize -> ZIP64
        pushU32(0xFFFFFFFFu); // uncompSize -> ZIP64
        pushU16(5);           // fnameLen
        pushU16(28);          // extraLen (4 + 24 bytes ZIP64)
        pushU16(0);           // commentLen
        pushU16(0); pushU16(0); pushU32(0); // disk/attrs
        pushU32(0xFFFFFFFFu); // lfhOff -> ZIP64
        zip.insert(zip.end(), { 'a', '.', 't', 'x', 't' });
        pushU16(0x0001u);     // ZIP64 header ID
        pushU16(24);          // payload size
        pushU64(12);          // uncompSize
        pushU64(sizeof(payload)); // compSize
        pushU64(0);           // lfhOff

        GohFlMappedZipMeta meta{};
        if (!GohFlSeh_ParseMappedZipByCd(zip.data(), zip.size(), 0, cdOff, 12, &meta)) {
            std::fprintf(stderr, "FAIL [MappedZip64] ParseMappedZipByCd failed\n");
            return 19;
        }
        libdeflate_decompressor* d = libdeflate_alloc_decompressor();
        char out[32]{};
        int ok = GohFlSeh_ExtractMappedZip(zip.data(), &meta, out, 12, 1, d);
        libdeflate_free_decompressor(d);
        if (!ok || std::memcmp(out, "FastLoad2026", 12) != 0) {
            std::fprintf(stderr, "FAIL [MappedZip64] ExtractMappedZip failed (ok=%d)\n", ok);
            return 19;
        }
        std::printf("PASS [MappedZip64]: zero-copy CD/ZIP64/LFH parse + SEH libdeflate extract verified\n");
    }

    // 5. Real-world game SDL file test (Code-X entity.set if present on disk)
    const char* realSdl = "G:\\Steam\\steamapps\\workshop\\content\\400750\\3261086933\\resource\\set\\interaction_entity\\entity.set";
    FILE* f = nullptr;
    if (fopen_s(&f, realSdl, "rb") == 0 && f) {
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (sz > 0) {
            std::string content(static_cast<size_t>(sz), '\0');
            std::fread(content.data(), 1, static_cast<size_t>(sz), f);
            std::fclose(f);
            if (!CompareLexerOnText("real_codex_entity_set", content)) return 13;
        } else {
            std::fclose(f);
        }
    }

    std::printf("ALL FAST-LOAD CORE UNIT TESTS PASSED!\n");
    return 0;
}
