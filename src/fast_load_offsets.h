#pragma once

#include <cstdint>

namespace goh::offsets {

// Verified against Call to Arms - Gates of Hell: Ostfront
// call_to_arms.exe v1.0.6.9-fd5c5ce0f (Steam buildid 26734796, x64, ImageBase=0x140000000)
constexpr uintptr_t kExpectedImageBase = 0x140000000ULL;

// ---------------------------------------------------------------------------
// 1. InteractionEntity RAM Cache (Core::DoneForMod, Done, Reload)
// ---------------------------------------------------------------------------

// Global InteractionEntity std::vector<eInteractionEvent*> (begin / end / cap)
constexpr uintptr_t kRvaGlobalIeVecBegin = 0x159F270ULL;
constexpr uintptr_t kRvaGlobalIeVecEnd   = 0x159F278ULL;
constexpr uintptr_t kRvaGlobalIeVecCap   = 0x159F280ULL;

constexpr uintptr_t kRvaCoreDoneForMod = 0x6A7A70ULL;
constexpr uint8_t kSigCoreDoneForMod[16] = {
    0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D,
    0x05, 0xAB, 0x53, 0xA4, 0x00, 0x48, 0x8D, 0x4C
};

constexpr uintptr_t kRvaIeDone = 0x775A60ULL;
constexpr uint8_t kSigIeDone[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
    0xEC, 0x20, 0x48, 0x8B, 0x1D, 0xFF, 0x97, 0xE2
};

constexpr uintptr_t kRvaIeReload = 0x775AF0ULL;
constexpr uint8_t kSigIeReload[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
    0xEC, 0x20, 0x48, 0x8B, 0x1D, 0x6F, 0x97, 0xE2
};

// ---------------------------------------------------------------------------
// 2. O(1) InteractionEntity Event Interning (eliminates O(N^2) linear scan)
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaIeEventCreate = 0x774D00ULL;
constexpr uint8_t kSigIeEventCreate[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74,
    0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x55
};

// Engine helpers used by eEventCustom fast-path inside Hook_IeEventCreate
constexpr uintptr_t kRvaEngineAlloc           = 0x373650ULL; // void* operator new(size_t)
constexpr uintptr_t kRvaSdlCheckTokenType     = 0x67EE50ULL; // bool (eSDLReader*, int type, bool)
constexpr uintptr_t kRvaSdlReadString         = 0x67F3A0ULL; // const MsvcStdString* (eSDLReader*)
constexpr uintptr_t kRvaEStringDefaultCtor    = 0x564D50ULL; // void* (void* eStr)
constexpr uintptr_t kRvaEStringCtorFromStdStr = 0x564F30ULL; // void* (void* eStr, const MsvcStdString*)
constexpr uintptr_t kRvaEStringAssign         = 0x565020ULL; // void* (void* dst, const void* src)
constexpr uintptr_t kRvaEStringDtor           = 0x565010ULL; // void  (void* eStr)
constexpr uintptr_t kRvaIeVecGrowPush         = 0x775E30ULL; // void* (std::vector<void*>*, void** where, void* const* val)
constexpr uintptr_t kRvaVtableIeEventBase     = 0x10F92A8ULL;
constexpr uintptr_t kRvaVtableIeEventCustom   = 0x10F9388ULL;

// ---------------------------------------------------------------------------
// 3. Fast Compiled SDL Lexer & Unescape Short-Circuit
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaSdlNextToken = 0x67D2C0ULL;
constexpr uint8_t kSigSdlNextToken[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C,
    0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57
};

constexpr uintptr_t kRvaStdStringAssign = 0x0A6400ULL; // MsvcStdString* (MsvcStdString*, const char*, size_t)
constexpr uintptr_t kRvaSdlPostToken    = 0x67DA10ULL; // void (SdlParserState*)

constexpr uintptr_t kRvaSdlUnescapeString = 0x6AB180ULL;
constexpr uint8_t kSigSdlUnescapeString[16] = {
    0x48, 0x8B, 0xC4, 0x88, 0x50, 0x10, 0x56, 0x48,
    0x83, 0xEC, 0x70, 0x48, 0x83, 0x3D, 0x2D, 0xA5
};

// ---------------------------------------------------------------------------
// 4. Lock-Free ASCII Fast-Path for Unicode Case Folding & Path Normalization
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaUnicodeToLowerBuf = 0x3F72E0ULL;
constexpr uint8_t kSigUnicodeToLowerBuf[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x4C, 0x89, 0x4C,
    0x24, 0x20, 0x48, 0x89, 0x54, 0x24, 0x10, 0x55
};

constexpr uintptr_t kRvaUnicodeToUpperBuf = 0x3F7570ULL;
constexpr uint8_t kSigUnicodeToUpperBuf[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x4C, 0x89, 0x4C,
    0x24, 0x20, 0x48, 0x89, 0x54, 0x24, 0x10, 0x55
};

constexpr uintptr_t kRvaUnicodeToLowerStr = 0x3F7800ULL;
constexpr uint8_t kSigUnicodeToLowerStr[16] = {
    0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x55, 0x41,
    0x56, 0x48, 0x81, 0xEC, 0xB8, 0x04, 0x00, 0x00
};

constexpr uintptr_t kRvaUnicodeToUpperStr = 0x3F7B70ULL;
constexpr uint8_t kSigUnicodeToUpperStr[16] = {
    0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x55, 0x41,
    0x56, 0x48, 0x81, 0xEC, 0xB8, 0x04, 0x00, 0x00
};

constexpr uintptr_t kRvaPathNormalize = 0x6874C0ULL;
constexpr uint8_t kSigPathNormalize[16] = {
    0x40, 0x53, 0x48, 0x81, 0xEC, 0x20, 0x04, 0x00,
    0x00, 0x48, 0x8B, 0x41, 0x18, 0x48, 0x8B, 0xD9
};

constexpr uintptr_t kRvaEStringToLower = 0x565210ULL;
constexpr uint8_t kSigEStringToLower[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x81,
    0xEC, 0xA0, 0x00, 0x00, 0x00, 0x48, 0x83, 0x7A
};

// ---------------------------------------------------------------------------
// 5. Startup Intro Video Skip & Splash Minimum-Wait Bypass
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaIntroVideoInitList = 0xBEE810ULL;
constexpr uint8_t kSigIntroVideoInitList[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x48, 0x8D,
    0x6C, 0x24, 0xE0, 0x48, 0x81, 0xEC, 0x20, 0x01
};

// Inside Core::Init (0x6A8FC0): artificial 5.0s Sleep(20) splash wait
// 0x6A91C8: mulss xmm0, xmm6 (F3 0F 59 C6) | comiss xmm7, xmm0 (0F 2F F8) | jbe +0x45 (76 45) | mov ecx, 0x14 (B9 14 00 00 00) | call [Sleep] (FF 15)
constexpr uintptr_t kRvaSplashWaitCheck   = 0x6A91C8ULL;
constexpr uintptr_t kRvaSplashWaitJbeByte = 0x6A91CFULL;
constexpr uint8_t kSigSplashWaitCheck[15] = {
    0xF3, 0x0F, 0x59, 0xC6, 0x0F, 0x2F, 0xF8, 0x76,
    0x45, 0xB9, 0x14, 0x00, 0x00, 0x00, 0xFF
};

// ---------------------------------------------------------------------------
// 6. GEM2 1.0.6.9 Mod::ParseSpec Uninitialized Stack Fix
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaModParseSpec = 0x6ADF90ULL;
constexpr uint8_t kSigModParseSpec[16] = {
    0x40, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8B,
    0xC2, 0x48, 0xC7, 0x44, 0x24, 0x30, 0x00, 0x00
};

// ---------------------------------------------------------------------------
// 7. Wave 2: Fused eSDLReader::NextToken + Zero-Copy CheckTokenType Peek
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaSdlReaderNextToken = 0x680F10ULL;
constexpr uint8_t kSigSdlReaderNextToken[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C,
    0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48
};

constexpr uintptr_t kRvaSdlTokenPoolGet          = 0x6837F0ULL;
constexpr uintptr_t kRvaGlobalSdlTokenPool       = 0x14A5020ULL;
constexpr uintptr_t kRvaSdlReaderHandleParen     = 0x681150ULL;
constexpr uintptr_t kRvaSdlReaderHandleDirective = 0x67FD80ULL;
constexpr uintptr_t kRvaSdlReaderPopStack        = 0x680CC0ULL;
constexpr uintptr_t kRvaSdlPrevToken             = 0x67FFB0ULL;
constexpr uintptr_t kRvaSdlReadIdent             = 0x67F470ULL;
constexpr uintptr_t kRvaSdlReadOpenBrace         = 0x6821F0ULL;
constexpr uintptr_t kRvaSdlReadCloseBrace        = 0x6822D0ULL;

constexpr uint8_t kSigSdlCheckTokenType[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
    0xEC, 0x20, 0x48, 0x8B, 0xF9, 0xE8, 0x2E, 0x00
};

// ---------------------------------------------------------------------------
// 8. Wave 2: O(1) eInteractionAction Factory Lookup & EntityInfo::Load Dup Check
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaActionCreateByName = 0x767D10ULL;
constexpr uint8_t kSigActionCreateByName[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x6C,
    0x24, 0x20, 0x57, 0x48, 0x81, 0xEC, 0x80, 0x00
};

constexpr uintptr_t kRvaActionLoadChildren = 0x767EC0ULL;
constexpr uint8_t kSigActionLoadChildren[16] = {
    0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0x88,
    0x00, 0x00, 0x00, 0x4C, 0x8B, 0xFA, 0x4C, 0x8B
};

constexpr uintptr_t kRvaActionFactoryListHead  = 0x769200ULL;
constexpr uintptr_t kRvaGlobalActionVecBegin   = 0x159F258ULL;
constexpr uintptr_t kRvaActionVecGrowPush      = 0x768AE0ULL;
constexpr uintptr_t kRvaActionChildVecGrowPush = 0x768940ULL;

constexpr uintptr_t kRvaEntityInfoLoad = 0x77E570ULL;
constexpr uint8_t kSigEntityInfoLoad[16] = {
    0x41, 0x54, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x58,
    0x4C, 0x8B, 0xE9, 0x4C, 0x8B, 0xE2, 0x48, 0x8B
};

constexpr uintptr_t kRvaEntityInfoReadTags    = 0x566B70ULL;
constexpr uintptr_t kRvaEntityInfoTrySpecial  = 0x775980ULL;
constexpr uintptr_t kRvaEventHandlerCtor      = 0x774A30ULL;
constexpr uintptr_t kRvaEventHandlerVecGrow   = 0x77EE50ULL;
constexpr uintptr_t kRvaEngineThrow           = 0x5F4D90ULL;
constexpr uintptr_t kRvaStrEventAlreadyDef    = 0x10EDC80ULL;
constexpr uintptr_t kRvaStrEntityInfoCpp      = 0x10F9E60ULL;
constexpr uintptr_t kRvaPtrUnexpectedTokenMsg = 0x14A5010ULL;

// ---------------------------------------------------------------------------
// 9. Wave 2: Global operator new/delete lock-inc Debug Counter Contention Fix
// ---------------------------------------------------------------------------
// Each wrapper has an 8-byte `lock inc qword ptr [rip+disp32]` at +3..+10
// updating telemetry-only counters read solely by debug monitor 0x373940.
// Under 16-24 worker threads (breeds/mp_res/battle) these sit on the same
// 64-byte cache line (0x141566E60/0x141566E70) causing massive MESI bouncing.

constexpr uintptr_t kRvaOpNew = 0x373650ULL;
constexpr uint8_t kSigOpNew[16] = {
    0x48, 0x8B, 0xD1, 0xF0, 0x48, 0xFF, 0x05, 0x05,
    0x38, 0x1F, 0x01, 0x48, 0x8B, 0x0D, 0xEE, 0x37
};

constexpr uintptr_t kRvaOpDel = 0x373680ULL;
constexpr uint8_t kSigOpDel[16] = {
    0x48, 0x8B, 0xD1, 0xF0, 0x48, 0xFF, 0x05, 0xE5,
    0x37, 0x1F, 0x01, 0x48, 0x8B, 0x0D, 0xBE, 0x37
};

constexpr uintptr_t kRvaOpNewArr = 0x3736A0ULL;
constexpr uint8_t kSigOpNewArr[16] = {
    0x48, 0x8B, 0xD1, 0xF0, 0x48, 0xFF, 0x05, 0xB5,
    0x37, 0x1F, 0x01, 0x48, 0x8B, 0x0D, 0x9E, 0x37
};

constexpr uintptr_t kRvaOpDelArr = 0x3736D0ULL;
constexpr uint8_t kSigOpDelArr[16] = {
    0x48, 0x8B, 0xD1, 0xF0, 0x48, 0xFF, 0x05, 0x95,
    0x37, 0x1F, 0x01, 0x48, 0x8B, 0x0D, 0x6E, 0x37
};

// ---------------------------------------------------------------------------
// 10. Wave 3: O(N) Macro Parameter Substitution (0x67D620) & Bulk TGA Loader (0x148660)
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaSdlSubMacroParams = 0x67D620ULL;
constexpr uint8_t kSigSdlSubMacroParams[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x20, 0x48, 0x89, 0x4C,
    0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41
};

constexpr uintptr_t kRvaTgaLoad = 0x148660ULL;
constexpr uint8_t kSigTgaLoad[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x6C,
    0x24, 0x20, 0x56, 0x41, 0x54, 0x41, 0x55, 0x41
};

constexpr uintptr_t kRvaSurfaceLock   = 0x6F6520ULL;
constexpr uintptr_t kRvaSurfaceUnlock = 0x6F65E0ULL;

// ---------------------------------------------------------------------------
// 11. Wave 4: O(1) CreateCompiledForTags (0x77D6A0) & PCLMULQDQ CRC32 (0x4191F0)
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaCreateCompiledForTags = 0x77D6A0ULL;
constexpr uint8_t kSigCreateCompiledForTags[16] = {
    0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x56, 0x48,
    0x8D, 0xAC, 0x24, 0xE0, 0xF7, 0xFF, 0xFF, 0x48
};

constexpr uintptr_t kRvaCompiledMapHead       = 0x159F458ULL; // std::map<eTagSet, eCompiledInteraction> head
constexpr uintptr_t kRvaCompiledMapSize       = 0x159F460ULL; // uint64_t map size
constexpr uintptr_t kRvaEntityInfosBegin      = 0x159F468ULL; // std::vector<eInteractionEntityInfo> begin (stride 0x350)
constexpr uintptr_t kRvaEntityInfosEnd        = 0x159F470ULL; // std::vector<eInteractionEntityInfo> end
constexpr uintptr_t kRvaGenericTag            = 0x159F480ULL; // static eTag("generic") (0x60 bytes)
constexpr uintptr_t kRvaMatrixInitSentinel    = 0x1578698ULL; // uint64_t sentinel passed to Matrix::Resize

constexpr uintptr_t kRvaTagSetCopyCtor        = 0x565910ULL; // void* (void* dst, const void* src)
constexpr uintptr_t kRvaTagSetDtor            = 0x565A30ULL; // void  (void* tagSet)
constexpr uintptr_t kRvaTagCopyCtor           = 0x564DA0ULL; // void* (void* dst, const void* src)
constexpr uintptr_t kRvaTagVecEmplaceGrow     = 0x0E8DB0ULL; // void* (void* tagVec, void* where, const void* tag)
constexpr uintptr_t kRvaTagVecLess            = 0x1C3540ULL; // bool  (const void* aTagVec, const void* bTagVec)
constexpr uintptr_t kRvaCompiledCtor          = 0x780150ULL; // void* (void* compiled)
constexpr uintptr_t kRvaCompiledMapInsert     = 0x780A80ULL; // void* (void* map, const void* loc, void* node)
constexpr uintptr_t kRvaCompiledEventsGrow    = 0x77EFF0ULL; // void* (EnginePtrVector*, void** where, void* const* val)
constexpr uintptr_t kRvaCompiledMatrixResize  = 0x780680ULL; // void  (void* mat, int cols, int rows, uint8_t fill, void* const* val, uint64_t* sent)
constexpr uintptr_t kRvaCompiledRegisterEvent = 0x77E0E0ULL; // void  (void* compiled, int32_t eventIdx, void* eventPtr)

constexpr uintptr_t kRvaCrc32 = 0x4191F0ULL;
constexpr uint8_t kSigCrc32[16] = {
    0x40, 0x57, 0x48, 0x8D, 0x3D, 0x87, 0x42, 0xC7,
    0x00, 0x45, 0x8B, 0xD8, 0x4C, 0x8B, 0xD2, 0xF7
};

// ---------------------------------------------------------------------------
// 12. Wave 5: Single-Shot libdeflate .pak Reader (0x407770/0x407CA0) & Fast Save Deflate (0x41AB70)
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaPakReadEntry = 0x407770ULL;
constexpr uint8_t kSigPakReadEntry[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C,
    0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48
};

constexpr uintptr_t kRvaPakReadCurrentEntry = 0x407CA0ULL;
constexpr uint8_t kSigPakReadCurrentEntry[16] = {
    0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x74,
    0x24, 0x20, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48
};

constexpr uintptr_t kRvaZSeek64      = 0x4229F0ULL; // int64_t (z_filefunc*, void* stream, uint64_t off, int origin)
constexpr uintptr_t kRvaUnzGetOffset = 0x4249D0ULL; // uint64_t (void* unzFile)
constexpr uintptr_t kRvaUnzSetOffset = 0x424A50ULL; // int (void* unzFile, uint64_t off)

constexpr uintptr_t kRvaDeflateInit2 = 0x41AB70ULL;
constexpr uint8_t kSigDeflateInit2[16] = {
    0x40, 0x53, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41,
    0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x84
};

// ---------------------------------------------------------------------------
// 13. Wave 6: Zero-Copy Memory-Mapped .pak File I/O (zopen64 0x422C60 / zclose 0x422C40)
// ---------------------------------------------------------------------------

constexpr uintptr_t kRvaZOpen64 = 0x422C60ULL;
constexpr uint8_t kSigZOpen64[16] = {
    0x40, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x41, 0x8B,
    0xF8, 0x33, 0xC9, 0x83, 0xE7, 0x03, 0x48, 0x8B
};

constexpr uintptr_t kRvaZClose = 0x422C40ULL;
constexpr uint8_t kSigZClose[8] = {
    0x48, 0x8B, 0xCA, 0xE9, 0x44, 0x00, 0xB5, 0x00
};

} // namespace goh::offsets
