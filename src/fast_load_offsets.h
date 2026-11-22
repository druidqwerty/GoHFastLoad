#pragma once

#include <cstdint>

namespace goh::offsets {

// Verified against Call to Arms - Gates of Hell: Ostfront
// call_to_arms.exe v1.0.6.9-fd5c5ce0f (Steam buildid 26734796, x64, ImageBase=0x140000000)
constexpr uintptr_t kExpectedImageBase = 0x140000000ULL;

// Global InteractionEntity std::vector (begin / end pointers)
constexpr uintptr_t kRvaGlobalIeVecBegin = 0x159F270ULL;
constexpr uintptr_t kRvaGlobalIeVecEnd   = 0x159F278ULL;

// Core::DoneForMod() — called when mods are changed/reloaded; must invalidate cache
constexpr uintptr_t kRvaCoreDoneForMod = 0x6A7A70ULL;
constexpr uint8_t kSigCoreDoneForMod[16] = {
    0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D,
    0x05, 0xAB, 0x53, 0xA4, 0x00, 0x48, 0x8D, 0x4C
};

// InteractionEntity::Done() — clears parsed interaction_entity scripts on scene teardown
constexpr uintptr_t kRvaIeDone = 0x775A60ULL;
constexpr uint8_t kSigIeDone[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
    0xEC, 0x20, 0x48, 0x8B, 0x1D, 0xFF, 0x97, 0xE2
};

// InteractionEntity::Reload() — parses /set/interaction_entity/entity.set and all includes
constexpr uintptr_t kRvaIeReload = 0x775AF0ULL;
constexpr uint8_t kSigIeReload[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
    0xEC, 0x20, 0x48, 0x8B, 0x1D, 0x6F, 0x97, 0xE2
};

} // namespace goh::offsets
