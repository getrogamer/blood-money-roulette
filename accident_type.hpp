#pragma once

#include <windows.h>
#include <cstdint>

// Verified from the signature-gated Steam runtime dump. Read/capture only:
// never set the native accident flag or invoke the native marker from the mod.
namespace roulette_native {

inline constexpr std::uintptr_t ActorAccidentFlagsOffset = 0xA3Fu;
inline constexpr std::uint8_t ActorAccidentMask = 0x08u;
inline constexpr std::uintptr_t MarkAccidentAddress = 0x006AD070u;
inline constexpr std::uintptr_t CharacterKilledAddress = 0x006ADA40u;

struct AccidentFlag {
    bool known = false;
    bool marked = false;
};

// A marked actor is classified as an accident by the engine, but this flag
// alone does not prove death or that this mod observed the death in this run.
inline AccidentFlag ReadAccidentFlag(std::uintptr_t actor) noexcept {
    AccidentFlag result;
    std::uint8_t flags = 0;
    SIZE_T copied = 0;
    if (actor && ReadProcessMemory(GetCurrentProcess(),
            reinterpret_cast<const void*>(actor + ActorAccidentFlagsOffset),
            &flags, sizeof(flags), &copied) && copied == sizeof(flags)) {
        result.known = true;
        result.marked = (flags & ActorAccidentMask) != 0;
    }
    return result;
}

// void __thiscall(levelControl*, actorPointer, bool force); ret 8.
// The bool forces classification despite an existing last-damage weapon.
// It is NOT a success flag. Call original, then read the actor's flag to see
// whether the native engine accepted the classification.
using MarkAccidentMethod = void (__thiscall*)(void*, void*, bool);
inline constexpr std::uint8_t MarkAccidentSignature[] {
    0x8B,0x44,0x24,0x04,0x85,0xC0,0x74,0x2A,
    0x8A,0x90,0x3F,0x0A,0x00,0x00,0xB1,0x08,
    0x84,0xD1,0x75,0x1E
};

// void __thiscall(levelControl*, victimRef); ret 4. Level virtual slot 37.
// The actor death routine invokes this notification after setting up death.
// Capture current player outfit at ENTRY, preserving the first notification
// for the victim in this scene/load epoch. Then call original unconditionally.
using CharacterKilledMethod = void (__thiscall*)(void*, std::uint32_t);
inline constexpr std::uint8_t CharacterKilledSignature[] {
    0x51,0x8B,0x44,0x24,0x08,0x53,0x55,0x56,
    0x57,0x50,0x8B,0xE9,0xE8,0xBF,0x76,0xE3,0xFF
};

// Hook bridges (x86 fastcall consumes ECX=this and unused EDX):
// void __fastcall OnMarkAccident(void* level, void*, void* actor, bool force);
// void __fastcall OnCharacterKilled(void* level, void*, uint32_t victimRef);
//
// MarkAccident can run BEFORE the actual death (collision, drowning, falling).
// Store its classification but use CharacterKilled's outfit snapshot, never
// the marker's outfit, to enforce "wearing at death". Check dead + native bit
// on the next game frame with a death notification from the current load epoch.
// If the script marks after notification, merging both per-actor observations
// in the next frame handles that order too. Clear both caches on save load.
// A missing death notification must not adopt a loaded corpse as a valid kill.

} // namespace roulette_native
