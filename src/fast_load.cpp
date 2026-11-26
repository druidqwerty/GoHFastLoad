#include "fast_load_api.h"

#include "fast_load_offsets.h"
#include "sdl_lexer_fast.h"
#include "seh_mem.h"

#include "MinHook.h"
#include "libdeflate.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <unordered_map>
#include <vector>

namespace goh::fastload {
namespace {

LogLineFn g_logFn = nullptr;
bool      g_ownMinHook = true;

void LogMsg(const char* fmt, ...) {
    if (!g_logFn || !fmt) {
        return;
    }
    char buf[1024]{};
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_logFn(buf);
}

using VoidNoArgFn          = void(__fastcall*)();
using IeEventCreateFn      = void*(__fastcall*)(void* sdlReader);
using SdlNextTokenFn       = bool(__fastcall*)(fastopt::SdlParserState* parser);
using SdlReaderNextTokFn   = void(__fastcall*)(fastopt::SdlReaderState* reader);
using SdlCheckTokenTypeFn  = bool(__fastcall*)(fastopt::SdlReaderState* reader, int32_t tokenType, int32_t kwId);
using SdlUnescapeFn        = void(__fastcall*)(fastopt::MsvcStdString* str, bool escape);
using UnicodeCaseBufFn     = size_t(__fastcall*)(const char* src, size_t srcLen, char* dst, size_t dstCap);
using UnicodeCaseStrFn     = void(__fastcall*)(fastopt::MsvcStdString* str);
using PathNormalizeFn      = void(__fastcall*)(fastopt::MsvcStdString* path);
using EStringToLowerFn     = void(__fastcall*)(void* unused, void* eStrInner);
using IntroVideoInitFn     = void(__fastcall*)(void* self);
using ModParseSpecFn       = void*(__fastcall*)(void* outPair, const void* inStr);
using ActionCreateByNameFn = void*(__fastcall*)(const fastopt::MsvcStdString* name);
using ActionLoadChildrenFn = void(__fastcall*)(void* parentAction, fastopt::SdlReaderState* reader);
using EntityInfoLoadFn     = void(__fastcall*)(void* entityInfo, fastopt::SdlReaderState* reader);
using SdlSubMacroParamsFn      = void(__fastcall*)(void* parser, const void* argMap);
using TgaLoadFn                = void(__fastcall*)(uint8_t* tga, void* surface, const int32_t* rect);
using SurfaceLockFn            = void*(__fastcall*)(void* lockOut, void* surface, int32_t mode);
using SurfaceUnlockFn          = void(__fastcall*)(void* lock);
using CreateCompiledForTagsFn  = void*(__fastcall*)(const void* inTags);
using Crc32Fn                  = uint32_t(__fastcall*)(uint32_t initCrc, const uint8_t* buf, uint32_t len);
using TagSetCopyCtorFn         = void*(__fastcall*)(void* dst, const void* src);
using TagSetDtorFn             = void(__fastcall*)(void* tagSet);
using TagCopyCtorFn            = void*(__fastcall*)(void* dst, const void* src);
using TagVecEmplaceGrowFn      = void*(__fastcall*)(void* tagVec, void* where, const void* tag);
using TagVecLessFn             = bool(__fastcall*)(const void* aTagVec, const void* bTagVec);
using CompiledCtorFn           = void*(__fastcall*)(void* compiled);
using CompiledMapInsertFn      = void*(__fastcall*)(void* map, const void* loc, void* node);
using CompiledMatrixResizeFn   = void(__fastcall*)(void* mat, int32_t cols, int32_t rows, uint8_t fill, void* const* val, uint64_t* sent);
using CompiledRegisterEventFn  = void(__fastcall*)(void* compiled, int32_t eventIdx, void* eventPtr);
using PakReadEntryFn           = bool(__fastcall*)(void* archive, const void* entry, void* dstBuf, uint32_t expectedSize);
using PakReadCurrentEntryFn    = bool(__fastcall*)(void* archive, void* dstBuf, uint32_t expectedSize);
using PakGetUnzFileFn          = void*(__fastcall*)(void* archive);
using ZSeek64Fn                = int64_t(__fastcall*)(void* filefunc, void* stream, uint64_t offset, int origin);
using ZReadFn                  = uint32_t(__fastcall*)(void* opaque, void* stream, void* buf, uint32_t size);
using UnzGetOffsetFn           = uint64_t(__fastcall*)(void* unzFile);
using UnzSetOffsetFn           = int(__fastcall*)(void* unzFile, uint64_t offset);
using DeflateInit2Fn           = int(__fastcall*)(void* strm, int level, int method, int windowBits, int memLevel, int strategy, const char* version, int streamSize);
using ZOpen64Fn                = void*(__fastcall*)(void* opaque, const wchar_t* path, int mode);
using ZCloseFn                 = int(__fastcall*)(void* opaque, void* stream);

// Internal engine helpers called from fast paths
using EngineAllocFn           = void*(__fastcall*)(size_t size);
using SdlReadStringFn         = const fastopt::MsvcStdString*(__fastcall*)(void* reader);
using SdlReadIdentFn          = const fastopt::MsvcStdString*(__fastcall*)(void* reader, uint8_t flag);
using SdlReadBraceFn          = void*(__fastcall*)(void* reader);
using SdlPrevTokenFn          = void(__fastcall*)(void* reader);
using SdlTokenPoolGetFn       = void*(__fastcall*)(void* pool);
using SdlReaderHandleParenFn  = bool(__fastcall*)(void* reader);
using SdlReaderHandleDirFn    = void(__fastcall*)(void* reader, uint8_t flag);
using SdlReaderPopStackFn     = void(__fastcall*)(void* reader);
using EStringDefaultCtorFn    = void*(__fastcall*)(void* eStr);
using EStringCtorFromStdStrFn = void*(__fastcall*)(void* eStr, const fastopt::MsvcStdString* src);
using EStringAssignFn         = void*(__fastcall*)(void* dst, const void* src);
using EStringDtorFn           = void(__fastcall*)(void* eStr);
using ActionFactoryCreateFn   = void*(__fastcall*)();
using ActionLoadFn            = void(__fastcall*)(void* action, void* reader);
using EntityInfoReadTagsFn    = void(__fastcall*)(void* tagsOut, const fastopt::MsvcStdString* str, uint8_t delim);
using EntityInfoTrySpecialFn  = bool(__fastcall*)(void* entityInfo, void* reader);
using EventHandlerCtorFn      = void*(__fastcall*)(void* mem, void* eventPtr, void* reader);
using EngineThrowFn           = void(__fastcall*)(const char* file, int32_t line, const char* msg, uint32_t code);

struct EnginePtrVector {
    void** begin;
    void** end;
    void** cap;
};
static_assert(sizeof(EnginePtrVector) == 24, "EnginePtrVector must be 24 bytes");

using EngineVecGrowPushFn = void*(__fastcall*)(EnginePtrVector* vec, void** where, void* const* val);

struct ActionFactoryEntry {
    const char*           name;
    ActionFactoryCreateFn createFn;
};

struct ActionFactoryNode {
    ActionFactoryNode*  next;
    ActionFactoryEntry* entry;
};

using ActionFactoryHeadFn = ActionFactoryNode**(__fastcall*)();

// ---------------------------------------------------------------------------
// Flat Open-Addressed Hash Tables (zero node allocs, single cache-line probe)
// ---------------------------------------------------------------------------

class FlatEventMap {
public:
    void Clear() {
        if (!slots_.empty()) {
            std::memset(slots_.data(), 0, slots_.size() * sizeof(Slot));
        }
        hasZero_ = false;
        zeroVal_ = nullptr;
        count_   = 0;
    }

    void EnsureInit(size_t pow2Cap = 131072) {
        if (slots_.size() < pow2Cap) {
            slots_.assign(pow2Cap, Slot{ 0, nullptr });
            mask_ = pow2Cap - 1;
        }
    }

    void* Find(uint64_t key) const noexcept {
        if (key == 0) {
            return hasZero_ ? zeroVal_ : nullptr;
        }
        if (slots_.empty()) {
            return nullptr;
        }
        size_t idx = static_cast<size_t>(key) & mask_;
        for (;;) {
            const Slot& s = slots_[idx];
            if (s.key == key) {
                return s.val;
            }
            if (s.key == 0) {
                return nullptr;
            }
            idx = (idx + 1) & mask_;
        }
    }

    void Insert(uint64_t key, void* val) {
        if (key == 0) {
            if (!hasZero_) {
                hasZero_ = true;
                zeroVal_ = val;
            }
            return;
        }
        if (slots_.empty()) {
            EnsureInit(131072);
        } else if ((count_ + 1) * 10 >= slots_.size() * 7) {
            Rehash(slots_.size() * 2);
        }
        size_t idx = static_cast<size_t>(key) & mask_;
        for (;;) {
            Slot& s = slots_[idx];
            if (s.key == 0) {
                s.key = key;
                s.val = val;
                ++count_;
                return;
            }
            if (s.key == key) {
                return;
            }
            idx = (idx + 1) & mask_;
        }
    }

private:
    struct Slot {
        uint64_t key;
        void*    val;
    };

    void Rehash(size_t newCap) {
        std::vector<Slot> next(newCap, Slot{ 0, nullptr });
        const size_t newMask = newCap - 1;
        for (const Slot& s : slots_) {
            if (s.key != 0) {
                size_t idx = static_cast<size_t>(s.key) & newMask;
                while (next[idx].key != 0) {
                    idx = (idx + 1) & newMask;
                }
                next[idx] = s;
            }
        }
        slots_.swap(next);
        mask_ = newMask;
    }

    std::vector<Slot> slots_;
    size_t            mask_    = 0;
    size_t            count_   = 0;
    bool              hasZero_ = false;
    void*             zeroVal_ = nullptr;
};

// Generation-stamped O(1) pointer set for duplicate {on} detection per entity.
class FlatPtrSet {
public:
    void Reset() {
        if (slots_.empty()) {
            slots_.assign(131072, Slot{ 0, 0 });
            mask_ = slots_.size() - 1;
            gen_  = 1;
        } else {
            ++gen_;
            if (gen_ == 0) {
                std::memset(slots_.data(), 0, slots_.size() * sizeof(Slot));
                gen_ = 1;
            }
        }
        count_ = 0;
    }

    // Returns true if ptr was ALREADY present; otherwise inserts it and returns false.
    bool CheckAndInsert(void* ptr) {
        const uintptr_t key = reinterpret_cast<uintptr_t>(ptr);
        if ((count_ + 1) * 10 >= slots_.size() * 7) {
            Grow(slots_.size() * 2);
        }
        size_t idx = MixPtr(key) & mask_;
        for (;;) {
            Slot& s = slots_[idx];
            if (s.gen != gen_) {
                s.key = key;
                s.gen = gen_;
                ++count_;
                return false;
            }
            if (s.key == key) {
                return true;
            }
            idx = (idx + 1) & mask_;
        }
    }

private:
    struct Slot {
        uintptr_t key;
        uint32_t  gen;
    };

    static size_t MixPtr(uintptr_t p) noexcept {
        uint64_t x = static_cast<uint64_t>(p) >> 3;
        x ^= x >> 33;
        x *= 0xff51afd7ed558ccdULL;
        x ^= x >> 33;
        return static_cast<size_t>(x);
    }

    void Grow(size_t newCap) {
        std::vector<Slot> next(newCap, Slot{ 0, 0 });
        const size_t newMask = newCap - 1;
        for (const Slot& s : slots_) {
            if (s.gen == gen_) {
                size_t idx = MixPtr(s.key) & newMask;
                while (next[idx].gen == gen_) {
                    idx = (idx + 1) & newMask;
                }
                next[idx] = s;
            }
        }
        slots_.swap(next);
        mask_ = newMask;
    }

    std::vector<Slot> slots_;
    size_t            mask_  = 0;
    size_t            count_ = 0;
    uint32_t          gen_   = 0;
};

// Static immutable case-insensitive factory map for eInteractionAction (built once lazily).
class FlatActionFactoryMap {
public:
    static constexpr size_t kCap  = 1024;
    static constexpr size_t kMask = kCap - 1;

    void Build(ActionFactoryNode* head) noexcept {
        std::memset(slots_, 0, sizeof(slots_));
        size_t count = 0;
        for (ActionFactoryNode* n = head; n != nullptr; n = n->next) {
            ActionFactoryEntry* e = n->entry;
            if (!e || !e->name) {
                continue;
            }
            const size_t len = std::strlen(e->name);
            const uint64_t h = fastopt::HashLowerAsciiFnv1a(e->name, len);
            size_t idx = static_cast<size_t>(h) & kMask;
            for (size_t probe = 0; probe < kCap; ++probe) {
                if (slots_[idx].entry == nullptr) {
                    slots_[idx].hash  = h;
                    slots_[idx].entry = e;
                    ++count;
                    break;
                }
                if (slots_[idx].hash == h &&
                    fastopt::EqualsIgnoreCaseAscii(e->name, len, slots_[idx].entry->name)) {
                    break;
                }
                idx = (idx + 1) & kMask;
            }
            if (count >= 768) {
                break;
            }
        }
        factoryCount_ = count;
    }

    ActionFactoryEntry* Find(const char* name, size_t len) const noexcept {
        const uint64_t h = fastopt::HashLowerAsciiFnv1a(name, len);
        size_t idx = static_cast<size_t>(h) & kMask;
        for (size_t probe = 0; probe < kCap; ++probe) {
            const Slot& s = slots_[idx];
            if (!s.entry) {
                return nullptr;
            }
            if (s.hash == h && fastopt::EqualsIgnoreCaseAscii(name, len, s.entry->name)) {
                return s.entry;
            }
            idx = (idx + 1) & kMask;
        }
        return nullptr;
    }

    size_t Count() const noexcept { return factoryCount_; }

private:
    struct Slot {
        uint64_t            hash;
        ActionFactoryEntry* entry;
    };
    Slot   slots_[kCap]{};
    size_t factoryCount_ = 0;
};

// ---------------------------------------------------------------------------
// Wave 4A Data Structures: O(1) CreateCompiledForTags (0x14077D6A0)
// ---------------------------------------------------------------------------

struct CompiledMapNode {
    CompiledMapNode* left;        // +0x00
    CompiledMapNode* parent;      // +0x08
    CompiledMapNode* right;       // +0x10
    uint8_t          color;       // +0x18
    uint8_t          isnil;       // +0x19
    uint8_t          pad1A[6];    // +0x1A..+0x1F
    uint8_t          key[0x330];  // +0x20 (eTagSet; tagVec at +0x330, begin at +0x338, end at +0x340)
    uint8_t          val[0x130];  // +0x350 (eCompiledInteraction)
};
static_assert(sizeof(CompiledMapNode) == 0x480, "CompiledMapNode must be 0x480 bytes");
static_assert(offsetof(CompiledMapNode, isnil) == 0x19, "CompiledMapNode isnil offset");
static_assert(offsetof(CompiledMapNode, key) == 0x20, "CompiledMapNode key offset");
static_assert(offsetof(CompiledMapNode, val) == 0x350, "CompiledMapNode val offset");

struct CompiledMapHeader {
    CompiledMapNode* head;
    uint64_t         size;
};

struct CompiledMapInsertLoc {
    CompiledMapNode* parent;
    int32_t          dir; // 1 = insert left, 0 = insert right
    int32_t          pad;
};

struct EntityInfoVec {
    uint8_t* begin;
    uint8_t* end;
    uint8_t* cap;
};

constexpr size_t kEntityInfoStride = 0x350u;
constexpr size_t kTagStride        = 0x60u;

inline uint64_t HashTagSequence(const uint8_t* begin, size_t count, const uint8_t* extraTag) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < count; ++i) {
        const uint64_t th = *reinterpret_cast<const uint64_t*>(begin + i * kTagStride);
        h ^= th + 0x9e3779b97f4a7c15ULL;
        h *= 1099511628211ULL;
    }
    if (extraTag) {
        const uint64_t th = *reinterpret_cast<const uint64_t*>(extraTag);
        h ^= th + 0x9e3779b97f4a7c15ULL;
        h *= 1099511628211ULL;
    }
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return h ? h : 1ULL;
}

inline bool TagsEqualExact(const uint8_t* aTag, const uint8_t* bTag) noexcept {
    if (*reinterpret_cast<const uint64_t*>(aTag) != *reinterpret_cast<const uint64_t*>(bTag)) {
        return false;
    }
    const auto* aStr = reinterpret_cast<const fastopt::MsvcStdString*>(aTag + 0x40);
    const auto* bStr = reinterpret_cast<const fastopt::MsvcStdString*>(bTag + 0x40);
    return aStr->size == bStr->size &&
           (aStr->size == 0 || std::memcmp(aStr->data(), bStr->data(), aStr->size) == 0);
}

inline bool CompiledNodeMatchesQuery(const CompiledMapNode* node,
                                     const uint8_t* inBegin, size_t inCount,
                                     const uint8_t* extraTag) noexcept {
    const uint8_t* nBegin = *reinterpret_cast<const uint8_t* const*>(node->key + 0x318);
    const uint8_t* nEnd   = *reinterpret_cast<const uint8_t* const*>(node->key + 0x320);
    const size_t nCount   = (nBegin && nEnd >= nBegin) ? static_cast<size_t>(nEnd - nBegin) / kTagStride : 0;
    const size_t qCount   = inCount + (extraTag ? 1u : 0u);
    if (nCount != qCount) {
        return false;
    }
    for (size_t i = 0; i < inCount; ++i) {
        if (!TagsEqualExact(nBegin + i * kTagStride, inBegin + i * kTagStride)) {
            return false;
        }
    }
    if (extraTag && !TagsEqualExact(nBegin + inCount * kTagStride, extraTag)) {
        return false;
    }
    return true;
}

// O(1) flat cache mapping effective eTagSet -> CompiledMapNode* (zero allocs on hit!)
class FlatCompiledTagCache {
public:
    void Clear() {
        if (!slots_.empty()) {
            std::memset(slots_.data(), 0, slots_.size() * sizeof(Slot));
        }
        count_ = 0;
    }

    CompiledMapNode* Find(uint64_t seqHash, const uint8_t* inBegin, size_t inCount,
                          const uint8_t* extraTag) const noexcept {
        if (slots_.empty()) {
            return nullptr;
        }
        size_t idx = static_cast<size_t>(seqHash) & mask_;
        for (;;) {
            const Slot& s = slots_[idx];
            if (!s.node) {
                return nullptr;
            }
            if (s.hash == seqHash && CompiledNodeMatchesQuery(s.node, inBegin, inCount, extraTag)) {
                return s.node;
            }
            idx = (idx + 1) & mask_;
        }
    }

    void Insert(uint64_t seqHash, CompiledMapNode* node) {
        if (!node) {
            return;
        }
        if (slots_.empty()) {
            slots_.assign(4096, Slot{ 0, nullptr });
            mask_ = slots_.size() - 1;
        } else if ((count_ + 1) * 10 >= slots_.size() * 7) {
            Rehash(slots_.size() * 2);
        }
        size_t idx = static_cast<size_t>(seqHash) & mask_;
        for (;;) {
            Slot& s = slots_[idx];
            if (!s.node) {
                s.hash = seqHash;
                s.node = node;
                ++count_;
                return;
            }
            if (s.node == node) {
                return;
            }
            idx = (idx + 1) & mask_;
        }
    }

private:
    struct Slot {
        uint64_t         hash;
        CompiledMapNode* node;
    };

    void Rehash(size_t newCap) {
        std::vector<Slot> next(newCap, Slot{ 0, nullptr });
        const size_t newMask = newCap - 1;
        for (const Slot& s : slots_) {
            if (s.node) {
                size_t idx = static_cast<size_t>(s.hash) & newMask;
                while (next[idx].node) {
                    idx = (idx + 1) & newMask;
                }
                next[idx] = s;
            }
        }
        slots_.swap(next);
        mask_ = newMask;
    }

    std::vector<Slot> slots_;
    size_t            mask_  = 0;
    size_t            count_ = 0;
};

// Generation-stamped O(1) pointer -> uint32_t index map (replaces 540M + 1.08B loops!)
class FlatPtrToIdxMap {
public:
    void Reset() {
        if (slots_.empty()) {
            slots_.assign(131072, Slot{ 0, 0, 0 });
            mask_ = slots_.size() - 1;
            gen_  = 1;
        } else {
            ++gen_;
            if (gen_ == 0) {
                std::memset(slots_.data(), 0, slots_.size() * sizeof(Slot));
                gen_ = 1;
            }
        }
        count_ = 0;
    }

    // Returns true if inserted (new), false if already existed.
    bool InsertIfAbsent(void* ptr, uint32_t newVal) {
        const uintptr_t key = reinterpret_cast<uintptr_t>(ptr);
        if ((count_ + 1) * 10 >= slots_.size() * 7) {
            Grow(slots_.size() * 2);
        }
        size_t idx = MixPtr(key) & mask_;
        for (;;) {
            Slot& s = slots_[idx];
            if (s.gen != gen_) {
                s.key = key;
                s.val = newVal;
                s.gen = gen_;
                ++count_;
                return true;
            }
            if (s.key == key) {
                return false;
            }
            idx = (idx + 1) & mask_;
        }
    }

    uint32_t Find(void* ptr) const noexcept {
        const uintptr_t key = reinterpret_cast<uintptr_t>(ptr);
        size_t idx = MixPtr(key) & mask_;
        for (;;) {
            const Slot& s = slots_[idx];
            if (s.gen != gen_) {
                return 0xFFFFFFFFu;
            }
            if (s.key == key) {
                return s.val;
            }
            idx = (idx + 1) & mask_;
        }
    }

private:
    struct Slot {
        uintptr_t key;
        uint32_t  val;
        uint32_t  gen;
    };

    static size_t MixPtr(uintptr_t p) noexcept {
        uint64_t x = static_cast<uint64_t>(p) >> 3;
        x ^= x >> 33;
        x *= 0xff51afd7ed558ccdULL;
        x ^= x >> 33;
        return static_cast<size_t>(x);
    }

    void Grow(size_t newCap) {
        std::vector<Slot> next(newCap, Slot{ 0, 0, 0 });
        const size_t newMask = newCap - 1;
        for (const Slot& s : slots_) {
            if (s.gen == gen_) {
                size_t idx = MixPtr(s.key) & newMask;
                while (next[idx].gen == gen_) {
                    idx = (idx + 1) & newMask;
                }
                next[idx] = s;
            }
        }
        slots_.swap(next);
        mask_ = newMask;
    }

    std::vector<Slot> slots_;
    size_t            mask_  = 0;
    size_t            count_ = 0;
    uint32_t          gen_   = 0;
};

// CSR Inverted Tag Index for g_entityInfos (replaces linear scan of all 2,942 infos)
class FlatEntityTagIndex {
public:
    void Clear() {
        builtBegin_ = nullptr;
        builtEnd_   = nullptr;
        numInfos_   = 0;
        reqCounts_.clear();
        emptyInfos_.clear();
        buckets_.clear();
        postings_.clear();
    }

    void EnsureBuilt(const uint8_t* infosBegin, const uint8_t* infosEnd) {
        if (infosBegin == builtBegin_ && infosEnd == builtEnd_) {
            return;
        }
        builtBegin_ = infosBegin;
        builtEnd_   = infosEnd;
        numInfos_   = (infosBegin && infosEnd >= infosBegin)
            ? static_cast<size_t>(infosEnd - infosBegin) / kEntityInfoStride
            : 0;

        reqCounts_.assign(numInfos_, 0);
        emptyInfos_.clear();
        seenGen_.assign(numInfos_, 0);
        seenCount_.assign(numInfos_, 0);
        queryGen_ = 0;

        if (numInfos_ == 0) {
            buckets_.clear();
            postings_.clear();
            return;
        }

        // Pass 1: collect deduplicated (tagHash, infoIdx) pairs
        struct Pair {
            uint64_t tagHash;
            uint32_t infoIdx;
        };
        std::vector<Pair> pairs;
        pairs.reserve(numInfos_ * 2);

        uint64_t localTags[64]{};
        std::vector<uint64_t> extraTags;

        for (uint32_t i = 0; i < static_cast<uint32_t>(numInfos_); ++i) {
            const uint8_t* info   = infosBegin + static_cast<size_t>(i) * kEntityInfoStride;
            const uint8_t* tBegin = *reinterpret_cast<const uint8_t* const*>(info + 0x320);
            const uint8_t* tEnd   = *reinterpret_cast<const uint8_t* const*>(info + 0x328);
            const size_t   tCount = (tBegin && tEnd >= tBegin)
                ? static_cast<size_t>(tEnd - tBegin) / kTagStride
                : 0;
            if (tCount == 0) {
                emptyInfos_.push_back(i);
                continue;
            }

            size_t uniq = 0;
            extraTags.clear();
            for (size_t k = 0; k < tCount; ++k) {
                const uint64_t th = *reinterpret_cast<const uint64_t*>(tBegin + k * kTagStride);
                bool dup = false;
                if (extraTags.empty()) {
                    for (size_t u = 0; u < uniq; ++u) {
                        if (localTags[u] == th) {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup) {
                        if (uniq < 64) {
                            localTags[uniq++] = th;
                        } else {
                            extraTags.assign(localTags, localTags + 64);
                            extraTags.push_back(th);
                        }
                        pairs.push_back(Pair{ th, i });
                    }
                } else {
                    for (uint64_t prev : extraTags) {
                        if (prev == th) {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup) {
                        extraTags.push_back(th);
                        pairs.push_back(Pair{ th, i });
                    }
                }
            }
            reqCounts_[i] = static_cast<uint32_t>(extraTags.empty() ? uniq : extraTags.size());
        }

        // Pass 2: sort by (tagHash, infoIdx) and build CSR + open-addressed bucket map
        std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) {
            return (a.tagHash != b.tagHash) ? (a.tagHash < b.tagHash) : (a.infoIdx < b.infoIdx);
        });

        size_t uniqueKeys = 0;
        for (size_t i = 0; i < pairs.size(); ) {
            ++uniqueKeys;
            const uint64_t h = pairs[i].tagHash;
            while (i < pairs.size() && pairs[i].tagHash == h) {
                ++i;
            }
        }

        size_t cap = 1024;
        while (cap * 7 < (uniqueKeys + 1) * 10) {
            cap *= 2;
        }
        buckets_.assign(cap, Bucket{ 0, 0, 0, false });
        mask_ = cap - 1;
        postings_.resize(pairs.size());

        for (size_t i = 0; i < pairs.size(); ) {
            const uint64_t h = pairs[i].tagHash;
            const uint32_t start = static_cast<uint32_t>(i);
            while (i < pairs.size() && pairs[i].tagHash == h) {
                postings_[i] = pairs[i].infoIdx;
                ++i;
            }
            const uint32_t cnt = static_cast<uint32_t>(i) - start;
            size_t slot = Mix64(h) & mask_;
            while (buckets_[slot].used) {
                slot = (slot + 1) & mask_;
            }
            buckets_[slot] = Bucket{ h, start, cnt, true };
        }
    }

    // Populates outMatched with sorted ascending indices of all infos whose requiredTags <= queryTags.
    void Query(const uint64_t* queryTagHashes, size_t queryCount, std::vector<uint32_t>* outMatched) {
        outMatched->clear();
        if (!emptyInfos_.empty()) {
            outMatched->insert(outMatched->end(), emptyInfos_.begin(), emptyInfos_.end());
        }
        if (buckets_.empty() || queryCount == 0) {
            return;
        }

        ++queryGen_;
        if (queryGen_ == 0) {
            std::memset(seenGen_.data(), 0, seenGen_.size() * sizeof(uint32_t));
            queryGen_ = 1;
        }

        // Deduplicate queryTagHashes so duplicate query tags never double-increment seenCount
        uint64_t uniqStack[64]{};
        std::vector<uint64_t> uniqHeap;
        size_t uniqCount = 0;

        for (size_t q = 0; q < queryCount; ++q) {
            const uint64_t th = queryTagHashes[q];
            bool dup = false;
            const uint64_t* arr = uniqHeap.empty() ? uniqStack : uniqHeap.data();
            for (size_t u = 0; u < uniqCount; ++u) {
                if (arr[u] == th) {
                    dup = true;
                    break;
                }
            }
            if (dup) {
                continue;
            }
            if (uniqHeap.empty() && uniqCount < 64) {
                uniqStack[uniqCount++] = th;
            } else {
                if (uniqHeap.empty()) {
                    uniqHeap.assign(uniqStack, uniqStack + 64);
                }
                uniqHeap.push_back(th);
                ++uniqCount;
            }

            // Lookup posting list for th
            size_t slot = Mix64(th) & mask_;
            for (;;) {
                const Bucket& b = buckets_[slot];
                if (!b.used) {
                    break;
                }
                if (b.tagHash == th) {
                    const uint32_t* p = postings_.data() + b.offset;
                    for (uint32_t k = 0; k < b.count; ++k) {
                        const uint32_t infoIdx = p[k];
                        uint32_t c = 1;
                        if (seenGen_[infoIdx] != queryGen_) {
                            seenGen_[infoIdx]   = queryGen_;
                            seenCount_[infoIdx] = 1;
                        } else {
                            c = ++seenCount_[infoIdx];
                        }
                        if (c == reqCounts_[infoIdx]) {
                            outMatched->push_back(infoIdx);
                        }
                    }
                    break;
                }
                slot = (slot + 1) & mask_;
            }
        }

        if (outMatched->size() > 1) {
            std::sort(outMatched->begin(), outMatched->end());
        }
    }

private:
    struct Bucket {
        uint64_t tagHash;
        uint32_t offset;
        uint32_t count;
        bool     used;
    };

    static size_t Mix64(uint64_t x) noexcept {
        x ^= x >> 33;
        x *= 0xff51afd7ed558ccdULL;
        x ^= x >> 33;
        return static_cast<size_t>(x);
    }

    const uint8_t*        builtBegin_ = nullptr;
    const uint8_t*        builtEnd_   = nullptr;
    size_t                numInfos_   = 0;
    std::vector<uint32_t> reqCounts_;
    std::vector<uint32_t> emptyInfos_;
    std::vector<Bucket>   buckets_;
    size_t                mask_       = 0;
    std::vector<uint32_t> postings_;
    std::vector<uint32_t> seenGen_;
    std::vector<uint32_t> seenCount_;
    uint32_t              queryGen_   = 0;
};

// ---------------------------------------------------------------------------
// Wave 8: Zero-VirtualFree Chunked-Ring RAM Cache + Direct OVERLAPPED .pak I/O
// ---------------------------------------------------------------------------

struct PakCacheKey {
    uint64_t pakGenId;
    uint64_t offsetKey; // bit 63 = 0 for Central Directory offset, 1 for Local Header offset
    uint32_t expectedSize;

    bool operator==(const PakCacheKey& o) const noexcept {
        return pakGenId     == o.pakGenId &&
               offsetKey    == o.offsetKey &&
               expectedSize == o.expectedSize;
    }
};

struct PakCacheKeyHash {
    size_t operator()(const PakCacheKey& k) const noexcept {
        uint64_t h = (k.pakGenId * 0x9e3779b97f4a7c15ULL) ^ k.offsetKey;
        h ^= static_cast<uint64_t>(k.expectedSize) * 0xbf58476d1ce4e5b9ULL;
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccdULL;
        h ^= h >> 33;
        return static_cast<size_t>(h);
    }
};

// Fixed-slab chunked ring cache backed by lazy 64 MiB VirtualAlloc slabs.
// Zero per-entry malloc/free, zero NtFreeVirtualMemory TLB shootdowns during eviction,
// and 100% parallel shared-lock reads!
class BoundedPakCache {
public:
    static constexpr size_t kSlabBytes           = 64u * 1024u * 1024u; // 64 MiB per slab
    static constexpr size_t kMaxSingleEntryBytes = 32u * 1024u * 1024u; // 32 MiB max per cached asset

    void Configure(size_t maxBytes) {
        AcquireSRWLockExclusive(&lock_);
        FreeAllSlabsLocked();
        const size_t numSlabs = maxBytes / kSlabBytes;
        maxBytes_ = numSlabs * kSlabBytes;
        slabs_.resize(numSlabs);
        curSlab_ = 0;
        if (numSlabs > 0) {
            map_.reserve(65536);
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    void Clear(bool releaseMemory = false) {
        AcquireSRWLockExclusive(&lock_);
        if (releaseMemory) {
            FreeAllSlabsLocked();
            maxBytes_ = 0;
        } else {
            map_.clear();
            for (Slab& s : slabs_) {
                s.used = 0;
                s.keys.clear();
            }
            curSlab_ = 0;
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    bool TryCopyOut(const PakCacheKey& key, void* dstBuf, uint32_t expectedSize) const noexcept {
        if (maxBytes_ == 0 || expectedSize > kMaxSingleEntryBytes) {
            return false;
        }
        AcquireSRWLockShared(&lock_);
        const auto it = map_.find(key);
        if (it != map_.end() && it->second.size == expectedSize) {
            const Slab& slab = slabs_[it->second.slabIdx];
            if (slab.mem) {
                std::memcpy(dstBuf, slab.mem + it->second.offset, expectedSize);
                ReleaseSRWLockShared(&lock_);
                return true;
            }
        }
        ReleaseSRWLockShared(&lock_);
        return false;
    }

    void Insert(const PakCacheKey& key, const void* srcBuf, uint32_t size) {
        if (maxBytes_ == 0 || size == 0 || size > kMaxSingleEntryBytes) {
            return;
        }

        AcquireSRWLockExclusive(&lock_);
        if (slabs_.empty() || map_.find(key) != map_.end()) {
            ReleaseSRWLockExclusive(&lock_);
            return;
        }

        const size_t alignedSize = (static_cast<size_t>(size) + 15u) & ~static_cast<size_t>(15u);
        Slab* s = &slabs_[curSlab_];
        if (s->used + alignedSize > kSlabBytes) {
            curSlab_ = (curSlab_ + 1u) % slabs_.size();
            s = &slabs_[curSlab_];
            // Bulk-evict oldest 64 MiB slab without calling VirtualFree!
            for (const PakCacheKey& oldKey : s->keys) {
                map_.erase(oldKey);
            }
            s->keys.clear();
            s->used = 0;
        }
        if (!s->mem) {
            s->mem = static_cast<uint8_t*>(
                VirtualAlloc(nullptr, kSlabBytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            if (!s->mem) {
                ReleaseSRWLockExclusive(&lock_);
                return;
            }
        }

        const uint32_t off = static_cast<uint32_t>(s->used);
        std::memcpy(s->mem + off, srcBuf, size);
        s->used += alignedSize;
        s->keys.push_back(key);
        map_.emplace(key, Loc{ static_cast<uint32_t>(curSlab_), off, size });
        ReleaseSRWLockExclusive(&lock_);
    }

    size_t MaxBytes() const noexcept { return maxBytes_; }

private:
    struct Loc {
        uint32_t slabIdx;
        uint32_t offset;
        uint32_t size;
    };

    struct Slab {
        uint8_t*                 mem  = nullptr;
        size_t                   used = 0;
        std::vector<PakCacheKey> keys;
    };

    void FreeAllSlabsLocked() {
        map_.clear();
        for (Slab& s : slabs_) {
            if (s.mem) {
                VirtualFree(s.mem, 0, MEM_RELEASE);
                s.mem = nullptr;
            }
            s.used = 0;
            s.keys.clear();
        }
        slabs_.clear();
        curSlab_ = 0;
    }

    mutable SRWLOCK                                      lock_     = SRWLOCK_INIT;
    size_t                                               maxBytes_ = 0;
    size_t                                               curSlab_  = 0;
    std::vector<Slab>                                    slabs_;
    std::unordered_map<PakCacheKey, Loc, PakCacheKeyHash> map_;
};

// Direct Win32 OVERLAPPED read-only .pak registry (FILE* -> HANDLE + unique generation ID)
struct DirectPakFile {
    HANDLE   hFile    = INVALID_HANDLE_VALUE;
    uint64_t fileSize = 0;
    uint64_t genId    = 0;
};

struct PakThreadScratch {
    std::vector<uint8_t>     compBuf;
    libdeflate_decompressor* decomp = nullptr;
    HANDLE                   hEvent = nullptr;

    ~PakThreadScratch() {
        if (decomp) {
            libdeflate_free_decompressor(decomp);
            decomp = nullptr;
        }
        if (hEvent) {
            CloseHandle(hEvent);
            hEvent = nullptr;
        }
    }
};

struct Config {
    bool enabled          = true;
    bool cacheIe          = true;
    bool fastIeEvents     = true;
    bool fastSdlLexer     = true;
    bool fastUnicode      = true;
    bool skipIntro        = true;
    bool skipSplashWait   = true;
    bool fixModParseSpec  = true;
    bool fastActionLookup = true;
    bool fastEntityDup    = true;
    bool fastAllocCounter = true;
    bool fastMacroSub       = true;
    bool fastTgaLoad        = true;
    bool fastCompiledTags   = true;
    bool fastCrc32          = true;
    bool fastPakRead        = true;
    bool directPakIo        = true;
    bool verifyPakCrc       = false;
    bool fastSaveCompress   = true;
    int  pakCacheMb         = -1; // -1 = auto (6144 MB on >=48 GB RAM, 3072 on >=28 GB, 1024 on >=14 GB, 256 on >=7 GB)
};

uintptr_t g_base       = 0;
HMODULE   g_selfModule = nullptr;
Config    g_cfg{};

std::atomic<bool>     g_cacheEnabled{ true };
std::atomic<bool>     g_shuttingDown{ false };
std::atomic<bool>     g_hooksInstalled{ false };
std::atomic<bool>     g_splashPatched{ false };
std::atomic<bool>     g_allocPatched{ false };
std::atomic<bool>     g_ieCached{ false };
std::atomic<int>      g_inDoneForModDepth{ 0 };
std::atomic<DWORD>    g_ieReloadOwnerTid{ 0 };
std::atomic<uint32_t> g_ieLoadCount{ 0 };
std::atomic<uint32_t> g_ieSkipCount{ 0 };
std::atomic<uint64_t> g_ieLastLoadMs{ 0 };
std::atomic<uint64_t> g_ieTotalSavedMs{ 0 };
std::atomic<uint32_t> g_introSkips{ 0 };
std::atomic<uint32_t> g_modParseSpecCalls{ 0 };
std::atomic<uint64_t> g_compiledTagHits{ 0 };
std::atomic<uint64_t> g_compiledTagMisses{ 0 };
std::atomic<uint64_t> g_pakDeflateCount{ 0 };
std::atomic<uint64_t> g_pakStoredCount{ 0 };
std::atomic<uint64_t> g_pakMappedReads{ 0 };
std::atomic<uint64_t> g_pakMappedFiles{ 0 };
std::atomic<uint64_t> g_pakCacheHits{ 0 };
std::atomic<uint64_t> g_pakCacheHitBytes{ 0 };
std::atomic<uint64_t> g_pakDecompBytes{ 0 };
std::atomic<uint64_t> g_pakFallbackCount{ 0 };
std::atomic<uint64_t> g_deflateFastCount{ 0 };

// Non-atomic hot counters updated only under reload owner or approximated without lock prefix
uint64_t g_evCustomHits   = 0;
uint64_t g_evCustomMisses = 0;
uint64_t g_evBuiltinCalls = 0;

// Original trampolines
VoidNoArgFn          g_origCoreDoneForMod    = nullptr;
VoidNoArgFn          g_origIeDone            = nullptr;
VoidNoArgFn          g_origIeReload          = nullptr;
IeEventCreateFn      g_origIeEventCreate     = nullptr;
SdlNextTokenFn       g_origSdlNextToken      = nullptr;
SdlReaderNextTokFn   g_origSdlReaderNextTok  = nullptr;
SdlCheckTokenTypeFn  g_origSdlCheckTokenType = nullptr;
SdlUnescapeFn        g_origSdlUnescape       = nullptr;
UnicodeCaseBufFn     g_origUnicodeToLowerBuf = nullptr;
UnicodeCaseBufFn     g_origUnicodeToUpperBuf = nullptr;
UnicodeCaseStrFn     g_origUnicodeToLowerStr = nullptr;
UnicodeCaseStrFn     g_origUnicodeToUpperStr = nullptr;
PathNormalizeFn      g_origPathNormalize     = nullptr;
EStringToLowerFn     g_origEStringToLower    = nullptr;
IntroVideoInitFn     g_origIntroVideoInit    = nullptr;
ModParseSpecFn       g_origModParseSpec      = nullptr;
ActionCreateByNameFn g_origActionCreateName  = nullptr;
ActionLoadChildrenFn g_origActionLoadChild   = nullptr;
EntityInfoLoadFn     g_origEntityInfoLoad    = nullptr;
SdlSubMacroParamsFn      g_origSdlSubMacroParams     = nullptr;
TgaLoadFn                g_origTgaLoad               = nullptr;
CreateCompiledForTagsFn  g_origCreateCompiledForTags = nullptr;
Crc32Fn                  g_origCrc32                 = nullptr;
PakReadEntryFn           g_origPakReadEntry          = nullptr;
PakReadCurrentEntryFn    g_origPakReadCurrentEntry   = nullptr;
DeflateInit2Fn           g_origDeflateInit2          = nullptr;
ZOpen64Fn                g_origZOpen64               = nullptr;
ZCloseFn                 g_origZClose                = nullptr;

// Resolved engine helper pointers
SurfaceLockFn                 g_fnSurfaceLock           = nullptr;
SurfaceUnlockFn               g_fnSurfaceUnlock         = nullptr;
TagSetCopyCtorFn              g_fnTagSetCopyCtor        = nullptr;
TagSetDtorFn                  g_fnTagSetDtor            = nullptr;
TagCopyCtorFn                 g_fnTagCopyCtor           = nullptr;
TagVecEmplaceGrowFn           g_fnTagVecEmplaceGrow     = nullptr;
TagVecLessFn                  g_fnTagVecLess            = nullptr;
CompiledCtorFn                g_fnCompiledCtor          = nullptr;
CompiledMapInsertFn           g_fnCompiledMapInsert     = nullptr;
EngineVecGrowPushFn           g_fnCompiledEventsGrow    = nullptr;
CompiledMatrixResizeFn        g_fnCompiledMatrixResize  = nullptr;
CompiledRegisterEventFn       g_fnCompiledRegisterEvent = nullptr;
ZSeek64Fn                     g_fnZSeek64               = nullptr;
UnzGetOffsetFn                g_fnUnzGetOffset          = nullptr;
UnzSetOffsetFn                g_fnUnzSetOffset          = nullptr;
fastopt::EngineStringAssignFn g_fnStdStringAssign       = nullptr;
fastopt::EnginePostTokenFn    g_fnSdlPostToken          = nullptr;
EngineAllocFn                 g_fnEngineAlloc           = nullptr;
SdlCheckTokenTypeFn           g_fnSdlCheckTokenType     = nullptr;
SdlReadStringFn               g_fnSdlReadString         = nullptr;
SdlReadIdentFn                g_fnSdlReadIdent          = nullptr;
SdlReadBraceFn                g_fnSdlReadOpenBrace      = nullptr;
SdlReadBraceFn                g_fnSdlReadCloseBrace     = nullptr;
SdlPrevTokenFn                g_fnSdlPrevToken          = nullptr;
SdlTokenPoolGetFn             g_fnSdlTokenPoolGet       = nullptr;
void*                         g_ptrGlobalSdlTokenPool   = nullptr;
SdlReaderHandleParenFn        g_fnSdlReaderHandleParen  = nullptr;
SdlReaderHandleDirFn          g_fnSdlReaderHandleDir    = nullptr;
SdlReaderPopStackFn           g_fnSdlReaderPopStack     = nullptr;
EStringDefaultCtorFn          g_fnEStringDefCtor        = nullptr;
EStringCtorFromStdStrFn       g_fnEStringFromStdStr     = nullptr;
EStringAssignFn               g_fnEStringAssign         = nullptr;
EStringDtorFn                 g_fnEStringDtor           = nullptr;
EngineVecGrowPushFn           g_fnIeVecGrowPush         = nullptr;
ActionFactoryHeadFn           g_fnActionFactoryHead     = nullptr;
EngineVecGrowPushFn           g_fnActionVecGrowPush     = nullptr;
EngineVecGrowPushFn           g_fnActionChildVecGrow    = nullptr;
EntityInfoReadTagsFn          g_fnEntityInfoReadTags    = nullptr;
EntityInfoTrySpecialFn        g_fnEntityInfoTrySpecial  = nullptr;
EventHandlerCtorFn            g_fnEventHandlerCtor      = nullptr;
EngineVecGrowPushFn           g_fnEventHandlerVecGrow   = nullptr;
EngineThrowFn                 g_fnEngineThrow           = nullptr;
const char*                   g_strEventAlreadyDef      = nullptr;
const char*                   g_strEntityInfoCpp        = nullptr;
const char**                  g_ptrUnexpectedTokenMsg   = nullptr;
uintptr_t                     g_vtIeEventBase           = 0;
uintptr_t                     g_vtIeEventCustom         = 0;

// O(1) interning index for g_events
SRWLOCK         g_ieIndexLock = SRWLOCK_INIT;
FlatEventMap    g_customEventMap;
EnginePtrVector g_builtinShadowVec{ nullptr, nullptr, nullptr };
size_t          g_indexedEventCount = 0;

// O(1) static action factory map
INIT_ONCE            g_actionMapOnce = INIT_ONCE_STATIC_INIT;
FlatActionFactoryMap g_actionFactoryMap;

// O(1) generation-stamped duplicate {on} detector (single-threaded inside Reload; re-entrancy guarded)
FlatPtrSet g_entityEventSet;
bool       g_entityEventSetInUse = false;

// Wave 4A: O(1) CreateCompiledForTags caches (protected by SRWLOCK)
SRWLOCK              g_compiledLock = SRWLOCK_INIT;
FlatCompiledTagCache g_compiledTagCache;
FlatEntityTagIndex   g_entityTagIndex;
FlatPtrToIdxMap      g_compiledEventMap;
std::vector<uint32_t> g_compiledMatchedBuf;
uint64_t             g_compiledCachedMapSize = 0;
const uint8_t*       g_compiledCachedInfosBegin = nullptr;
const uint8_t*       g_compiledCachedInfosEnd   = nullptr;

// Wave 5A & 8: Chunked-Ring RAM Cache + Direct OVERLAPPED Win32 .pak Registry
BoundedPakCache                                   g_pakCache;
SRWLOCK                                           g_directPakLock = SRWLOCK_INIT;
std::unordered_map<uintptr_t, DirectPakFile>      g_directPaks;
std::atomic<uint64_t>                             g_nextPakGenId{ 0 };

constexpr uint8_t kNop8[8] = { 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 };

void ReadOptionalConfig(HMODULE selfMod, Config* cfg) {
    if (!selfMod || !cfg) {
        return;
    }
    wchar_t dllPath[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(selfMod, dllPath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return;
    }
    wchar_t* slash = wcsrchr(dllPath, L'\\');
    if (!slash) {
        return;
    }
    *(slash + 1) = L'\0';

    wchar_t iniPath[MAX_PATH]{};
    if (swprintf_s(iniPath, MAX_PATH, L"%lsgoh_fast_load.ini", dllPath) <= 0) {
        return;
    }
    DWORD attrs = GetFileAttributesW(iniPath);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return;
    }

    cfg->enabled          = GetPrivateProfileIntW(L"FastLoad", L"enabled", 1, iniPath) != 0;
    cfg->cacheIe          = GetPrivateProfileIntW(L"FastLoad", L"cache_ie", 1, iniPath) != 0;
    cfg->fastIeEvents     = GetPrivateProfileIntW(L"FastLoad", L"fast_ie_events", 1, iniPath) != 0;
    cfg->fastSdlLexer     = GetPrivateProfileIntW(L"FastLoad", L"fast_sdl_lexer", 1, iniPath) != 0;
    cfg->fastUnicode      = GetPrivateProfileIntW(L"FastLoad", L"fast_unicode_ascii", 1, iniPath) != 0;
    cfg->skipIntro        = GetPrivateProfileIntW(L"FastLoad", L"skip_intro", 1, iniPath) != 0;
    cfg->skipSplashWait   = GetPrivateProfileIntW(L"FastLoad", L"skip_splash_wait", 1, iniPath) != 0;
    cfg->fixModParseSpec  = GetPrivateProfileIntW(L"FastLoad", L"fix_mod_parse_spec", 1, iniPath) != 0;
    cfg->fastActionLookup = GetPrivateProfileIntW(L"FastLoad", L"fast_action_lookup", 1, iniPath) != 0;
    cfg->fastEntityDup    = GetPrivateProfileIntW(L"FastLoad", L"fast_entity_dup_check", 1, iniPath) != 0;
    cfg->fastAllocCounter = GetPrivateProfileIntW(L"FastLoad", L"fast_alloc_counters", 1, iniPath) != 0;
    cfg->fastMacroSub       = GetPrivateProfileIntW(L"FastLoad", L"fast_macro_sub", 1, iniPath) != 0;
    cfg->fastTgaLoad        = GetPrivateProfileIntW(L"FastLoad", L"fast_tga_load", 1, iniPath) != 0;
    cfg->fastCompiledTags   = GetPrivateProfileIntW(L"FastLoad", L"fast_compiled_tags", 1, iniPath) != 0;
    cfg->fastCrc32          = GetPrivateProfileIntW(L"FastLoad", L"fast_crc32", 1, iniPath) != 0;
    cfg->fastPakRead        = GetPrivateProfileIntW(L"FastLoad", L"fast_pak_read", 1, iniPath) != 0;
    const UINT legacyDirect = GetPrivateProfileIntW(L"FastLoad", L"mmap_pak_files", 1, iniPath);
    cfg->directPakIo        = GetPrivateProfileIntW(L"FastLoad", L"direct_pak_io", static_cast<INT>(legacyDirect), iniPath) != 0;
    cfg->verifyPakCrc       = GetPrivateProfileIntW(L"FastLoad", L"verify_pak_crc", 0, iniPath) != 0;
    cfg->fastSaveCompress   = GetPrivateProfileIntW(L"FastLoad", L"fast_save_compress", 1, iniPath) != 0;
    cfg->pakCacheMb         = static_cast<int>(GetPrivateProfileIntW(L"FastLoad", L"pak_cache_mb", static_cast<INT>(-1), iniPath));

    LogMsg("[FastLoad] Config goh_fast_load.ini: enabled=%d cache_ie=%d fast_ie=%d fast_sdl=%d fast_uni=%d skip_intro=%d skip_splash=%d mod_fix=%d fast_act=%d fast_dup=%d fast_alloc=%d fast_macro=%d fast_tga=%d fast_tags=%d fast_crc=%d fast_pak=%d direct_pak=%d pak_crc=%d pak_cache_mb=%d fast_save=%d",
               cfg->enabled, cfg->cacheIe, cfg->fastIeEvents, cfg->fastSdlLexer,
               cfg->fastUnicode, cfg->skipIntro, cfg->skipSplashWait, cfg->fixModParseSpec,
               cfg->fastActionLookup, cfg->fastEntityDup, cfg->fastAllocCounter,
               cfg->fastMacroSub, cfg->fastTgaLoad, cfg->fastCompiledTags, cfg->fastCrc32,
               cfg->fastPakRead, cfg->directPakIo, cfg->verifyPakCrc, cfg->pakCacheMb, cfg->fastSaveCompress);
}

bool VerifyPrologue(const char* name, uintptr_t rva, const uint8_t* sig, size_t len) {
    const uintptr_t addr = g_base + rva;
    if (GohFlSeh_MatchBytes(addr, sig, len) != 0) {
        return true;
    }
    uint8_t actual[16]{};
    if (GohFlSeh_ReadBytes(addr, actual, sizeof(actual)) != 0) {
        LogMsg("[FastLoad] Prologue mismatch for %s at 0x%p (got %02X %02X %02X %02X %02X %02X %02X %02X)",
                   name, reinterpret_cast<void*>(addr),
                   actual[0], actual[1], actual[2], actual[3],
                   actual[4], actual[5], actual[6], actual[7]);
    } else {
        LogMsg("[FastLoad] Prologue unreadable for %s at 0x%p", name, reinterpret_cast<void*>(addr));
    }
    return false;
}

EnginePtrVector* GetGlobalEventsVec() noexcept {
    return reinterpret_cast<EnginePtrVector*>(g_base + offsets::kRvaGlobalIeVecBegin);
}

EnginePtrVector* GetGlobalActionVec() noexcept {
    return reinterpret_cast<EnginePtrVector*>(g_base + offsets::kRvaGlobalActionVecBegin);
}

bool IsInteractionEntityPopulated() {
    if (!g_base) {
        return false;
    }
    uintptr_t vecBegin = 0;
    uintptr_t vecEnd   = 0;
    if (!GohFlSeh_ReadBytes(g_base + offsets::kRvaGlobalIeVecBegin,
                          reinterpret_cast<uint8_t*>(&vecBegin), sizeof(vecBegin))) {
        return false;
    }
    if (!GohFlSeh_ReadBytes(g_base + offsets::kRvaGlobalIeVecEnd,
                          reinterpret_cast<uint8_t*>(&vecEnd), sizeof(vecEnd))) {
        return false;
    }
    return vecBegin != 0 && vecEnd > vecBegin;
}

inline void PushToEngineVec(EnginePtrVector* vec, void* elem, EngineVecGrowPushFn growFn) {
    if (vec->end < vec->cap) {
        *(vec->end) = elem;
        vec->end += 1;
    } else {
        void* val = elem;
        growFn(vec, vec->end, &val);
    }
}

void ClearIeEventIndexLocked() {
    g_customEventMap.Clear();
    g_builtinShadowVec.end = g_builtinShadowVec.begin;
    g_indexedEventCount    = 0;
}

void SyncIeEventIndexLocked(EnginePtrVector* globalVec) {
    const size_t curCount = (globalVec->begin && globalVec->end >= globalVec->begin)
        ? static_cast<size_t>(globalVec->end - globalVec->begin)
        : 0;

    if (curCount == g_indexedEventCount) {
        return;
    }
    if (curCount == 0) {
        ClearIeEventIndexLocked();
        return;
    }

    size_t startIdx = g_indexedEventCount;
    if (curCount < g_indexedEventCount) {
        ClearIeEventIndexLocked();
        startIdx = 0;
    }
    g_customEventMap.EnsureInit(131072);

    for (size_t i = startIdx; i < curCount; ++i) {
        void* evt = globalVec->begin[i];
        if (!evt) {
            continue;
        }
        const uintptr_t vt = *reinterpret_cast<const uintptr_t*>(evt);
        if (vt == g_vtIeEventCustom) {
            const uint64_t hash = *reinterpret_cast<const uint64_t*>(static_cast<const uint8_t*>(evt) + 8);
            g_customEventMap.Insert(hash, evt);
        } else {
            PushToEngineVec(&g_builtinShadowVec, evt, g_fnIeVecGrowPush);
        }
    }
    g_indexedEventCount = curCount;
}

BOOL CALLBACK BuildActionFactoryMapOnce(PINIT_ONCE, PVOID, PVOID*) {
    ActionFactoryNode** headPtr = g_fnActionFactoryHead ? g_fnActionFactoryHead() : nullptr;
    if (headPtr && *headPtr) {
        g_actionFactoryMap.Build(*headPtr);
    }
    return TRUE;
}

inline ActionFactoryEntry* LookupActionFactory(const fastopt::MsvcStdString* name) noexcept {
    InitOnceExecuteOnce(&g_actionMapOnce, BuildActionFactoryMapOnce, nullptr, nullptr);
    return g_actionFactoryMap.Find(name->data(), name->size);
}

// ---------------------------------------------------------------------------
// Fused Zero-Copy eSDLReader::NextToken (0x140680F10)
// ---------------------------------------------------------------------------

void __fastcall FastSdlReaderNextToken(fastopt::SdlReaderState* reader) {
    for (;;) {
        fastopt::SdlParserState* parser = *(reader->stackEnd - 1);
        fastopt::FastSdlNextToken(parser, g_fnStdStringAssign, g_fnSdlPostToken);

        const int32_t tt = parser->tokenType;
        if (tt == 0) {
            if ((reader->stackEnd - reader->stackBegin) > 1) {
                g_fnSdlReaderPopStack(reader);
                continue;
            }
            return;
        }
        if (tt == 3) {
            if (fastopt::UnescapeNeedsWork(parser->tokenText.data(), parser->tokenText.size)) {
                g_origSdlUnescape(&parser->tokenText, false);
            }
            return;
        }
        if (tt == 4) {
            // Shift curDirective -> prevDirective and tokenText -> curDirective without heap churn
            if (reader->curDirective.size > 0) {
                fastopt::AssignEngineString(&reader->prevDirective,
                                            reader->curDirective.data(),
                                            reader->curDirective.size,
                                            g_fnStdStringAssign);
            } else if (reader->prevDirective.size > 0) {
                reader->prevDirective.size = 0;
                reader->prevDirective.data()[0] = '\0';
            }

            const size_t tokLen = parser->tokenText.size;
            if (tokLen > 0) {
                fastopt::AssignEngineString(&reader->curDirective,
                                            parser->tokenText.data(),
                                            tokLen,
                                            g_fnStdStringAssign);
                const bool condActive = (reader->condBegin == reader->condEnd) || (*(reader->condEnd - 1) == 0);
                if (condActive &&
                    std::memchr(reader->curDirective.data(), '#', tokLen) != nullptr) {
                    g_fnSdlReaderHandleDir(reader, 0);
                    continue;
                }
            } else if (reader->curDirective.size > 0) {
                reader->curDirective.size = 0;
                reader->curDirective.data()[0] = '\0';
            }
            return;
        }
        if (tt == 7) {
            if (reader->skipDepth != 0) {
                return;
            }
            auto* dst = reinterpret_cast<uint8_t*>(g_fnSdlTokenPoolGet(g_ptrGlobalSdlTokenPool));
            *reinterpret_cast<int32_t*>(dst + 0x00) = parser->prevTokenType;
            auto* dstStr = reinterpret_cast<fastopt::MsvcStdString*>(dst + 0x08);
            if (dstStr != &parser->prevTokenText) {
                fastopt::AssignEngineString(dstStr,
                                            parser->prevTokenText.data(),
                                            parser->prevTokenText.size,
                                            g_fnStdStringAssign);
            }
            *reinterpret_cast<float*>(dst + 0x28)       = parser->prevFloatVal;
            *reinterpret_cast<uint64_t*>(dst + 0x30)    = parser->prevIntVal;
            *reinterpret_cast<int32_t*>(dst + 0x38)     = parser->prevLineNumber;
            *reinterpret_cast<const char**>(dst + 0x40) = parser->prevCursor;
            if (g_fnSdlReaderHandleParen(reader)) {
                continue;
            }
            return;
        }
        if (tt == 8) {
            if (reader->inMacroFlag != 0) {
                reader->inMacroFlag = 0;
            }
            if (reader->skipDepth == 0) {
                continue;
            }
            return;
        }
        return;
    }
}

// ---------------------------------------------------------------------------
// Hook 1: InteractionEntity RAM Cache (Core::DoneForMod, Done, Reload)
// ---------------------------------------------------------------------------

void __fastcall Hook_CoreDoneForMod() {
    g_inDoneForModDepth.fetch_add(1);
    const bool wasCached = g_ieCached.exchange(false);
    g_pakCache.Clear();
    LogMsg("[FastLoad] Core::DoneForMod -> cache invalidated (wasCached=%d)", wasCached ? 1 : 0);
    g_origCoreDoneForMod();
    g_inDoneForModDepth.fetch_sub(1);
}

void __fastcall Hook_IeDone() {
    const bool shuttingDown = g_shuttingDown.load();
    const bool inModReset   = (g_inDoneForModDepth.load() > 0);
    if (g_cfg.cacheIe && g_cacheEnabled.load() && !shuttingDown && !inModReset && g_ieCached.load() && IsInteractionEntityPopulated()) {
        LogMsg("[FastLoad] InteractionEntity::Done skipped (keeping cached scripts in RAM)");
        return;
    }
    g_ieCached.store(false);
    AcquireSRWLockExclusive(&g_ieIndexLock);
    ClearIeEventIndexLocked();
    ReleaseSRWLockExclusive(&g_ieIndexLock);
    AcquireSRWLockExclusive(&g_compiledLock);
    g_compiledTagCache.Clear();
    g_entityTagIndex.Clear();
    g_compiledCachedMapSize    = 0;
    g_compiledCachedInfosBegin = nullptr;
    g_compiledCachedInfosEnd   = nullptr;
    ReleaseSRWLockExclusive(&g_compiledLock);
    g_origIeDone();
}

void __fastcall Hook_IeReload() {
    const bool shuttingDown = g_shuttingDown.load();
    const bool inModReset   = (g_inDoneForModDepth.load() > 0);
    if (g_cfg.cacheIe && g_cacheEnabled.load() && !shuttingDown && !inModReset && g_ieCached.load() && IsInteractionEntityPopulated()) {
        const uint32_t skips      = g_ieSkipCount.fetch_add(1) + 1;
        const uint64_t estSaved   = g_ieLastLoadMs.load();
        const uint64_t totalSaved = g_ieTotalSavedMs.fetch_add(estSaved) + estSaved;
        LogMsg("[FastLoad] InteractionEntity::Reload skipped (#%u, saved ~%llu ms, total ~%llu ms)",
               skips,
               static_cast<unsigned long long>(estSaved),
               static_cast<unsigned long long>(totalSaved));
        return;
    }

    AcquireSRWLockExclusive(&g_ieIndexLock);
    ClearIeEventIndexLocked();
    g_customEventMap.EnsureInit(131072);
    ReleaseSRWLockExclusive(&g_ieIndexLock);

    const uint64_t h0 = g_evCustomHits;
    const uint64_t m0 = g_evCustomMisses;
    const uint64_t b0 = g_evBuiltinCalls;

    struct ReloadTidGuard {
        ~ReloadTidGuard() { g_ieReloadOwnerTid.store(0, std::memory_order_release); }
    };
    g_ieReloadOwnerTid.store(GetCurrentThreadId(), std::memory_order_release);
    ReloadTidGuard tidGuard;

    const uint64_t t0 = GetTickCount64();
    g_origIeReload();
    const uint64_t elapsed   = GetTickCount64() - t0;
    const bool     populated = IsInteractionEntityPopulated();
    const uint32_t loads     = g_ieLoadCount.fetch_add(1) + 1;
    g_ieLastLoadMs.store(elapsed);
    g_ieCached.store(populated);

    LogMsg("[FastLoad] InteractionEntity::Reload executed (#%u, wall=%llu ms, populated=%d, customHit=%llu, customNew=%llu, builtin=%llu, actFactories=%zu, pakMappedFiles=%llu, pakMappedReads=%llu)",
               loads,
               static_cast<unsigned long long>(elapsed),
               populated ? 1 : 0,
               static_cast<unsigned long long>(g_evCustomHits - h0),
               static_cast<unsigned long long>(g_evCustomMisses - m0),
               static_cast<unsigned long long>(g_evBuiltinCalls - b0),
               g_actionFactoryMap.Count(),
               static_cast<unsigned long long>(g_pakMappedFiles.load(std::memory_order_relaxed)),
               static_cast<unsigned long long>(g_pakMappedReads.load(std::memory_order_relaxed)));
}

// ---------------------------------------------------------------------------
// Hook 2: O(1) InteractionEntity Event Interning (0x140774D00)
// ---------------------------------------------------------------------------

void* __fastcall Hook_IeEventCreate(void* sdlReaderRaw) {
    if (!sdlReaderRaw || g_shuttingDown.load(std::memory_order_relaxed)) {
        return g_origIeEventCreate(sdlReaderRaw);
    }

    auto* reader = reinterpret_cast<fastopt::SdlReaderState*>(sdlReaderRaw);
    const fastopt::MsvcStdString* tokStr = nullptr;

    // Single-pass lex: read next token ONCE instead of CheckTokenType(lex+unget) + ReadString(lex again)
    if (g_origSdlReaderNextTok != nullptr) {
        FastSdlReaderNextToken(reader);
        fastopt::SdlParserState* parser = *(reader->stackEnd - 1);
        if (parser->tokenType == 3) {
            tokStr = &parser->tokenText;
        } else {
            g_fnSdlPrevToken(reader);
        }
    } else if (g_fnSdlCheckTokenType(reader, 3, 0)) {
        tokStr = g_fnSdlReadString(reader);
    }

    if (tokStr != nullptr) {
        uint64_t hash64 = 0;
        const bool isAscii = fastopt::TryHashLowerAsciiMurmur2(tokStr->data(), tokStr->size, &hash64);

        alignas(16) uint8_t tmpEStr[0x60]{};
        bool hasTmpEStr = false;
        if (!isAscii) {
            g_fnEStringFromStdStr(tmpEStr, tokStr);
            hasTmpEStr = true;
            hash64 = *reinterpret_cast<const uint64_t*>(tmpEStr);
        }

        const bool lockFreeOwner = (g_ieReloadOwnerTid.load(std::memory_order_relaxed) == GetCurrentThreadId());
        if (!lockFreeOwner) {
            AcquireSRWLockExclusive(&g_ieIndexLock);
        }
        struct OptSrwGuard {
            bool locked;
            ~OptSrwGuard() {
                if (locked) {
                    ReleaseSRWLockExclusive(&g_ieIndexLock);
                }
            }
        } lockGuard{ !lockFreeOwner };

        EnginePtrVector* globalVec = GetGlobalEventsVec();
        SyncIeEventIndexLocked(globalVec);

        void* existing = g_customEventMap.Find(hash64);
        if (existing != nullptr) {
            if (hasTmpEStr) {
                g_fnEStringDtor(tmpEStr);
            }
            ++g_evCustomHits;
            return existing;
        }

        // Cache miss: allocate and initialize eEventCustom (0x68 bytes) identically to 0x140774D35..0x140779664
        void* evt = g_fnEngineAlloc(0x68);
        if (evt) {
            *reinterpret_cast<uintptr_t*>(evt) = g_vtIeEventBase;
            g_fnEStringDefCtor(static_cast<uint8_t*>(evt) + 8);
            *reinterpret_cast<uintptr_t*>(evt) = g_vtIeEventCustom;

            if (!hasTmpEStr) {
                g_fnEStringFromStdStr(tmpEStr, tokStr);
                hasTmpEStr = true;
            }
            g_fnEStringAssign(static_cast<uint8_t*>(evt) + 8, tmpEStr);
            const uint64_t realHash = *reinterpret_cast<const uint64_t*>(static_cast<const uint8_t*>(evt) + 8);

            PushToEngineVec(globalVec, evt, g_fnIeVecGrowPush);
            g_customEventMap.Insert(realHash, evt);
            ++g_indexedEventCount;
        }

        if (hasTmpEStr) {
            g_fnEStringDtor(tmpEStr);
        }
        ++g_evCustomMisses;
        return evt;
    }

    // Non-custom built-in event (33 types, ~200 unique total):
    // Temporarily swap g_events with compact g_builtinShadowVec so virtual Equals() scans ~200 instead of 36,000+
    ++g_evBuiltinCalls;

    const bool lockFreeOwner = (g_ieReloadOwnerTid.load(std::memory_order_relaxed) == GetCurrentThreadId());
    if (!lockFreeOwner) {
        AcquireSRWLockExclusive(&g_ieIndexLock);
    }
    struct OptSrwGuard {
        bool locked;
        ~OptSrwGuard() {
            if (locked) {
                ReleaseSRWLockExclusive(&g_ieIndexLock);
            }
        }
    } lockGuard{ !lockFreeOwner };

    EnginePtrVector* globalVec = GetGlobalEventsVec();
    SyncIeEventIndexLocked(globalVec);

    const EnginePtrVector savedGlobal = *globalVec;
    const size_t prevBuiltins = (g_builtinShadowVec.begin && g_builtinShadowVec.end >= g_builtinShadowVec.begin)
        ? static_cast<size_t>(g_builtinShadowVec.end - g_builtinShadowVec.begin)
        : 0;

    struct VecRestoreGuard {
        EnginePtrVector* globalVec;
        EnginePtrVector* shadowVec;
        EnginePtrVector  saved;
        bool             restored = false;
        void Restore() {
            if (!restored) {
                *shadowVec = *globalVec;
                *globalVec = saved;
                restored   = true;
            }
        }
        ~VecRestoreGuard() { Restore(); }
    } vecGuard{ globalVec, &g_builtinShadowVec, savedGlobal };

    *globalVec = g_builtinShadowVec;
    void* res = g_origIeEventCreate(sdlReaderRaw);
    vecGuard.Restore();

    const size_t newBuiltins = (g_builtinShadowVec.begin && g_builtinShadowVec.end >= g_builtinShadowVec.begin)
        ? static_cast<size_t>(g_builtinShadowVec.end - g_builtinShadowVec.begin)
        : 0;
    if (newBuiltins > prevBuiltins && res) {
        PushToEngineVec(globalVec, res, g_fnIeVecGrowPush);
        ++g_indexedEventCount;
    }

    return res;
}

// ---------------------------------------------------------------------------
// Hook 3: Compiled SDL Lexer, Fused Reader, Zero-Copy Peek & Unescape
// ---------------------------------------------------------------------------

bool __fastcall Hook_SdlNextToken(fastopt::SdlParserState* parser) {
    return fastopt::FastSdlNextToken(parser, g_fnStdStringAssign, g_fnSdlPostToken);
}

void __fastcall Hook_SdlReaderNextToken(fastopt::SdlReaderState* reader) {
    FastSdlReaderNextToken(reader);
}

bool __fastcall Hook_SdlCheckTokenType(fastopt::SdlReaderState* reader, int32_t tokenType, int32_t kwId) {
    bool match = false;
    if (fastopt::TryPeekSdlTokenType(reader, tokenType, &match)) {
        return match;
    }
    return g_origSdlCheckTokenType(reader, tokenType, kwId);
}

void __fastcall Hook_SdlUnescapeString(fastopt::MsvcStdString* str, bool escape) {
    if (!escape && str && !fastopt::UnescapeNeedsWork(str->data(), str->size)) {
        return;
    }
    g_origSdlUnescape(str, escape);
}

// ---------------------------------------------------------------------------
// Hook 4: O(1) eInteractionAction Factory Lookup (0x140767D10 & 0x140767EC0)
// ---------------------------------------------------------------------------

void* __fastcall Hook_ActionCreateByName(const fastopt::MsvcStdString* name) {
    if (!name || g_shuttingDown.load(std::memory_order_relaxed)) {
        return g_origActionCreateName(name);
    }
    ActionFactoryEntry* factory = LookupActionFactory(name);
    if (!factory) {
        // Let original format and throw/log unknown action error identically
        return g_origActionCreateName(name);
    }
    void* action = factory->createFn();
    if (action) {
        auto* actionName = reinterpret_cast<fastopt::MsvcStdString*>(static_cast<uint8_t*>(action) + 8);
        if (actionName != name) {
            fastopt::AssignEngineString(actionName, name->data(), name->size, g_fnStdStringAssign);
        }
        PushToEngineVec(GetGlobalActionVec(), action, g_fnActionVecGrowPush);
    }
    return action;
}

void __fastcall Hook_ActionLoadChildren(void* parentAction, fastopt::SdlReaderState* reader) {
    if (!parentAction || !reader || g_shuttingDown.load(std::memory_order_relaxed)) {
        g_origActionLoadChild(parentAction, reader);
        return;
    }

    auto* childrenVec = reinterpret_cast<EnginePtrVector*>(static_cast<uint8_t*>(parentAction) + 0x28);

    for (;;) {
        // Consume '{' directly in a single pass; push back and stop if not '{'
        if (g_origSdlReaderNextTok != nullptr) {
            FastSdlReaderNextToken(reader);
            fastopt::SdlParserState* p = *(reader->stackEnd - 1);
            if (p->tokenType != 4) {
                g_fnSdlPrevToken(reader);
                return;
            }
        } else {
            if (!g_fnSdlCheckTokenType(reader, 4, 0)) {
                return;
            }
            g_fnSdlReadOpenBrace(reader);
        }

        const fastopt::MsvcStdString* name = g_fnSdlReadIdent(reader, 1);
        ActionFactoryEntry* factory = LookupActionFactory(name);
        void* action = nullptr;
        if (factory) {
            action = factory->createFn();
            if (action) {
                auto* actionName = reinterpret_cast<fastopt::MsvcStdString*>(static_cast<uint8_t*>(action) + 8);
                if (actionName != name) {
                    fastopt::AssignEngineString(actionName, name->data(), name->size, g_fnStdStringAssign);
                }
                PushToEngineVec(GetGlobalActionVec(), action, g_fnActionVecGrowPush);
            }
        } else {
            // Exact original error path for unknown action
            action = g_origActionCreateName(name);
        }

        if (action) {
            void** vtbl = *reinterpret_cast<void***>(action);
            auto loadFn = reinterpret_cast<ActionLoadFn>(vtbl[5]); // +0x28
            loadFn(action, reader);
        }
        PushToEngineVec(childrenVec, action, g_fnActionChildVecGrow);
        g_fnSdlReadCloseBrace(reader);
    }
}

// ---------------------------------------------------------------------------
// Hook 5: O(1) EntityInfo::Load Duplicate {on} Check (0x14077E570)
// ---------------------------------------------------------------------------

void __fastcall Hook_EntityInfoLoad(void* entityInfo, fastopt::SdlReaderState* reader) {
    if (!entityInfo || !reader || g_shuttingDown.load(std::memory_order_relaxed)) {
        g_origEntityInfoLoad(entityInfo, reader);
        return;
    }

    const fastopt::MsvcStdString* tagStr = g_fnSdlReadString(reader);
    g_fnEntityInfoReadTags(static_cast<uint8_t*>(entityInfo) + 8, tagStr, 0x20);

    auto* handlersVec = reinterpret_cast<EnginePtrVector*>(static_cast<uint8_t*>(entityInfo) + 0x338);

    const bool canUseSet = !g_entityEventSetInUse;
    bool usingSet = false;
    struct SetGuard {
        bool* flag;
        bool  acquired;
        ~SetGuard() {
            if (acquired) {
                *flag = false;
            }
        }
    } setGuard{ &g_entityEventSetInUse, canUseSet };
    if (canUseSet) {
        g_entityEventSetInUse = true;
    }

    for (;;) {
        if (g_origSdlReaderNextTok != nullptr) {
            FastSdlReaderNextToken(reader);
            fastopt::SdlParserState* p = *(reader->stackEnd - 1);
            if (p->tokenType != 4) {
                g_fnSdlPrevToken(reader);
                return;
            }
        } else {
            if (!g_fnSdlCheckTokenType(reader, 4, 0)) {
                return;
            }
            g_fnSdlReadOpenBrace(reader);
        }

        const fastopt::MsvcStdString* blk = g_fnSdlReadIdent(reader, 1);
        const char* blkData = blk->data();
        const size_t blkLen = blk->size;

        if (blkLen == 2 && blkData[0] == 'o' && blkData[1] == 'n') {
            void* evPtr = Hook_IeEventCreate(reader);

            const size_t nHandlers = (handlersVec->begin && handlersVec->end >= handlersVec->begin)
                ? static_cast<size_t>(handlersVec->end - handlersVec->begin)
                : 0;

            bool isDup = false;
            if (canUseSet && nHandlers >= 32) {
                if (!usingSet) {
                    g_entityEventSet.Reset();
                    for (size_t i = 0; i < nHandlers; ++i) {
                        void* h = handlersVec->begin[i];
                        g_entityEventSet.CheckAndInsert(*reinterpret_cast<void**>(static_cast<uint8_t*>(h) + 8));
                    }
                    usingSet = true;
                }
                isDup = g_entityEventSet.CheckAndInsert(evPtr);
            } else {
                for (size_t i = 0; i < nHandlers; ++i) {
                    void* h = handlersVec->begin[i];
                    if (*reinterpret_cast<void**>(static_cast<uint8_t*>(h) + 8) == evPtr) {
                        isDup = true;
                        break;
                    }
                }
            }

            if (isDup) {
                g_fnEngineThrow(g_strEntityInfoCpp, 0x3D, g_strEventAlreadyDef, 0xBAD0001u);
            }

            void* handlerMem = g_fnEngineAlloc(0x50);
            void* handlerObj = handlerMem ? g_fnEventHandlerCtor(handlerMem, evPtr, reader) : nullptr;
            PushToEngineVec(handlersVec, handlerObj, g_fnEventHandlerVecGrow);
        } else if (blkLen == 17 && std::memcmp(blkData, "inflammation_time", 17) == 0) {
            g_fnEntityInfoTrySpecial(entityInfo, reader);
        } else {
            const char* errMsg = g_ptrUnexpectedTokenMsg ? *g_ptrUnexpectedTokenMsg : "Unexpected token";
            g_fnEngineThrow(g_strEntityInfoCpp, 0x42, errMsg, 0xBAD0001u);
        }

        g_fnSdlReadCloseBrace(reader);
    }
}

// ---------------------------------------------------------------------------
// Hook 6: Lock-Free ASCII Fast-Path for Unicode Case Folding & Path Normalize
// ---------------------------------------------------------------------------

size_t __fastcall Hook_UnicodeToLowerBuf(const char* src, size_t srcLen, char* dst, size_t dstCap) {
    if (src && dst && fastopt::FastToLowerAsciiCopy(src, srcLen, dst, dstCap)) {
        return srcLen;
    }
    return g_origUnicodeToLowerBuf(src, srcLen, dst, dstCap);
}

size_t __fastcall Hook_UnicodeToUpperBuf(const char* src, size_t srcLen, char* dst, size_t dstCap) {
    if (src && dst && fastopt::FastToUpperAsciiCopy(src, srcLen, dst, dstCap)) {
        return srcLen;
    }
    return g_origUnicodeToUpperBuf(src, srcLen, dst, dstCap);
}

void __fastcall Hook_UnicodeToLowerStr(fastopt::MsvcStdString* str) {
    if (str && fastopt::FastToLowerAsciiInPlace(str->data(), str->size)) {
        return;
    }
    g_origUnicodeToLowerStr(str);
}

void __fastcall Hook_UnicodeToUpperStr(fastopt::MsvcStdString* str) {
    if (str && fastopt::FastToUpperAsciiInPlace(str->data(), str->size)) {
        return;
    }
    g_origUnicodeToUpperStr(str);
}

void __fastcall Hook_PathNormalize(fastopt::MsvcStdString* path) {
    if (path && fastopt::FastNormalizePathAsciiInPlace(path->data(), path->size)) {
        return;
    }
    g_origPathNormalize(path);
}

void __fastcall Hook_EStringToLower(void* unused, void* eStrInner) {
    if (eStrInner) {
        auto* str = reinterpret_cast<fastopt::MsvcStdString*>(static_cast<uint8_t*>(eStrInner) + 8);
        if (fastopt::FastToLowerAsciiInPlace(str->data(), str->size)) {
            return;
        }
    }
    g_origEStringToLower(unused, eStrInner);
}

// ---------------------------------------------------------------------------
// Hook 9: O(N) Macro Parameter Substitution (0x14067D620)
// ---------------------------------------------------------------------------

struct EngineMapRbNode {
    const EngineMapRbNode* left;
    const EngineMapRbNode* parent;
    const EngineMapRbNode* right;
    uint8_t                color;
    uint8_t                isnil;
    uint8_t                pad1A[6];
    fastopt::MsvcStdString key;
    fastopt::MsvcStdString val;
};
static_assert(offsetof(EngineMapRbNode, isnil) == 0x19, "RbNode isnil offset");
static_assert(offsetof(EngineMapRbNode, key) == 0x20, "RbNode key offset");
static_assert(offsetof(EngineMapRbNode, val) == 0x40, "RbNode val offset");

void __fastcall Hook_SdlSubstituteMacroParams(void* parserRaw, const void* argMapRaw) {
    if (!parserRaw || !argMapRaw || g_shuttingDown.load(std::memory_order_relaxed)) {
        g_origSdlSubMacroParams(parserRaw, argMapRaw);
        return;
    }

    auto* parserBytes = static_cast<uint8_t*>(parserRaw);
    auto* body = reinterpret_cast<fastopt::MsvcStdString*>(parserBytes + 0x98);
    const auto* head = *reinterpret_cast<const EngineMapRbNode* const*>(argMapRaw);
    const auto* minNode = head ? head->left : nullptr;

    if (!head || head == minNode || body->size == 0 ||
        std::memchr(body->data(), '%', body->size) == nullptr) {
        *reinterpret_cast<const char**>(parserBytes + 0x40) = body->data();
        return;
    }

    // Collect parameters in exact reverse std::map order (matching 0x14067D63C..0x14067D6BF)
    fastopt::MacroParamKV stackParams[32]{};
    std::vector<fastopt::MacroParamKV> heapParams;
    size_t paramCount = 0;

    const EngineMapRbNode* node = head;
    for (;;) {
        if (node->isnil != 0) {
            node = node->right;
        } else if (node->left->isnil == 0) {
            node = node->left;
            while (node->right->isnil == 0) {
                node = node->right;
            }
        } else {
            const EngineMapRbNode* p = node->parent;
            while (p->isnil == 0 && node == p->left) {
                node = p;
                p = p->parent;
            }
            if (node->isnil == 0) {
                node = p;
            }
        }
        if (!node || node->isnil != 0) {
            break;
        }
        fastopt::MacroParamKV kv{ node->key.data(), node->key.size, node->val.data(), node->val.size };
        if (paramCount < 32) {
            stackParams[paramCount++] = kv;
        } else {
            if (heapParams.empty()) {
                heapParams.assign(stackParams, stackParams + 32);
            }
            heapParams.push_back(kv);
            ++paramCount;
        }
        if (node == minNode) {
            break;
        }
    }

    const fastopt::MacroParamKV* params = heapParams.empty() ? stackParams : heapParams.data();
    thread_local fastopt::MacroSubScratch tlScratch;
    char* outPtr = nullptr;
    size_t outLen = 0;
    if (fastopt::FastSubstituteMacroParams(body->data(), body->size, params, paramCount, &outPtr, &outLen, &tlScratch)) {
        fastopt::AssignEngineString(body, outPtr, outLen, g_fnStdStringAssign);
    }
    *reinterpret_cast<const char**>(parserBytes + 0x40) = body->data();
}

// ---------------------------------------------------------------------------
// Hook 10: Bulk Fast TGA Bitmap Loader (0x140148660)
// ---------------------------------------------------------------------------

void __fastcall Hook_TgaLoad(uint8_t* tga, void* surface, const int32_t* rect) {
    if (!tga || !surface || !rect || g_shuttingDown.load(std::memory_order_relaxed)) {
        g_origTgaLoad(tga, surface, rect);
        return;
    }

    const uint8_t  colorMapType = tga[0x41];
    const uint8_t  imageType    = tga[0x42];
    const uint16_t width        = *reinterpret_cast<const uint16_t*>(tga + 0x4C);
    const uint16_t height       = *reinterpret_cast<const uint16_t*>(tga + 0x4E);
    const uint8_t  bpp          = tga[0x50];
    const uint8_t  flags        = tga[0x51];
    const uint8_t  topDown      = tga[0x5A];
    const uint8_t  interleave   = tga[0x5B];
    uint8_t*       stream       = *reinterpret_cast<uint8_t**>(tga + 0x08);

    const bool supportedType = (imageType == 2 || imageType == 3 || imageType == 10 || imageType == 11);
    const bool supportedBpp  = (bpp == 32 || bpp == 24 || bpp == 8);
    if (!stream || colorMapType != 0 || interleave != 0 || !supportedType || !supportedBpp || width == 0 || height == 0) {
        g_origTgaLoad(tga, surface, rect);
        return;
    }

    alignas(16) uint8_t lockBuf[0x40]{};
    g_fnSurfaceLock(lockBuf, surface, 1);

    uint8_t* pixels = *reinterpret_cast<uint8_t**>(lockBuf + 0x08);
    const int32_t dstBpp = *reinterpret_cast<const int32_t*>(lockBuf + 0x18);
    const int32_t pitch  = *reinterpret_cast<const int32_t*>(lockBuf + 0x1C);
    if (!pixels || dstBpp != 4) {
        g_fnSurfaceUnlock(lockBuf);
        g_origTgaLoad(tga, surface, rect);
        return;
    }

    tga[0x51] = static_cast<uint8_t>(flags & 0xFDu);
    const bool isRle = (flags & 1u) != 0;
    const uint8_t initAlpha = tga[0x57];
    const size_t srcPxBytes = static_cast<size_t>(bpp / 8u);

    auto* cs = *reinterpret_cast<CRITICAL_SECTION**>(stream + 0x40);
    if (cs) {
        EnterCriticalSection(cs);
    }
    struct CsGuard {
        CRITICAL_SECTION* cs;
        ~CsGuard() {
            if (cs) {
                LeaveCriticalSection(cs);
            }
        }
    } csGuard{ cs };

    auto readExact = [&](size_t n) -> const uint8_t* {
        uint8_t* cur = *reinterpret_cast<uint8_t**>(stream + 0x30);
        uint8_t* end = *reinterpret_cast<uint8_t**>(stream + 0x10);
        if (cur + n >= end) {
            using RefillFn = void(__fastcall*)(void*);
            auto refill = reinterpret_cast<RefillFn>((*reinterpret_cast<void***>(stream))[4]);
            refill(stream);
            cur = *reinterpret_cast<uint8_t**>(stream + 0x30);
        }
        *reinterpret_cast<uint8_t**>(stream + 0x30) = cur + n;
        return cur;
    };

    const int32_t rectX = rect[0];
    const int32_t rectY = rect[1];
    uint8_t orAlpha = (tga[0x38] != 0) ? 1u : 0u;
    uint32_t lastPx = *reinterpret_cast<const uint32_t*>(tga + 0x54);

    if (!isRle) {
        for (uint32_t row = 0; row < height; ++row) {
            const uint32_t dstY = topDown ? row : (static_cast<uint32_t>(height) - 1u - row);
            uint8_t* dst = pixels + static_cast<ptrdiff_t>(rectY + static_cast<int32_t>(dstY)) * pitch
                                  + static_cast<ptrdiff_t>(rectX) * 4;
            uint32_t remPx = width;
            while (remPx > 0) {
                uint8_t* cur = *reinterpret_cast<uint8_t**>(stream + 0x30);
                uint8_t* end = *reinterpret_cast<uint8_t**>(stream + 0x10);
                const size_t availBytes = (end > cur + 1) ? static_cast<size_t>(end - cur - 1) : 0;
                uint32_t chunkPx = static_cast<uint32_t>(availBytes / srcPxBytes);
                if (chunkPx > remPx) {
                    chunkPx = remPx;
                }
                const uint8_t* src = nullptr;
                if (chunkPx > 0) {
                    src = cur;
                    *reinterpret_cast<uint8_t**>(stream + 0x30) = cur + static_cast<size_t>(chunkPx) * srcPxBytes;
                } else {
                    chunkPx = 1;
                    src = readExact(srcPxBytes);
                }

                if (bpp == 32) {
                    const size_t bytes = static_cast<size_t>(chunkPx) * 4u;
                    std::memcpy(dst, src, bytes);
                    if (orAlpha == 0) {
                        for (uint32_t i = 0; i < chunkPx; ++i) {
                            orAlpha |= dst[i * 4u + 3u];
                        }
                    }
                    dst += bytes;
                } else if (bpp == 24) {
                    orAlpha |= initAlpha;
                    for (uint32_t i = 0; i < chunkPx; ++i) {
                        dst[0] = src[0];
                        dst[1] = src[1];
                        dst[2] = src[2];
                        dst[3] = initAlpha;
                        src += 3;
                        dst += 4;
                    }
                } else {
                    orAlpha |= initAlpha;
                    for (uint32_t i = 0; i < chunkPx; ++i) {
                        const uint8_t v = src[i];
                        dst[0] = v;
                        dst[1] = v;
                        dst[2] = v;
                        dst[3] = initAlpha;
                        dst += 4;
                    }
                }
                remPx -= chunkPx;
            }
        }
    } else {
        // RLE TGA (flags & 1): packets can span scanlines per TGA spec
        uint32_t row = 0;
        uint32_t col = 0;
        uint8_t* dstRow = pixels + static_cast<ptrdiff_t>(rectY + static_cast<int32_t>(topDown ? 0u : (height - 1u))) * pitch
                                 + static_cast<ptrdiff_t>(rectX) * 4;
        uint32_t rleRemain = *reinterpret_cast<const uint32_t*>(tga + 0x5C);
        bool     rleRepeat = (flags & 4u) != 0;

        auto writeOnePixel = [&](uint32_t bgra) {
            *reinterpret_cast<uint32_t*>(dstRow + static_cast<size_t>(col) * 4u) = bgra;
            orAlpha |= static_cast<uint8_t>(bgra >> 24);
            ++col;
            if (col == width) {
                col = 0;
                ++row;
                if (row < height) {
                    const uint32_t dstY = topDown ? row : (static_cast<uint32_t>(height) - 1u - row);
                    dstRow = pixels + static_cast<ptrdiff_t>(rectY + static_cast<int32_t>(dstY)) * pitch
                                    + static_cast<ptrdiff_t>(rectX) * 4;
                }
            }
        };

        auto readPixelBgra = [&]() -> uint32_t {
            const uint8_t* s = readExact(srcPxBytes);
            if (bpp == 32) {
                uint32_t v = 0;
                std::memcpy(&v, s, 4);
                return v;
            }
            if (bpp == 24) {
                return static_cast<uint32_t>(s[0]) |
                       (static_cast<uint32_t>(s[1]) << 8) |
                       (static_cast<uint32_t>(s[2]) << 16) |
                       (static_cast<uint32_t>(initAlpha) << 24);
            }
            const uint32_t g = s[0];
            return g | (g << 8) | (g << 16) | (static_cast<uint32_t>(initAlpha) << 24);
        };

        // Drain any leftover count from struct (normally 0)
        while (row < height && rleRemain > 0) {
            if (!rleRepeat) {
                lastPx = readPixelBgra();
            }
            writeOnePixel(lastPx);
            --rleRemain;
        }

        while (row < height) {
            const uint8_t hdr = *readExact(1);
            uint32_t cnt = static_cast<uint32_t>(hdr & 0x7Fu) + 1u;
            if (hdr & 0x80u) {
                rleRepeat = true;
                lastPx = readPixelBgra();
                orAlpha |= static_cast<uint8_t>(lastPx >> 24);
                while (cnt > 0 && row < height) {
                    const uint32_t lineRoom = width - col;
                    const uint32_t n = (cnt < lineRoom) ? cnt : lineRoom;
                    auto* dst32 = reinterpret_cast<uint32_t*>(dstRow + static_cast<size_t>(col) * 4u);
                    for (uint32_t i = 0; i < n; ++i) {
                        dst32[i] = lastPx;
                    }
                    col += n;
                    cnt -= n;
                    if (col == width) {
                        col = 0;
                        ++row;
                        if (row < height) {
                            const uint32_t dstY = topDown ? row : (static_cast<uint32_t>(height) - 1u - row);
                            dstRow = pixels + static_cast<ptrdiff_t>(rectY + static_cast<int32_t>(dstY)) * pitch
                                            + static_cast<ptrdiff_t>(rectX) * 4;
                        }
                    }
                }
            } else {
                rleRepeat = false;
                while (cnt > 0 && row < height) {
                    const uint32_t lineRoom = width - col;
                    uint8_t* cur = *reinterpret_cast<uint8_t**>(stream + 0x30);
                    uint8_t* end = *reinterpret_cast<uint8_t**>(stream + 0x10);
                    const size_t availBytes = (end > cur + 1) ? static_cast<size_t>(end - cur - 1) : 0;
                    uint32_t n = static_cast<uint32_t>(availBytes / srcPxBytes);
                    if (n > cnt) n = cnt;
                    if (n > lineRoom) n = lineRoom;
                    if (n > 0) {
                        const uint8_t* src = cur;
                        *reinterpret_cast<uint8_t**>(stream + 0x30) = cur + static_cast<size_t>(n) * srcPxBytes;
                        uint8_t* dst = dstRow + static_cast<size_t>(col) * 4u;
                        if (bpp == 32) {
                            std::memcpy(dst, src, static_cast<size_t>(n) * 4u);
                            if (orAlpha == 0) {
                                for (uint32_t i = 0; i < n; ++i) {
                                    orAlpha |= dst[i * 4u + 3u];
                                }
                            }
                            std::memcpy(&lastPx, dst + static_cast<size_t>(n - 1u) * 4u, 4);
                        } else if (bpp == 24) {
                            orAlpha |= initAlpha;
                            for (uint32_t i = 0; i < n; ++i) {
                                dst[0] = src[0];
                                dst[1] = src[1];
                                dst[2] = src[2];
                                dst[3] = initAlpha;
                                src += 3;
                                dst += 4;
                            }
                            std::memcpy(&lastPx, dst - 4, 4);
                        } else {
                            orAlpha |= initAlpha;
                            for (uint32_t i = 0; i < n; ++i) {
                                const uint8_t v = src[i];
                                dst[0] = v;
                                dst[1] = v;
                                dst[2] = v;
                                dst[3] = initAlpha;
                                dst += 4;
                            }
                            std::memcpy(&lastPx, dst - 4, 4);
                        }
                        col += n;
                        cnt -= n;
                        if (col == width) {
                            col = 0;
                            ++row;
                            if (row < height) {
                                const uint32_t dstY = topDown ? row : (static_cast<uint32_t>(height) - 1u - row);
                                dstRow = pixels + static_cast<ptrdiff_t>(rectY + static_cast<int32_t>(dstY)) * pitch
                                                + static_cast<ptrdiff_t>(rectX) * 4;
                            }
                        }
                    } else {
                        lastPx = readPixelBgra();
                        writeOnePixel(lastPx);
                        --cnt;
                    }
                }
            }
            rleRemain = cnt;
        }
        *reinterpret_cast<uint32_t*>(tga + 0x5C) = rleRemain;
        tga[0x51] = static_cast<uint8_t>((tga[0x51] & ~4u) | (rleRepeat ? 4u : 0u));
    }

    if (orAlpha != 0) {
        tga[0x38] = 1;
    }
    g_fnSurfaceUnlock(lockBuf);
}

// ---------------------------------------------------------------------------
// Hook 11: O(1) eInteractionEntity::CreateCompiledForTags (0x14077D6A0)
// ---------------------------------------------------------------------------

void* __fastcall Hook_CreateCompiledForTags(const void* inTagsRaw) {
    if (!inTagsRaw || g_shuttingDown.load(std::memory_order_relaxed)) {
        return g_origCreateCompiledForTags(inTagsRaw);
    }

    const uint8_t* genericTag  = reinterpret_cast<const uint8_t*>(g_base + offsets::kRvaGenericTag);
    const uint64_t genericHash = *reinterpret_cast<const uint64_t*>(genericTag);
    if (genericHash == 0) {
        // Let the engine execute its one-time MSVC magic-static initialization of s_genericTag ("generic")
        return g_origCreateCompiledForTags(inTagsRaw);
    }

    const auto* inBytes  = static_cast<const uint8_t*>(inTagsRaw);
    const uint8_t* inBeg = *reinterpret_cast<const uint8_t* const*>(inBytes + 0x318);
    const uint8_t* inEnd = *reinterpret_cast<const uint8_t* const*>(inBytes + 0x320);
    const size_t inCount = (inBeg && inEnd >= inBeg) ? static_cast<size_t>(inEnd - inBeg) / kTagStride : 0;

    bool hasGeneric = false;
    for (size_t i = 0; i < inCount; ++i) {
        if (*reinterpret_cast<const uint64_t*>(inBeg + i * kTagStride) == genericHash) {
            hasGeneric = true;
            break;
        }
    }
    const uint8_t* extraTag = hasGeneric ? nullptr : genericTag;
    const uint64_t seqHash  = HashTagSequence(inBeg, inCount, extraTag);

    auto* compiledMap = reinterpret_cast<CompiledMapHeader*>(g_base + offsets::kRvaCompiledMapHead);
    auto* infosVec    = reinterpret_cast<const EntityInfoVec*>(g_base + offsets::kRvaEntityInfosBegin);

    // Fast path: shared-lock O(1) lookup with zero allocations, zero eTagSet copy, zero O(N^2) scans!
    AcquireSRWLockShared(&g_compiledLock);
    if (compiledMap->size != 0 &&
        compiledMap->size == g_compiledCachedMapSize &&
        infosVec->begin == g_compiledCachedInfosBegin &&
        infosVec->end == g_compiledCachedInfosEnd) {
        CompiledMapNode* hit = g_compiledTagCache.Find(seqHash, inBeg, inCount, extraTag);
        if (hit) {
            ReleaseSRWLockShared(&g_compiledLock);
            g_compiledTagHits.fetch_add(1, std::memory_order_relaxed);
            return hit->val;
        }
    }
    ReleaseSRWLockShared(&g_compiledLock);

    // Slow path (exclusive lock): sync cache/inverted-index, check/insert into engine RB-tree, compile in O(N)
    AcquireSRWLockExclusive(&g_compiledLock);
    struct ExclGuard {
        ~ExclGuard() { ReleaseSRWLockExclusive(&g_compiledLock); }
    } exclGuard;

    if (compiledMap->size == 0 ||
        infosVec->begin != g_compiledCachedInfosBegin ||
        infosVec->end != g_compiledCachedInfosEnd) {
        g_compiledTagCache.Clear();
        g_entityTagIndex.EnsureBuilt(infosVec->begin, infosVec->end);
        g_compiledCachedInfosBegin = infosVec->begin;
        g_compiledCachedInfosEnd   = infosVec->end;
    } else if (compiledMap->size == g_compiledCachedMapSize) {
        if (CompiledMapNode* hit = g_compiledTagCache.Find(seqHash, inBeg, inCount, extraTag)) {
            g_compiledTagHits.fetch_add(1, std::memory_order_relaxed);
            return hit->val;
        }
    }

    // Build localTags = copy(inTags) + optional "generic" (exact match to 0x77D6E0..0x77D78B)
    alignas(16) uint8_t localTags[0x330]{};
    g_fnTagSetCopyCtor(localTags, inTagsRaw);
    struct LocalTagsGuard {
        uint8_t* ptr;
        ~LocalTagsGuard() { g_fnTagSetDtor(ptr); }
    } localGuard{ localTags };

    if (!hasGeneric) {
        uint8_t*& ltEnd = *reinterpret_cast<uint8_t**>(localTags + 0x320);
        uint8_t*  ltCap = *reinterpret_cast<uint8_t**>(localTags + 0x328);
        if (ltEnd != ltCap) {
            g_fnTagCopyCtor(ltEnd, genericTag);
            ltEnd += kTagStride;
        } else {
            g_fnTagVecEmplaceGrow(localTags + 0x310, ltEnd, genericTag);
        }
    }

    // Walk engine std::map<eTagSet, eCompiledInteraction> RB-tree (exact match to 0x77D7CE..0x77D845)
    CompiledMapNode* head       = compiledMap->head;
    CompiledMapNode* lowerBound = head;
    CompiledMapNode* parent     = head->parent;
    int32_t          insertDir  = 0;

    if (parent->isnil == 0) {
        CompiledMapNode* cur = parent;
        for (;;) {
            parent = cur;
            const bool less = g_fnTagVecLess(cur->key + 0x310, localTags + 0x310);
            if (less) {
                cur = cur->right;
            } else {
                lowerBound = cur;
                cur = cur->left;
            }
            insertDir = less ? 0 : 1;
            if (cur->isnil != 0) {
                break;
            }
        }
    }

    if (lowerBound->isnil == 0 && !g_fnTagVecLess(localTags + 0x310, lowerBound->key + 0x310)) {
        // Already exists in engine RB-tree! Cache and return IMMEDIATELY (skips engine's buggy 540M hit scan!)
        g_compiledTagCache.Insert(seqHash, lowerBound);
        g_compiledCachedMapSize = compiledMap->size;
        g_compiledTagHits.fetch_add(1, std::memory_order_relaxed);
        return lowerBound->val;
    }

    // True cache miss: allocate 0x480 RB-tree node identically to 0x77D869..0x77D8C8
    auto* newNode = static_cast<CompiledMapNode*>(g_fnEngineAlloc(sizeof(CompiledMapNode)));
    g_fnTagSetCopyCtor(newNode->key, localTags);
    std::memset(newNode->val, 0, sizeof(newNode->val));
    g_fnCompiledCtor(newNode->val);
    newNode->left   = head;
    newNode->parent = head;
    newNode->right  = head;
    newNode->color  = 0;
    newNode->isnil  = 0;

    CompiledMapInsertLoc loc{ parent, insertDir, 0 };
    auto* insertedNode = static_cast<CompiledMapNode*>(g_fnCompiledMapInsert(compiledMap, &loc, newNode));
    uint8_t* compiled  = insertedNode->val;

    // Fast Loop 1: CSR inverted tag index query (O(|queryTags| + matches), sorted ascending!)
    const uint8_t* qBeg = *reinterpret_cast<const uint8_t* const*>(localTags + 0x318);
    const uint8_t* qEnd = *reinterpret_cast<const uint8_t* const*>(localTags + 0x320);
    const size_t qCount = (qBeg && qEnd >= qBeg) ? static_cast<size_t>(qEnd - qBeg) / kTagStride : 0;

    uint64_t qHashesStack[64]{};
    std::vector<uint64_t> qHashesHeap;
    uint64_t* qHashes = qHashesStack;
    if (qCount > 64) {
        qHashesHeap.resize(qCount);
        qHashes = qHashesHeap.data();
    }
    for (size_t i = 0; i < qCount; ++i) {
        qHashes[i] = *reinterpret_cast<const uint64_t*>(qBeg + i * kTagStride);
    }

    g_entityTagIndex.Query(qHashes, qCount, &g_compiledMatchedBuf);
    const size_t numMatched = g_compiledMatchedBuf.size();

    if (numMatched > 0) {
        // Fast Loop 2: O(1) unique event collection via generation-stamped FlatPtrToIdxMap
        g_compiledEventMap.Reset();
        auto* eventsVec = reinterpret_cast<EnginePtrVector*>(compiled);
        uint32_t nextEvIdx = 0;

        for (size_t row = 0; row < numMatched; ++row) {
            const uint8_t* info = infosVec->begin + static_cast<size_t>(g_compiledMatchedBuf[row]) * kEntityInfoStride;
            const auto* handlers = reinterpret_cast<const EnginePtrVector*>(info + 0x338);
            for (void** hp = handlers->begin; hp != handlers->end; ++hp) {
                void* h     = *hp;
                void* evPtr = *reinterpret_cast<void**>(static_cast<uint8_t*>(h) + 8);
                if (g_compiledEventMap.InsertIfAbsent(evPtr, nextEvIdx)) {
                    PushToEngineVec(eventsVec, evPtr, g_fnCompiledEventsGrow);
                    ++nextEvIdx;
                }
            }
        }

        const size_t numEvents = (eventsVec->begin && eventsVec->end >= eventsVec->begin)
            ? static_cast<size_t>(eventsVec->end - eventsVec->begin)
            : 0;

        if (numEvents > 0) {
            // Fast Loop 3: allocate 2D matrix, zero-init, fill in SINGLE O(totalHandlers) pass!
            void* nullPtr     = nullptr;
            uint64_t sentinel = *reinterpret_cast<const uint64_t*>(g_base + offsets::kRvaMatrixInitSentinel);
            g_fnCompiledMatrixResize(compiled + 0x18,
                                     static_cast<int32_t>(numEvents),
                                     static_cast<int32_t>(numMatched),
                                     0, &nullPtr, &sentinel);

            void** matData       = *reinterpret_cast<void***>(compiled + 0x18);
            const int32_t stride = *reinterpret_cast<const int32_t*>(compiled + 0x28);
            if (matData && stride > 0) {
                std::memset(matData, 0, numMatched * static_cast<size_t>(stride) * sizeof(void*));
                for (size_t row = 0; row < numMatched; ++row) {
                    const uint8_t* info = infosVec->begin + static_cast<size_t>(g_compiledMatchedBuf[row]) * kEntityInfoStride;
                    void** rowPtr = matData + row * static_cast<size_t>(stride);
                    const auto* handlers = reinterpret_cast<const EnginePtrVector*>(info + 0x338);
                    for (void** hp = handlers->begin; hp != handlers->end; ++hp) {
                        void* h     = *hp;
                        void* evPtr = *reinterpret_cast<void**>(static_cast<uint8_t*>(h) + 8);
                        const uint32_t col = g_compiledEventMap.Find(evPtr);
                        if (col < static_cast<uint32_t>(stride) && rowPtr[col] == nullptr) {
                            rowPtr[col] = h;
                        }
                    }
                    if ((info[4] & 1u) != 0) {
                        *reinterpret_cast<uint32_t*>(compiled + 0x128) = *reinterpret_cast<const uint32_t*>(info);
                    }
                }
            }

            // Finalizer loop: register each unique event into eCompiledInteraction dispatch tables
            for (size_t j = 0; j < numEvents; ++j) {
                g_fnCompiledRegisterEvent(compiled, static_cast<int32_t>(j), eventsVec->begin[j]);
            }
        }
    }

    g_compiledTagCache.Insert(seqHash, insertedNode);
    g_compiledCachedMapSize = compiledMap->size;
    g_compiledTagMisses.fetch_add(1, std::memory_order_relaxed);
    return compiled;
}

// ---------------------------------------------------------------------------
// Hook 12: Hardware SIMD IEEE 802.3 CRC32 via libdeflate (0x1404191F0)
// ---------------------------------------------------------------------------

uint32_t __fastcall Hook_Crc32(uint32_t initCrc, const uint8_t* buf, uint32_t len) {
    if (!buf || len == 0) {
        return initCrc;
    }
    return libdeflate_crc32(initCrc, buf, static_cast<size_t>(len));
}

// ---------------------------------------------------------------------------
// Hook 13: Direct OVERLAPPED Win32 + Single-Shot libdeflate .pak Reader
//          + Zero-VirtualFree Chunked-Ring RAM Cache (0x407770/0x407CA0/0x422C60/0x422C40)
// ---------------------------------------------------------------------------

void CloseAllDirectPaksLocked() {
    for (auto& kv : g_directPaks) {
        if (kv.second.hFile != INVALID_HANDLE_VALUE) {
            CloseHandle(kv.second.hFile);
        }
    }
    g_directPaks.clear();
}

bool DirectReadAt(HANDLE hFile, uint64_t offset, void* dst, uint32_t wantBytes,
                  PakThreadScratch* tl, uint32_t* outGot) noexcept {
    if (!tl->hEvent) {
        tl->hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!tl->hEvent) {
            return false;
        }
    }
    ResetEvent(tl->hEvent);
    OVERLAPPED ov{};
    ov.Offset     = static_cast<DWORD>(offset & 0xFFFFFFFFULL);
    ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
    ov.hEvent     = tl->hEvent;

    DWORD got = 0;
    BOOL ok = ReadFile(hFile, dst, wantBytes, &got, &ov);
    if (!ok) {
        if (GetLastError() != ERROR_IO_PENDING) {
            return false;
        }
        if (!GetOverlappedResult(hFile, &ov, &got, TRUE)) {
            if (GetLastError() != ERROR_HANDLE_EOF) {
                return false;
            }
        }
    }
    *outGot = got;
    return true;
}

void* __fastcall Hook_ZOpen64(void* opaque, const wchar_t* path, int mode) {
    void* stream = g_origZOpen64(opaque, path, mode);
    if (!stream || !path || !g_cfg.directPakIo || g_shuttingDown.load(std::memory_order_relaxed)) {
        return stream;
    }
    // Only open direct handle for read-only opens ((mode & 3) == 1 -> L"rb")
    if ((mode & 3) != 1) {
        return stream;
    }

    HANDLE hFile = CreateFileW(path, GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return stream;
    }
    LARGE_INTEGER fsz{};
    if (!GetFileSizeEx(hFile, &fsz) || fsz.QuadPart <= 64) {
        CloseHandle(hFile);
        return stream;
    }

    DirectPakFile dp{};
    dp.hFile    = hFile;
    dp.fileSize = static_cast<uint64_t>(fsz.QuadPart);
    dp.genId    = g_nextPakGenId.fetch_add(1, std::memory_order_relaxed) + 1;

    AcquireSRWLockExclusive(&g_directPakLock);
    g_directPaks[reinterpret_cast<uintptr_t>(stream)] = dp;
    ReleaseSRWLockExclusive(&g_directPakLock);
    g_pakMappedFiles.fetch_add(1, std::memory_order_relaxed);
    return stream;
}

int __fastcall Hook_ZClose(void* opaque, void* stream) {
    if (stream) {
        HANDLE toClose = INVALID_HANDLE_VALUE;
        AcquireSRWLockExclusive(&g_directPakLock);
        auto it = g_directPaks.find(reinterpret_cast<uintptr_t>(stream));
        if (it != g_directPaks.end()) {
            toClose = it->second.hFile;
            g_directPaks.erase(it);
        }
        ReleaseSRWLockExclusive(&g_directPakLock);
        if (toClose != INVALID_HANDLE_VALUE) {
            CloseHandle(toClose);
        }
    }
    return g_origZClose(opaque, stream);
}

void MaybeLogPakStats(uint64_t totalFastReads) {
    if (totalFastReads > 0 && (totalFastReads % 10000ULL) == 0ULL) {
        LogMsg("[FastLoad] PakStats: deflate=%llu (%llu MiB) stored=%llu direct=%llu cacheHit=%llu (%llu MiB) fallback=%llu",
               static_cast<unsigned long long>(g_pakDeflateCount.load(std::memory_order_relaxed)),
               static_cast<unsigned long long>(g_pakDecompBytes.load(std::memory_order_relaxed) / (1024ULL * 1024ULL)),
               static_cast<unsigned long long>(g_pakStoredCount.load(std::memory_order_relaxed)),
               static_cast<unsigned long long>(g_pakMappedReads.load(std::memory_order_relaxed)),
               static_cast<unsigned long long>(g_pakCacheHits.load(std::memory_order_relaxed)),
               static_cast<unsigned long long>(g_pakCacheHitBytes.load(std::memory_order_relaxed) / (1024ULL * 1024ULL)),
               static_cast<unsigned long long>(g_pakFallbackCount.load(std::memory_order_relaxed)));
    }
}

bool TryReadDirectByCdOffset(void* unzRaw, uint64_t entryCdOffset, void* dstBuf, uint32_t expectedSize) {
    if (!unzRaw || !dstBuf || expectedSize == 0 || !g_cfg.directPakIo) {
        return false;
    }
    auto* u = static_cast<uint8_t*>(unzRaw);
    if (*reinterpret_cast<void**>(u + 0x110) != nullptr) {
        return false;
    }
    void* filestream = *reinterpret_cast<void**>(u + 0x60);
    if (!filestream) {
        return false;
    }
    const uint64_t byteBeforeZip = *reinterpret_cast<const uint64_t*>(u + 0x78);

    AcquireSRWLockShared(&g_directPakLock);
    const auto it = g_directPaks.find(reinterpret_cast<uintptr_t>(filestream));
    if (it == g_directPaks.end() || it->second.hFile == INVALID_HANDLE_VALUE) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }
    const DirectPakFile dp = it->second;

    // 1. Check RAM cache IMMEDIATELY using (pakGenId, entryCdOffset, expectedSize) -> ZERO syscalls on cache hit!
    const PakCacheKey cacheKey{ dp.genId, entryCdOffset, expectedSize };
    if (g_pakCache.TryCopyOut(cacheKey, dstBuf, expectedSize)) {
        ReleaseSRWLockShared(&g_directPakLock);
        g_pakCacheHits.fetch_add(1, std::memory_order_relaxed);
        g_pakCacheHitBytes.fetch_add(expectedSize, std::memory_order_relaxed);
        return true;
    }

    // 2. Cache miss: read Central Directory header (46 + 256 bytes) in ONE OVERLAPPED ReadFile (replaces unzSetOffset 14x fread!)
    if (byteBeforeZip > dp.fileSize || entryCdOffset > (dp.fileSize - byteBeforeZip)) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }
    const uint64_t cdPos = byteBeforeZip + entryCdOffset;
    if ((dp.fileSize - cdPos) < 46ULL) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }

    thread_local PakThreadScratch tl;
    uint8_t cdBuf[512]{};
    const uint32_t cdWant = static_cast<uint32_t>(
        (dp.fileSize - cdPos) < sizeof(cdBuf) ? (dp.fileSize - cdPos) : sizeof(cdBuf));
    uint32_t cdGot = 0;
    if (!DirectReadAt(dp.hFile, cdPos, cdBuf, cdWant, &tl, &cdGot) || cdGot < 46u) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }

    uint32_t sig = 0;
    uint16_t flags = 0, method = 0, fnameLen = 0, extraLen = 0;
    uint32_t crc = 0, comp32 = 0, uncomp32 = 0, lfh32 = 0;
    std::memcpy(&sig,      cdBuf + 0,  4);
    std::memcpy(&flags,    cdBuf + 8,  2);
    std::memcpy(&method,   cdBuf + 10, 2);
    std::memcpy(&crc,      cdBuf + 16, 4);
    std::memcpy(&comp32,   cdBuf + 20, 4);
    std::memcpy(&uncomp32, cdBuf + 24, 4);
    std::memcpy(&fnameLen, cdBuf + 28, 2);
    std::memcpy(&extraLen, cdBuf + 30, 2);
    std::memcpy(&lfh32,    cdBuf + 42, 4);

    if (sig != 0x02014B50u || (flags & 1u) != 0u || (method != 0u && method != 8u)) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }

    uint64_t compSize    = comp32;
    uint64_t uncompSize  = uncomp32;
    uint64_t localHdrOff = lfh32;

    if (uncomp32 == 0xFFFFFFFFu || comp32 == 0xFFFFFFFFu || lfh32 == 0xFFFFFFFFu) {
        const size_t extraStart = 46u + static_cast<size_t>(fnameLen);
        const size_t extraEnd   = extraStart + static_cast<size_t>(extraLen);
        const uint8_t* ep = nullptr;
        std::vector<uint8_t> bigExtra;
        if (extraEnd <= cdGot) {
            ep = cdBuf + extraStart;
        } else {
            if (cdPos + extraEnd > dp.fileSize) {
                ReleaseSRWLockShared(&g_directPakLock);
                return false;
            }
            bigExtra.resize(extraLen);
            uint32_t eg = 0;
            if (!DirectReadAt(dp.hFile, cdPos + extraStart, bigExtra.data(), extraLen, &tl, &eg) || eg < extraLen) {
                ReleaseSRWLockShared(&g_directPakLock);
                return false;
            }
            ep = bigExtra.data();
        }
        const uint8_t* eEnd = ep + extraLen;
        bool foundZ64 = false;
        while (ep + 4 <= eEnd) {
            uint16_t hid = 0, sz = 0;
            std::memcpy(&hid, ep, 2);
            std::memcpy(&sz,  ep + 2, 2);
            ep += 4;
            if (ep + sz > eEnd) {
                ReleaseSRWLockShared(&g_directPakLock);
                return false;
            }
            if (hid == 0x0001u) {
                const uint8_t* p = ep;
                const uint8_t* zEnd = ep + sz;
                if (uncomp32 == 0xFFFFFFFFu) {
                    if (p + 8 > zEnd) { ReleaseSRWLockShared(&g_directPakLock); return false; }
                    std::memcpy(&uncompSize, p, 8); p += 8;
                }
                if (comp32 == 0xFFFFFFFFu) {
                    if (p + 8 > zEnd) { ReleaseSRWLockShared(&g_directPakLock); return false; }
                    std::memcpy(&compSize, p, 8); p += 8;
                }
                if (lfh32 == 0xFFFFFFFFu) {
                    if (p + 8 > zEnd) { ReleaseSRWLockShared(&g_directPakLock); return false; }
                    std::memcpy(&localHdrOff, p, 8); p += 8;
                }
                foundZ64 = true;
                break;
            }
            ep += sz;
        }
        if (!foundZ64) {
            ReleaseSRWLockShared(&g_directPakLock);
            return false;
        }
    }

    if (uncompSize != static_cast<uint64_t>(expectedSize) ||
        (method == 0u && compSize != uncompSize) ||
        compSize == 0 || compSize > 256ULL * 1024ULL * 1024ULL ||
        localHdrOff > dp.fileSize || byteBeforeZip > (dp.fileSize - localHdrOff)) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }

    // 3. Single OVERLAPPED ReadFile of LFH + compressed payload straight into L2-hot tl.compBuf!
    const uint64_t lfhOff = byteBeforeZip + localHdrOff;
    constexpr size_t kHeaderSlack = 256u;
    const uint64_t avail = dp.fileSize - lfhOff;
    if (avail < 30ULL + compSize) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }
    const size_t wantRead = static_cast<size_t>(
        (30ULL + kHeaderSlack + compSize) < avail ? (30ULL + kHeaderSlack + compSize) : avail);
    if (tl.compBuf.size() < wantRead) {
        tl.compBuf.resize(wantRead);
    }

    uint32_t got = 0;
    if (!DirectReadAt(dp.hFile, lfhOff, tl.compBuf.data(), static_cast<uint32_t>(wantRead), &tl, &got) || got < 30u) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }

    uint32_t lfhSig = 0;
    uint16_t lfhFlags = 0, lfhMethod = 0, lfhFnameLen = 0, lfhExtraLen = 0;
    std::memcpy(&lfhSig,      tl.compBuf.data() + 0,  4);
    std::memcpy(&lfhFlags,    tl.compBuf.data() + 6,  2);
    std::memcpy(&lfhMethod,   tl.compBuf.data() + 8,  2);
    std::memcpy(&lfhFnameLen, tl.compBuf.data() + 26, 2);
    std::memcpy(&lfhExtraLen, tl.compBuf.data() + 28, 2);

    if (lfhSig != 0x04034B50u || (lfhFlags & 1u) != 0u || lfhMethod != method) {
        ReleaseSRWLockShared(&g_directPakLock);
        return false;
    }

    const size_t dataOff   = 30u + static_cast<size_t>(lfhFnameLen) + static_cast<size_t>(lfhExtraLen);
    const size_t needTotal = dataOff + static_cast<size_t>(compSize);
    if (static_cast<size_t>(got) < needTotal) {
        if (tl.compBuf.size() < needTotal) {
            tl.compBuf.resize(needTotal);
        }
        const uint32_t rem = static_cast<uint32_t>(needTotal - static_cast<size_t>(got));
        uint32_t got2 = 0;
        if (!DirectReadAt(dp.hFile, lfhOff + got, tl.compBuf.data() + got, rem, &tl, &got2) || got2 < rem) {
            ReleaseSRWLockShared(&g_directPakLock);
            return false;
        }
    }

    // Done with file handle — release shared lock BEFORE CPU decompression!
    ReleaseSRWLockShared(&g_directPakLock);

    const uint8_t* payload = tl.compBuf.data() + dataOff;
    if (method == 0u) {
        std::memcpy(dstBuf, payload, expectedSize);
        if (g_cfg.verifyPakCrc && libdeflate_crc32(0, dstBuf, expectedSize) != crc) {
            return false;
        }
        g_pakStoredCount.fetch_add(1, std::memory_order_relaxed);
    } else {
        if (!tl.decomp) {
            tl.decomp = libdeflate_alloc_decompressor();
            if (!tl.decomp) {
                return false;
            }
        }
        size_t actualOut = 0;
        const enum libdeflate_result r = libdeflate_deflate_decompress(
            tl.decomp, payload, static_cast<size_t>(compSize),
            dstBuf, static_cast<size_t>(expectedSize), &actualOut);
        if (r != LIBDEFLATE_SUCCESS || actualOut != static_cast<size_t>(expectedSize)) {
            return false;
        }
        if (g_cfg.verifyPakCrc && libdeflate_crc32(0, dstBuf, expectedSize) != crc) {
            return false;
        }
        g_pakDeflateCount.fetch_add(1, std::memory_order_relaxed);
        g_pakDecompBytes.fetch_add(expectedSize, std::memory_order_relaxed);
    }

    const uint64_t n = g_pakMappedReads.fetch_add(1, std::memory_order_relaxed) + 1;
    g_pakCache.Insert(cacheKey, dstBuf, expectedSize);
    MaybeLogPakStats(n);
    return true;
}

bool FastReadCurrentZipEntry(void* unzRaw, void* dstBuf, uint32_t expectedSize) {
    if (!unzRaw || !dstBuf || expectedSize == 0) {
        return false;
    }
    auto* u = static_cast<uint8_t*>(unzRaw);
    if (*reinterpret_cast<void**>(u + 0x110) != nullptr) {
        return false;
    }
    if (*reinterpret_cast<const uint64_t*>(u + 0x90) == 0) {
        return false;
    }

    const uint32_t method        = *reinterpret_cast<const uint32_t*>(u + 0xBC);
    const uint32_t expectedCrc   = *reinterpret_cast<const uint32_t*>(u + 0xC4);
    const uint64_t compSize      = *reinterpret_cast<const uint64_t*>(u + 0xC8);
    const uint64_t uncompSize    = *reinterpret_cast<const uint64_t*>(u + 0xD0);
    const uint64_t byteBeforeZip = *reinterpret_cast<const uint64_t*>(u + 0x78);
    const uint64_t offsetCurFile = *reinterpret_cast<const uint64_t*>(u + 0x108);
    void*          filestream    = *reinterpret_cast<void**>(u + 0x60);
    void*          opaque        = *reinterpret_cast<void**>(u + 0x38);
    auto           zread         = *reinterpret_cast<ZReadFn*>(u + 0x08);

    if (!filestream || !zread) {
        return false;
    }
    if (method != 0u && method != 8u) {
        return false;
    }
    if (uncompSize != static_cast<uint64_t>(expectedSize)) {
        return false;
    }
    if (method == 0u && compSize != uncompSize) {
        return false;
    }
    if (compSize == 0 || compSize > 256ULL * 1024ULL * 1024ULL) {
        return false;
    }

    const uint64_t lfhOff = byteBeforeZip + offsetCurFile;
    thread_local PakThreadScratch tl;

    // Try direct OVERLAPPED handle + cache first
    uint64_t pakGenId = 0;
    HANDLE   hDirect  = INVALID_HANDLE_VALUE;
    uint64_t fileSize = 0;
    if (g_cfg.directPakIo) {
        AcquireSRWLockShared(&g_directPakLock);
        const auto it = g_directPaks.find(reinterpret_cast<uintptr_t>(filestream));
        if (it != g_directPaks.end() && it->second.hFile != INVALID_HANDLE_VALUE) {
            pakGenId = it->second.genId;
            hDirect  = it->second.hFile;
            fileSize = it->second.fileSize;
            const PakCacheKey cacheKey{ pakGenId, lfhOff | (1ULL << 63), expectedSize };
            if (g_pakCache.TryCopyOut(cacheKey, dstBuf, expectedSize)) {
                ReleaseSRWLockShared(&g_directPakLock);
                g_pakCacheHits.fetch_add(1, std::memory_order_relaxed);
                g_pakCacheHitBytes.fetch_add(expectedSize, std::memory_order_relaxed);
                return true;
            }
            constexpr size_t kHeaderSlack = 256u;
            const uint64_t avail = (lfhOff < fileSize) ? (fileSize - lfhOff) : 0;
            if (avail >= 30ULL + compSize) {
                const size_t wantRead = static_cast<size_t>(
                    (30ULL + kHeaderSlack + compSize) < avail ? (30ULL + kHeaderSlack + compSize) : avail);
                if (tl.compBuf.size() < wantRead) {
                    tl.compBuf.resize(wantRead);
                }
                uint32_t got = 0;
                const bool rOk = DirectReadAt(hDirect, lfhOff, tl.compBuf.data(), static_cast<uint32_t>(wantRead), &tl, &got) && got >= 30u;
                if (rOk) {
                    uint32_t magic = 0;
                    uint16_t flags = 0, lfhMethod = 0, fnameLen = 0, extraLen = 0;
                    std::memcpy(&magic,     tl.compBuf.data() + 0,  4);
                    std::memcpy(&flags,     tl.compBuf.data() + 6,  2);
                    std::memcpy(&lfhMethod, tl.compBuf.data() + 8,  2);
                    std::memcpy(&fnameLen,  tl.compBuf.data() + 26, 2);
                    std::memcpy(&extraLen,  tl.compBuf.data() + 28, 2);
                    const size_t dataOff   = 30u + static_cast<size_t>(fnameLen) + static_cast<size_t>(extraLen);
                    const size_t needTotal = dataOff + static_cast<size_t>(compSize);
                    bool haveAll = (magic == 0x04034B50u && (flags & 1u) == 0u && static_cast<uint32_t>(lfhMethod) == method);
                    if (haveAll && static_cast<size_t>(got) < needTotal) {
                        if (tl.compBuf.size() < needTotal) {
                            tl.compBuf.resize(needTotal);
                        }
                        const uint32_t rem = static_cast<uint32_t>(needTotal - static_cast<size_t>(got));
                        uint32_t got2 = 0;
                        haveAll = DirectReadAt(hDirect, lfhOff + got, tl.compBuf.data() + got, rem, &tl, &got2) && got2 >= rem;
                    }
                    ReleaseSRWLockShared(&g_directPakLock);
                    if (haveAll) {
                        const uint8_t* payload = tl.compBuf.data() + dataOff;
                        if (method == 0u) {
                            std::memcpy(dstBuf, payload, expectedSize);
                            if (g_cfg.verifyPakCrc && libdeflate_crc32(0, dstBuf, expectedSize) != expectedCrc) {
                                return false;
                            }
                            g_pakStoredCount.fetch_add(1, std::memory_order_relaxed);
                        } else {
                            if (!tl.decomp) {
                                tl.decomp = libdeflate_alloc_decompressor();
                                if (!tl.decomp) return false;
                            }
                            size_t actualOut = 0;
                            const enum libdeflate_result r = libdeflate_deflate_decompress(
                                tl.decomp, payload, static_cast<size_t>(compSize),
                                dstBuf, static_cast<size_t>(expectedSize), &actualOut);
                            if (r != LIBDEFLATE_SUCCESS || actualOut != static_cast<size_t>(expectedSize)) {
                                return false;
                            }
                            if (g_cfg.verifyPakCrc && libdeflate_crc32(0, dstBuf, expectedSize) != expectedCrc) {
                                return false;
                            }
                            g_pakDeflateCount.fetch_add(1, std::memory_order_relaxed);
                            g_pakDecompBytes.fetch_add(expectedSize, std::memory_order_relaxed);
                        }
                        const uint64_t n = g_pakMappedReads.fetch_add(1, std::memory_order_relaxed) + 1;
                        g_pakCache.Insert(cacheKey, dstBuf, expectedSize);
                        MaybeLogPakStats(n);
                        return true;
                    }
                    return false;
                }
            }
        }
        ReleaseSRWLockShared(&g_directPakLock);
    }

    // Fallback: single-shot FILE* seek + read + libdeflate
    if (g_fnZSeek64(u, filestream, lfhOff, 0) != 0) {
        return false;
    }

    constexpr size_t kHeaderSlack = 256u;
    const size_t wantRead = 30u + kHeaderSlack + static_cast<size_t>(compSize);
    if (tl.compBuf.size() < wantRead) {
        tl.compBuf.resize(wantRead);
    }

    uint32_t got = zread(opaque, filestream, tl.compBuf.data(), static_cast<uint32_t>(wantRead));
    if (got < 30u) {
        return false;
    }

    uint32_t magic = 0;
    uint16_t flags = 0, lfhMethod = 0, fnameLen = 0, extraLen = 0;
    std::memcpy(&magic,     tl.compBuf.data() + 0,  4);
    std::memcpy(&flags,     tl.compBuf.data() + 6,  2);
    std::memcpy(&lfhMethod, tl.compBuf.data() + 8,  2);
    std::memcpy(&fnameLen,  tl.compBuf.data() + 26, 2);
    std::memcpy(&extraLen,  tl.compBuf.data() + 28, 2);

    if (magic != 0x04034B50u || (flags & 1u) != 0u || static_cast<uint32_t>(lfhMethod) != method) {
        return false;
    }

    const size_t dataOff   = 30u + static_cast<size_t>(fnameLen) + static_cast<size_t>(extraLen);
    const size_t needTotal = dataOff + static_cast<size_t>(compSize);
    if (static_cast<size_t>(got) < needTotal) {
        if (tl.compBuf.size() < needTotal) {
            tl.compBuf.resize(needTotal);
        }
        const uint32_t rem = static_cast<uint32_t>(needTotal - static_cast<size_t>(got));
        const uint32_t got2 = zread(opaque, filestream, tl.compBuf.data() + got, rem);
        if (got2 != rem) {
            return false;
        }
    }

    const uint8_t* payload = tl.compBuf.data() + dataOff;
    if (method == 0u) {
        std::memcpy(dstBuf, payload, expectedSize);
        if (g_cfg.verifyPakCrc && libdeflate_crc32(0, dstBuf, expectedSize) != expectedCrc) {
            return false;
        }
        g_pakStoredCount.fetch_add(1, std::memory_order_relaxed);
    } else {
        if (!tl.decomp) {
            tl.decomp = libdeflate_alloc_decompressor();
            if (!tl.decomp) {
                return false;
            }
        }
        size_t actualOut = 0;
        const enum libdeflate_result r = libdeflate_deflate_decompress(
            tl.decomp, payload, static_cast<size_t>(compSize),
            dstBuf, static_cast<size_t>(expectedSize), &actualOut);
        if (r != LIBDEFLATE_SUCCESS || actualOut != static_cast<size_t>(expectedSize)) {
            return false;
        }
        if (g_cfg.verifyPakCrc && libdeflate_crc32(0, dstBuf, expectedSize) != expectedCrc) {
            return false;
        }
        g_pakDeflateCount.fetch_add(1, std::memory_order_relaxed);
        g_pakDecompBytes.fetch_add(expectedSize, std::memory_order_relaxed);
    }
    return true;
}

bool __fastcall Hook_PakReadEntry(void* archive, const void* entry, void* dstBuf, uint32_t expectedSize) {
    if (!archive || !entry || !dstBuf || expectedSize == 0 || g_shuttingDown.load(std::memory_order_relaxed)) {
        return g_origPakReadEntry(archive, entry, dstBuf, expectedSize);
    }
    auto getUnz = reinterpret_cast<PakGetUnzFileFn>((*reinterpret_cast<void***>(archive))[2]);
    void* unz = getUnz(archive);
    if (unz) {
        const uint64_t entryOff = *reinterpret_cast<const uint64_t*>(static_cast<const uint8_t*>(entry) + 0x28);
        // Cache-before-seek + Direct OVERLAPPED ReadFile path (zero unzSetOffset, zero FILE* locks, zero mmap faults!)
        if (TryReadDirectByCdOffset(unz, entryOff, dstBuf, expectedSize)) {
            return true;
        }
        if (g_fnUnzGetOffset(unz) != entryOff) {
            g_fnUnzSetOffset(unz, entryOff);
        }
        unz = getUnz(archive);
        if (FastReadCurrentZipEntry(unz, dstBuf, expectedSize)) {
            return true;
        }
    }
    g_pakFallbackCount.fetch_add(1, std::memory_order_relaxed);
    return g_origPakReadEntry(archive, entry, dstBuf, expectedSize);
}

bool __fastcall Hook_PakReadCurrentEntry(void* archive, void* dstBuf, uint32_t expectedSize) {
    if (!archive || !dstBuf || expectedSize == 0 || g_shuttingDown.load(std::memory_order_relaxed)) {
        return g_origPakReadCurrentEntry(archive, dstBuf, expectedSize);
    }
    auto getUnz = reinterpret_cast<PakGetUnzFileFn>((*reinterpret_cast<void***>(archive))[2]);
    void* unz = getUnz(archive);
    if (unz && FastReadCurrentZipEntry(unz, dstBuf, expectedSize)) {
        return true;
    }
    g_pakFallbackCount.fetch_add(1, std::memory_order_relaxed);
    return g_origPakReadCurrentEntry(archive, dstBuf, expectedSize);
}

// ---------------------------------------------------------------------------
// Hook 14: Fast Save Compression (zlib deflateInit2_ level -> Z_BEST_SPEED)
// ---------------------------------------------------------------------------

int __fastcall Hook_DeflateInit2(void* strm, int level, int method, int windowBits,
                                 int memLevel, int strategy, const char* version, int streamSize) {
    if (g_cfg.fastSaveCompress && !g_shuttingDown.load(std::memory_order_relaxed)) {
        if (level == -1 || level > 1) {
            level = 1; // Z_BEST_SPEED: 100% standard RFC-1951/1952 DEFLATE, ~8-10x faster campaign saves
            g_deflateFastCount.fetch_add(1, std::memory_order_relaxed);
        }
    }
    return g_origDeflateInit2(strm, level, method, windowBits, memLevel, strategy, version, streamSize);
}

// ---------------------------------------------------------------------------
// Hook 7: Startup Intro Video Skip
// ---------------------------------------------------------------------------

void __fastcall Hook_IntroVideoInitList(void* self) {
    g_origIntroVideoInit(self);
    if (g_cfg.skipIntro && self) {
        GohFlSeh_WriteInt32(reinterpret_cast<uintptr_t>(self) + 0x158, 1000000);
        const uint32_t n = g_introSkips.fetch_add(1) + 1;
        LogMsg("[FastLoad] IntroVideo skipped (#%u)", n);
    }
}

// ---------------------------------------------------------------------------
// Hook 8: GEM2 1.0.6.9 Mod::ParseSpec Stack-Init Fix
// ---------------------------------------------------------------------------

void* __fastcall Hook_ModParseSpec(void* outPair, const void* inStr) {
    if (outPair) {
        GohFlSeh_WriteInt32(reinterpret_cast<uintptr_t>(outPair) + 0x20, 0);
        g_modParseSpecCalls.fetch_add(1, std::memory_order_relaxed);
    }
    return g_origModParseSpec(outPair, inStr);
}

// ---------------------------------------------------------------------------
// Hook Installation & Worker
// ---------------------------------------------------------------------------

bool InstallHook(const char* name, uintptr_t rva, void* detour, void** orig) {
    void* target = reinterpret_cast<void*>(g_base + rva);
    MH_STATUS st = MH_CreateHook(target, detour, orig);
    if (st != MH_OK) {
        LogMsg("[FastLoad] MH_CreateHook failed for %s (0x%p): status=%d",
                   name, target, static_cast<int>(st));
        return false;
    }
    LogMsg("[FastLoad] MH_CreateHook ok: %s -> 0x%p", name, target);
    return true;
}

bool PatchAllocCounters(bool apply) {
    struct Target {
        const char*    name;
        uintptr_t      rva;
        const uint8_t* sig;
    };
    const Target targets[4] = {
        { "op_new",     offsets::kRvaOpNew,    offsets::kSigOpNew },
        { "op_del",     offsets::kRvaOpDel,    offsets::kSigOpDel },
        { "op_new_arr", offsets::kRvaOpNewArr, offsets::kSigOpNewArr },
        { "op_del_arr", offsets::kRvaOpDelArr, offsets::kSigOpDelArr },
    };

    if (apply) {
        for (const auto& t : targets) {
            if (!VerifyPrologue(t.name, t.rva, t.sig, 16)) {
                return false;
            }
        }
        int patched = 0;
        for (const auto& t : targets) {
            if (GohFlSeh_PatchBytes(g_base + t.rva + 3, t.sig + 3, kNop8, 8)) {
                ++patched;
            }
        }
        return patched == 4;
    }

    for (const auto& t : targets) {
        GohFlSeh_PatchBytes(g_base + t.rva + 3, kNop8, t.sig + 3, 8);
    }
    return true;
}

bool InstallCore(uintptr_t moduleBase, HMODULE selfModule, const HostOptions& opts) {
    g_base       = moduleBase ? moduleBase : reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    g_selfModule = selfModule;
    g_logFn      = opts.logFn;
    g_ownMinHook = opts.useOwnMinHookLifecycle;

    LogMsg("[FastLoad] Module base=0x%p (expected=0x%p)",
           reinterpret_cast<void*>(g_base),
           reinterpret_cast<void*>(offsets::kExpectedImageBase));

    g_cfg = Config{};
    ReadOptionalConfig(g_selfModule, &g_cfg);
    g_cacheEnabled.store(g_cfg.cacheIe);
    if (!g_cfg.enabled) {
        LogMsg("[FastLoad] Disabled via goh_fast_load.ini -> passive mode");
        return false;
    }

    // Core version gate: verify base 3 prologues first
    const bool coreOk =
        VerifyPrologue("Core::DoneForMod", offsets::kRvaCoreDoneForMod,
                       offsets::kSigCoreDoneForMod, sizeof(offsets::kSigCoreDoneForMod)) &&
        VerifyPrologue("InteractionEntity::Done", offsets::kRvaIeDone,
                       offsets::kSigIeDone, sizeof(offsets::kSigIeDone)) &&
        VerifyPrologue("InteractionEntity::Reload", offsets::kRvaIeReload,
                       offsets::kSigIeReload, sizeof(offsets::kSigIeReload));

    if (!coreOk) {
        LogMsg("[FastLoad] Game version mismatch detected: hooks skipped, running in safe passive mode");
        return false;
    }

    // Resolve internal engine helper pointers
    g_fnStdStringAssign      = reinterpret_cast<fastopt::EngineStringAssignFn>(g_base + offsets::kRvaStdStringAssign);
    g_fnSdlPostToken         = reinterpret_cast<fastopt::EnginePostTokenFn>(g_base + offsets::kRvaSdlPostToken);
    g_fnEngineAlloc          = reinterpret_cast<EngineAllocFn>(g_base + offsets::kRvaEngineAlloc);
    g_fnSdlCheckTokenType    = reinterpret_cast<SdlCheckTokenTypeFn>(g_base + offsets::kRvaSdlCheckTokenType);
    g_fnSdlReadString        = reinterpret_cast<SdlReadStringFn>(g_base + offsets::kRvaSdlReadString);
    g_fnSdlReadIdent         = reinterpret_cast<SdlReadIdentFn>(g_base + offsets::kRvaSdlReadIdent);
    g_fnSdlReadOpenBrace     = reinterpret_cast<SdlReadBraceFn>(g_base + offsets::kRvaSdlReadOpenBrace);
    g_fnSdlReadCloseBrace    = reinterpret_cast<SdlReadBraceFn>(g_base + offsets::kRvaSdlReadCloseBrace);
    g_fnSdlPrevToken         = reinterpret_cast<SdlPrevTokenFn>(g_base + offsets::kRvaSdlPrevToken);
    g_fnSdlTokenPoolGet      = reinterpret_cast<SdlTokenPoolGetFn>(g_base + offsets::kRvaSdlTokenPoolGet);
    g_ptrGlobalSdlTokenPool  = reinterpret_cast<void*>(g_base + offsets::kRvaGlobalSdlTokenPool);
    g_fnSdlReaderHandleParen = reinterpret_cast<SdlReaderHandleParenFn>(g_base + offsets::kRvaSdlReaderHandleParen);
    g_fnSdlReaderHandleDir   = reinterpret_cast<SdlReaderHandleDirFn>(g_base + offsets::kRvaSdlReaderHandleDirective);
    g_fnSdlReaderPopStack    = reinterpret_cast<SdlReaderPopStackFn>(g_base + offsets::kRvaSdlReaderPopStack);
    g_fnEStringDefCtor       = reinterpret_cast<EStringDefaultCtorFn>(g_base + offsets::kRvaEStringDefaultCtor);
    g_fnEStringFromStdStr    = reinterpret_cast<EStringCtorFromStdStrFn>(g_base + offsets::kRvaEStringCtorFromStdStr);
    g_fnEStringAssign        = reinterpret_cast<EStringAssignFn>(g_base + offsets::kRvaEStringAssign);
    g_fnEStringDtor          = reinterpret_cast<EStringDtorFn>(g_base + offsets::kRvaEStringDtor);
    g_fnIeVecGrowPush        = reinterpret_cast<EngineVecGrowPushFn>(g_base + offsets::kRvaIeVecGrowPush);
    g_fnActionFactoryHead    = reinterpret_cast<ActionFactoryHeadFn>(g_base + offsets::kRvaActionFactoryListHead);
    g_fnActionVecGrowPush    = reinterpret_cast<EngineVecGrowPushFn>(g_base + offsets::kRvaActionVecGrowPush);
    g_fnActionChildVecGrow   = reinterpret_cast<EngineVecGrowPushFn>(g_base + offsets::kRvaActionChildVecGrowPush);
    g_fnEntityInfoReadTags   = reinterpret_cast<EntityInfoReadTagsFn>(g_base + offsets::kRvaEntityInfoReadTags);
    g_fnEntityInfoTrySpecial = reinterpret_cast<EntityInfoTrySpecialFn>(g_base + offsets::kRvaEntityInfoTrySpecial);
    g_fnEventHandlerCtor     = reinterpret_cast<EventHandlerCtorFn>(g_base + offsets::kRvaEventHandlerCtor);
    g_fnEventHandlerVecGrow  = reinterpret_cast<EngineVecGrowPushFn>(g_base + offsets::kRvaEventHandlerVecGrow);
    g_fnEngineThrow          = reinterpret_cast<EngineThrowFn>(g_base + offsets::kRvaEngineThrow);
    g_strEventAlreadyDef     = reinterpret_cast<const char*>(g_base + offsets::kRvaStrEventAlreadyDef);
    g_strEntityInfoCpp       = reinterpret_cast<const char*>(g_base + offsets::kRvaStrEntityInfoCpp);
    g_ptrUnexpectedTokenMsg  = reinterpret_cast<const char**>(g_base + offsets::kRvaPtrUnexpectedTokenMsg);
    g_vtIeEventBase          = g_base + offsets::kRvaVtableIeEventBase;
    g_vtIeEventCustom        = g_base + offsets::kRvaVtableIeEventCustom;
    g_fnSurfaceLock           = reinterpret_cast<SurfaceLockFn>(g_base + offsets::kRvaSurfaceLock);
    g_fnSurfaceUnlock         = reinterpret_cast<SurfaceUnlockFn>(g_base + offsets::kRvaSurfaceUnlock);
    g_fnTagSetCopyCtor        = reinterpret_cast<TagSetCopyCtorFn>(g_base + offsets::kRvaTagSetCopyCtor);
    g_fnTagSetDtor            = reinterpret_cast<TagSetDtorFn>(g_base + offsets::kRvaTagSetDtor);
    g_fnTagCopyCtor           = reinterpret_cast<TagCopyCtorFn>(g_base + offsets::kRvaTagCopyCtor);
    g_fnTagVecEmplaceGrow     = reinterpret_cast<TagVecEmplaceGrowFn>(g_base + offsets::kRvaTagVecEmplaceGrow);
    g_fnTagVecLess            = reinterpret_cast<TagVecLessFn>(g_base + offsets::kRvaTagVecLess);
    g_fnCompiledCtor          = reinterpret_cast<CompiledCtorFn>(g_base + offsets::kRvaCompiledCtor);
    g_fnCompiledMapInsert     = reinterpret_cast<CompiledMapInsertFn>(g_base + offsets::kRvaCompiledMapInsert);
    g_fnCompiledEventsGrow    = reinterpret_cast<EngineVecGrowPushFn>(g_base + offsets::kRvaCompiledEventsGrow);
    g_fnCompiledMatrixResize  = reinterpret_cast<CompiledMatrixResizeFn>(g_base + offsets::kRvaCompiledMatrixResize);
    g_fnCompiledRegisterEvent = reinterpret_cast<CompiledRegisterEventFn>(g_base + offsets::kRvaCompiledRegisterEvent);
    g_fnZSeek64               = reinterpret_cast<ZSeek64Fn>(g_base + offsets::kRvaZSeek64);
    g_fnUnzGetOffset          = reinterpret_cast<UnzGetOffsetFn>(g_base + offsets::kRvaUnzGetOffset);
    g_fnUnzSetOffset          = reinterpret_cast<UnzSetOffsetFn>(g_base + offsets::kRvaUnzSetOffset);

    // Configure bounded .pak RAM cache safely based on installed physical memory
    if (g_cfg.fastPakRead) {
        size_t cacheMb = 0;
        if (g_cfg.pakCacheMb >= 0) {
            cacheMb = static_cast<size_t>(g_cfg.pakCacheMb);
            if (cacheMb > 8192u) {
                cacheMb = 8192u;
            }
        } else {
            MEMORYSTATUSEX ms{};
            ms.dwLength = sizeof(ms);
            if (GlobalMemoryStatusEx(&ms)) {
                const uint64_t totalGb = ms.ullTotalPhys / (1024ULL * 1024ULL * 1024ULL);
                if (totalGb >= 48ULL) {
                    cacheMb = 6144u;
                } else if (totalGb >= 28ULL) {
                    cacheMb = 3072u;
                } else if (totalGb >= 14ULL) {
                    cacheMb = 1024u;
                } else if (totalGb >= 7ULL) {
                    cacheMb = 256u;
                }
            }
        }
        g_pakCache.Configure(cacheMb * 1024ULL * 1024ULL);
        LogMsg("[FastLoad] Chunked-Ring .pak RAM cache configured: %zu MiB (64 MiB slabs, maxEntry=32 MiB)", cacheMb);
    }

    // Optional 1-byte patch: skip Core::Init artificial 5.0s Sleep(20) splash wait
    if (g_cfg.skipSplashWait) {
        if (VerifyPrologue("Core::Init::SplashWait", offsets::kRvaSplashWaitCheck,
                           offsets::kSigSplashWaitCheck, sizeof(offsets::kSigSplashWaitCheck))) {
            if (GohFlSeh_PatchByte(g_base + offsets::kRvaSplashWaitJbeByte, 0x76, 0xEB)) {
                g_splashPatched.store(true);
                LogMsg("[FastLoad] Splash 5s wait bypass applied at 0x%p",
                       reinterpret_cast<void*>(g_base + offsets::kRvaSplashWaitJbeByte));
            }
        }
    }

    // Optional 4x8-byte NOP patch: eliminate global lock-inc false-sharing in operator new/delete
    if (g_cfg.fastAllocCounter && opts.patchAllocCounters) {
        if (PatchAllocCounters(true)) {
            g_allocPatched.store(true);
            LogMsg("[FastLoad] Global operator new/delete lock-inc contention bypass applied (4/4)");
        }
    }

    if (opts.useOwnMinHookLifecycle) {
        MH_STATUS mhInit = MH_Initialize();
        if (mhInit != MH_OK) {
            LogMsg("[FastLoad] MH_Initialize failed: status=%d", static_cast<int>(mhInit));
            return false;
        }
    }

    int hookCount = 0;

    // 1. InteractionEntity RAM Cache
    bool h1 = InstallHook("Core::DoneForMod", offsets::kRvaCoreDoneForMod,
                          reinterpret_cast<void*>(&Hook_CoreDoneForMod),
                          reinterpret_cast<void**>(&g_origCoreDoneForMod));
    bool h2 = InstallHook("InteractionEntity::Done", offsets::kRvaIeDone,
                          reinterpret_cast<void*>(&Hook_IeDone),
                          reinterpret_cast<void**>(&g_origIeDone));
    bool h3 = InstallHook("InteractionEntity::Reload", offsets::kRvaIeReload,
                          reinterpret_cast<void*>(&Hook_IeReload),
                          reinterpret_cast<void**>(&g_origIeReload));
    if (!h1 || !h2 || !h3) {
        LogMsg("[FastLoad] Core hook creation failed -> aborting");
        if (opts.useOwnMinHookLifecycle) {
            MH_Uninitialize();
        }
        return false;
    }
    hookCount += 3;

    // 2. O(1) InteractionEntity Event Interning
    if (g_cfg.fastIeEvents &&
        VerifyPrologue("IeEvent::Create", offsets::kRvaIeEventCreate,
                       offsets::kSigIeEventCreate, sizeof(offsets::kSigIeEventCreate)) &&
        InstallHook("IeEvent::Create", offsets::kRvaIeEventCreate,
                    reinterpret_cast<void*>(&Hook_IeEventCreate),
                    reinterpret_cast<void**>(&g_origIeEventCreate))) {
        ++hookCount;
    }

    // 3. Fast Compiled SDL Lexer, Fused Reader, Zero-Copy Peek & Unescape
    if (g_cfg.fastSdlLexer) {
        if (VerifyPrologue("eSDLParser::NextToken", offsets::kRvaSdlNextToken,
                           offsets::kSigSdlNextToken, sizeof(offsets::kSigSdlNextToken)) &&
            InstallHook("eSDLParser::NextToken", offsets::kRvaSdlNextToken,
                        reinterpret_cast<void*>(&Hook_SdlNextToken),
                        reinterpret_cast<void**>(&g_origSdlNextToken))) {
            ++hookCount;
        }
        if (VerifyPrologue("eSDL::UnescapeString", offsets::kRvaSdlUnescapeString,
                           offsets::kSigSdlUnescapeString, sizeof(offsets::kSigSdlUnescapeString)) &&
            InstallHook("eSDL::UnescapeString", offsets::kRvaSdlUnescapeString,
                        reinterpret_cast<void*>(&Hook_SdlUnescapeString),
                        reinterpret_cast<void**>(&g_origSdlUnescape))) {
            ++hookCount;
        }
        if (g_origSdlUnescape != nullptr &&
            VerifyPrologue("eSDLReader::NextToken", offsets::kRvaSdlReaderNextToken,
                           offsets::kSigSdlReaderNextToken, sizeof(offsets::kSigSdlReaderNextToken)) &&
            InstallHook("eSDLReader::NextToken", offsets::kRvaSdlReaderNextToken,
                        reinterpret_cast<void*>(&Hook_SdlReaderNextToken),
                        reinterpret_cast<void**>(&g_origSdlReaderNextTok))) {
            ++hookCount;
        }
        if (VerifyPrologue("eSDLReader::CheckTokenType", offsets::kRvaSdlCheckTokenType,
                           offsets::kSigSdlCheckTokenType, sizeof(offsets::kSigSdlCheckTokenType)) &&
            InstallHook("eSDLReader::CheckTokenType", offsets::kRvaSdlCheckTokenType,
                        reinterpret_cast<void*>(&Hook_SdlCheckTokenType),
                        reinterpret_cast<void**>(&g_origSdlCheckTokenType))) {
            ++hookCount;
        }
    }

    // 4. O(1) eInteractionAction Factory Lookup
    if (g_cfg.fastActionLookup) {
        if (VerifyPrologue("Action::CreateByName", offsets::kRvaActionCreateByName,
                           offsets::kSigActionCreateByName, sizeof(offsets::kSigActionCreateByName)) &&
            InstallHook("Action::CreateByName", offsets::kRvaActionCreateByName,
                        reinterpret_cast<void*>(&Hook_ActionCreateByName),
                        reinterpret_cast<void**>(&g_origActionCreateName))) {
            ++hookCount;
        }
        if (g_origActionCreateName != nullptr &&
            VerifyPrologue("Action::LoadChildren", offsets::kRvaActionLoadChildren,
                           offsets::kSigActionLoadChildren, sizeof(offsets::kSigActionLoadChildren)) &&
            InstallHook("Action::LoadChildren", offsets::kRvaActionLoadChildren,
                        reinterpret_cast<void*>(&Hook_ActionLoadChildren),
                        reinterpret_cast<void**>(&g_origActionLoadChild))) {
            ++hookCount;
        }
    }

    // 5. O(1) EntityInfo::Load Duplicate {on} Check
    if (g_cfg.fastEntityDup && g_origIeEventCreate != nullptr &&
        VerifyPrologue("EntityInfo::Load", offsets::kRvaEntityInfoLoad,
                       offsets::kSigEntityInfoLoad, sizeof(offsets::kSigEntityInfoLoad)) &&
        InstallHook("EntityInfo::Load", offsets::kRvaEntityInfoLoad,
                    reinterpret_cast<void*>(&Hook_EntityInfoLoad),
                    reinterpret_cast<void**>(&g_origEntityInfoLoad))) {
        ++hookCount;
    }

    // 6. Lock-Free ASCII Fast-Path for Unicode Case Folding, Path Normalize & eString::ToLower
    if (g_cfg.fastUnicode) {
        if (VerifyPrologue("eUnicode::ToLowerBuf", offsets::kRvaUnicodeToLowerBuf,
                           offsets::kSigUnicodeToLowerBuf, sizeof(offsets::kSigUnicodeToLowerBuf)) &&
            InstallHook("eUnicode::ToLowerBuf", offsets::kRvaUnicodeToLowerBuf,
                        reinterpret_cast<void*>(&Hook_UnicodeToLowerBuf),
                        reinterpret_cast<void**>(&g_origUnicodeToLowerBuf))) {
            ++hookCount;
        }
        if (VerifyPrologue("eUnicode::ToUpperBuf", offsets::kRvaUnicodeToUpperBuf,
                           offsets::kSigUnicodeToUpperBuf, sizeof(offsets::kSigUnicodeToUpperBuf)) &&
            InstallHook("eUnicode::ToUpperBuf", offsets::kRvaUnicodeToUpperBuf,
                        reinterpret_cast<void*>(&Hook_UnicodeToUpperBuf),
                        reinterpret_cast<void**>(&g_origUnicodeToUpperBuf))) {
            ++hookCount;
        }
        if (VerifyPrologue("eUnicode::ToLowerStr", offsets::kRvaUnicodeToLowerStr,
                           offsets::kSigUnicodeToLowerStr, sizeof(offsets::kSigUnicodeToLowerStr)) &&
            InstallHook("eUnicode::ToLowerStr", offsets::kRvaUnicodeToLowerStr,
                        reinterpret_cast<void*>(&Hook_UnicodeToLowerStr),
                        reinterpret_cast<void**>(&g_origUnicodeToLowerStr))) {
            ++hookCount;
        }
        if (VerifyPrologue("eUnicode::ToUpperStr", offsets::kRvaUnicodeToUpperStr,
                           offsets::kSigUnicodeToUpperStr, sizeof(offsets::kSigUnicodeToUpperStr)) &&
            InstallHook("eUnicode::ToUpperStr", offsets::kRvaUnicodeToUpperStr,
                        reinterpret_cast<void*>(&Hook_UnicodeToUpperStr),
                        reinterpret_cast<void**>(&g_origUnicodeToUpperStr))) {
            ++hookCount;
        }
        if (VerifyPrologue("ePath::Normalize", offsets::kRvaPathNormalize,
                           offsets::kSigPathNormalize, sizeof(offsets::kSigPathNormalize)) &&
            InstallHook("ePath::Normalize", offsets::kRvaPathNormalize,
                        reinterpret_cast<void*>(&Hook_PathNormalize),
                        reinterpret_cast<void**>(&g_origPathNormalize))) {
            ++hookCount;
        }
        if (VerifyPrologue("eString::ToLower", offsets::kRvaEStringToLower,
                           offsets::kSigEStringToLower, sizeof(offsets::kSigEStringToLower)) &&
            InstallHook("eString::ToLower", offsets::kRvaEStringToLower,
                        reinterpret_cast<void*>(&Hook_EStringToLower),
                        reinterpret_cast<void**>(&g_origEStringToLower))) {
            ++hookCount;
        }
    }

    // 7. Intro Video Skip
    if (g_cfg.skipIntro &&
        VerifyPrologue("IntroVideo::InitList", offsets::kRvaIntroVideoInitList,
                       offsets::kSigIntroVideoInitList, sizeof(offsets::kSigIntroVideoInitList)) &&
        InstallHook("IntroVideo::InitList", offsets::kRvaIntroVideoInitList,
                    reinterpret_cast<void*>(&Hook_IntroVideoInitList),
                    reinterpret_cast<void**>(&g_origIntroVideoInit))) {
        ++hookCount;
    }

    // 8. Mod::ParseSpec Stack-Init Fix
    if (g_cfg.fixModParseSpec && opts.installModParseSpec &&
        VerifyPrologue("Mod::ParseSpec", offsets::kRvaModParseSpec,
                       offsets::kSigModParseSpec, sizeof(offsets::kSigModParseSpec)) &&
        InstallHook("Mod::ParseSpec", offsets::kRvaModParseSpec,
                    reinterpret_cast<void*>(&Hook_ModParseSpec),
                    reinterpret_cast<void**>(&g_origModParseSpec))) {
        ++hookCount;
    }

    // 9. O(N) Macro Parameter Substitution
    if (g_cfg.fastMacroSub &&
        VerifyPrologue("eSDLParser::SubMacroParams", offsets::kRvaSdlSubMacroParams,
                       offsets::kSigSdlSubMacroParams, sizeof(offsets::kSigSdlSubMacroParams)) &&
        InstallHook("eSDLParser::SubMacroParams", offsets::kRvaSdlSubMacroParams,
                    reinterpret_cast<void*>(&Hook_SdlSubstituteMacroParams),
                    reinterpret_cast<void**>(&g_origSdlSubMacroParams))) {
        ++hookCount;
    }

    // 10. Bulk Fast TGA Bitmap Loader
    if (g_cfg.fastTgaLoad &&
        VerifyPrologue("eBitmapImageTGA::Load", offsets::kRvaTgaLoad,
                       offsets::kSigTgaLoad, sizeof(offsets::kSigTgaLoad)) &&
        InstallHook("eBitmapImageTGA::Load", offsets::kRvaTgaLoad,
                    reinterpret_cast<void*>(&Hook_TgaLoad),
                    reinterpret_cast<void**>(&g_origTgaLoad))) {
        ++hookCount;
    }

    // 11. O(1) eInteractionEntity::CreateCompiledForTags
    if (g_cfg.fastCompiledTags &&
        VerifyPrologue("eInteractionEntity::CreateCompiledForTags", offsets::kRvaCreateCompiledForTags,
                       offsets::kSigCreateCompiledForTags, sizeof(offsets::kSigCreateCompiledForTags)) &&
        InstallHook("eInteractionEntity::CreateCompiledForTags", offsets::kRvaCreateCompiledForTags,
                    reinterpret_cast<void*>(&Hook_CreateCompiledForTags),
                    reinterpret_cast<void**>(&g_origCreateCompiledForTags))) {
        ++hookCount;
    }

    // 12. Hardware SIMD IEEE 802.3 CRC32 (libdeflate AVX-512 VPCLMULQDQ / PCLMULQDQ)
    if (g_cfg.fastCrc32 &&
        VerifyPrologue("CRC32", offsets::kRvaCrc32,
                       offsets::kSigCrc32, sizeof(offsets::kSigCrc32)) &&
        InstallHook("CRC32", offsets::kRvaCrc32,
                    reinterpret_cast<void*>(&Hook_Crc32),
                    reinterpret_cast<void**>(&g_origCrc32))) {
        ++hookCount;
    }

    // 13. Single-Shot libdeflate .pak Reader + Bounded RAM Cache
    if (g_cfg.fastPakRead) {
        if (VerifyPrologue("ePakArchive::ReadEntry", offsets::kRvaPakReadEntry,
                           offsets::kSigPakReadEntry, sizeof(offsets::kSigPakReadEntry)) &&
            InstallHook("ePakArchive::ReadEntry", offsets::kRvaPakReadEntry,
                        reinterpret_cast<void*>(&Hook_PakReadEntry),
                        reinterpret_cast<void**>(&g_origPakReadEntry))) {
            ++hookCount;
        }
        if (VerifyPrologue("ePakArchive::ReadCurrentEntry", offsets::kRvaPakReadCurrentEntry,
                           offsets::kSigPakReadCurrentEntry, sizeof(offsets::kSigPakReadCurrentEntry)) &&
            InstallHook("ePakArchive::ReadCurrentEntry", offsets::kRvaPakReadCurrentEntry,
                        reinterpret_cast<void*>(&Hook_PakReadCurrentEntry),
                        reinterpret_cast<void**>(&g_origPakReadCurrentEntry))) {
            ++hookCount;
        }
        if (g_cfg.directPakIo &&
            VerifyPrologue("minizip::zopen64", offsets::kRvaZOpen64,
                           offsets::kSigZOpen64, sizeof(offsets::kSigZOpen64)) &&
            VerifyPrologue("minizip::zclose", offsets::kRvaZClose,
                           offsets::kSigZClose, sizeof(offsets::kSigZClose))) {
            if (InstallHook("minizip::zopen64", offsets::kRvaZOpen64,
                            reinterpret_cast<void*>(&Hook_ZOpen64),
                            reinterpret_cast<void**>(&g_origZOpen64)) &&
                InstallHook("minizip::zclose", offsets::kRvaZClose,
                            reinterpret_cast<void*>(&Hook_ZClose),
                            reinterpret_cast<void**>(&g_origZClose))) {
                hookCount += 2;
            }
        }
    }

    // 14. Fast Save Compression (zlib deflateInit2_ -> Z_BEST_SPEED)
    if (g_cfg.fastSaveCompress &&
        VerifyPrologue("zlib::deflateInit2_", offsets::kRvaDeflateInit2,
                       offsets::kSigDeflateInit2, sizeof(offsets::kSigDeflateInit2)) &&
        InstallHook("zlib::deflateInit2_", offsets::kRvaDeflateInit2,
                    reinterpret_cast<void*>(&Hook_DeflateInit2),
                    reinterpret_cast<void**>(&g_origDeflateInit2))) {
        ++hookCount;
    }

    if (opts.useOwnMinHookLifecycle) {
        MH_STATUS enSt = MH_EnableHook(MH_ALL_HOOKS);
        if (enSt != MH_OK) {
            LogMsg("[FastLoad] MH_EnableHook failed: status=%d", static_cast<int>(enSt));
            MH_Uninitialize();
            return false;
        }
    }

    g_hooksInstalled.store(true);
    LogMsg("[FastLoad] Active: %d hooks ready (splashBypass=%d, allocBypass=%d, hostMode=%d)",
           hookCount, g_splashPatched.load() ? 1 : 0, g_allocPatched.load() ? 1 : 0,
           opts.useOwnMinHookLifecycle ? 0 : 1);
    return true;
}

DWORD WINAPI DefaultWorkerProc(LPVOID param) {
    HostOptions opts{};
    InstallCore(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),
                reinterpret_cast<HMODULE>(param),
                opts);
    return 0;
}

} // namespace

void InitializeWorker(HMODULE selfModule) {
    HANDLE hThread = CreateThread(nullptr, 0, DefaultWorkerProc, selfModule, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
    }
}

bool InstallIntoHost(uintptr_t moduleBase, HMODULE selfModule, const HostOptions& opts) {
    return InstallCore(moduleBase, selfModule, opts);
}

void Shutdown(bool processTerminating) {
    g_shuttingDown.store(true);
    LogMsg("[FastLoad] Session summary: ieLoads=%u ieSkips=%u savedMs=%llu customEvHit=%llu customEvNew=%llu builtinEv=%llu compiledHit=%llu compiledMiss=%llu pakDeflate=%llu (%llu MiB) pakStored=%llu pakMapped=%llu (files=%llu) pakCacheHit=%llu (%llu MiB) pakFallback=%llu fastDeflate=%llu introSkip=%u modSpecFix=%u",
           g_ieLoadCount.load(),
           g_ieSkipCount.load(),
           static_cast<unsigned long long>(g_ieTotalSavedMs.load()),
           static_cast<unsigned long long>(g_evCustomHits),
           static_cast<unsigned long long>(g_evCustomMisses),
           static_cast<unsigned long long>(g_evBuiltinCalls),
           static_cast<unsigned long long>(g_compiledTagHits.load()),
           static_cast<unsigned long long>(g_compiledTagMisses.load()),
           static_cast<unsigned long long>(g_pakDeflateCount.load()),
           static_cast<unsigned long long>(g_pakDecompBytes.load() / (1024ULL * 1024ULL)),
           static_cast<unsigned long long>(g_pakStoredCount.load()),
           static_cast<unsigned long long>(g_pakMappedReads.load()),
           static_cast<unsigned long long>(g_pakMappedFiles.load()),
           static_cast<unsigned long long>(g_pakCacheHits.load()),
           static_cast<unsigned long long>(g_pakCacheHitBytes.load() / (1024ULL * 1024ULL)),
           static_cast<unsigned long long>(g_pakFallbackCount.load()),
           static_cast<unsigned long long>(g_deflateFastCount.load()),
           g_introSkips.load(),
           g_modParseSpecCalls.load());
    if (processTerminating) {
        return;
    }
    g_pakCache.Clear(true);
    AcquireSRWLockExclusive(&g_directPakLock);
    CloseAllDirectPaksLocked();
    ReleaseSRWLockExclusive(&g_directPakLock);
    if (g_splashPatched.exchange(false) && g_base) {
        GohFlSeh_PatchByte(g_base + offsets::kRvaSplashWaitJbeByte, 0xEB, 0x76);
    }
    if (g_allocPatched.exchange(false) && g_base) {
        PatchAllocCounters(false);
    }
    if (g_hooksInstalled.exchange(false) && g_ownMinHook) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
}

bool IsEnabled() {
    return g_cacheEnabled.load();
}

void SetEnabled(bool enabled) {
    const bool prev = g_cacheEnabled.exchange(enabled);
    if (prev != enabled) {
        LogMsg("[FastLoad] Cache enabled -> %d", enabled ? 1 : 0);
    }
}

HostStats GetStats() {
    HostStats s{};
    s.hooksInstalled = g_hooksInstalled.load();
    s.enabled        = g_cacheEnabled.load();
    s.ieCached       = g_ieCached.load();
    s.loadCount      = g_ieLoadCount.load();
    s.skipCount      = g_ieSkipCount.load();
    s.lastLoadMs     = g_ieLastLoadMs.load();
    s.totalSavedMs   = g_ieTotalSavedMs.load();
    return s;
}

} // namespace goh::fastload
