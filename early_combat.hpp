#pragma once

#include <windows.h>
#include <cstdint>

namespace roulette_native {

// Exact Steam-build native early close-combat death routine. It has no stack
// parameters: ECX is the combat movement object, and it returns with plain RET.
inline constexpr std::uintptr_t EarlyCombatDeathAddress = 0x006267B0u;
using EarlyCombatDeathMethod = void (__thiscall*)(void*);
inline constexpr std::uint8_t EarlyCombatDeathSignature[] {
    0x56,0x8B,0xF1,0x8A,0x86,0xD5,0x04,0x00,0x00,
    0x84,0xC0,0x75,0x6E,0x8A,0x86,0x03,0x05,0x00,0x00,
    0x84,0xC0,0x74,0x64
};

struct EarlyCombatSnapshot {
    bool known = false;
    bool eligibleLethalRequest = false;
    std::uintptr_t movement = 0;
    std::uintptr_t attacker = 0;
    std::uintptr_t victim = 0;
    std::uint32_t weaponRef = 0;
    std::uint8_t alreadyApplied = 0;  // +0x4D5; native once-only gate
    std::uint8_t enabled = 0;         // +0x503; native action gate
    std::uint8_t nonlethal = 0;       // +0x504; 0 sends death, !=0 unconscious
};

template <class T>
inline bool EarlyCombatRead(std::uintptr_t address, T& value) noexcept {
    SIZE_T copied = 0;
    return address && ReadProcessMemory(GetCurrentProcess(),
        reinterpret_cast<const void*>(address), &value, sizeof(value), &copied)
        && copied == sizeof(value);
}

// Only use for the ECX argument at ENTRY to the signature-verified routine.
// These are attack-owned victim/weapon fields, not the player's current held
// weapon. Capture before original, because original sets alreadyApplied=1.
inline EarlyCombatSnapshot ReadEarlyCombatSnapshot(std::uintptr_t movement) noexcept {
    EarlyCombatSnapshot out;
    out.movement = movement;
    std::uint32_t attacker = 0, victim = 0;
    if (!movement ||
        !EarlyCombatRead(movement + 0x4DCu, attacker) ||
        !EarlyCombatRead(movement + 0x4E0u, victim) ||
        !EarlyCombatRead(movement + 0x5ECu, out.weaponRef) ||
        !EarlyCombatRead(movement + 0x4D5u, out.alreadyApplied) ||
        !EarlyCombatRead(movement + 0x503u, out.enabled) ||
        !EarlyCombatRead(movement + 0x504u, out.nonlethal)) return out;
    out.known = true;
    out.attacker = attacker;
    out.victim = victim;
    out.eligibleLethalRequest = attacker && victim && out.weaponRef &&
        out.alreadyApplied == 0 && out.enabled != 0 && out.nonlethal == 0;
    return out;
}

// Hook ABI: void __fastcall OnEarlyCombatDeath(void* movement, void* /*EDX*/).
// Always call the original exactly once. The snapshot alone is NOT kill proof.
// For the early lethal-action fallback require all of:
//   - eligibleLethalRequest and attacker == current player;
//   - cached weaponRef resolves through the verified weapon classifier;
//   - this victim alive before original; actual dead state gates evaluation;
//   - a CharacterKilled notification for this victim observed within original;
//   - no existing native weapon recorder event for this victim.
//   - the scene/load epoch and active level remain unchanged across original.
// Use that death notification's disguise snapshot. Clear evidence on load/scene
// changes. Do not infer weapon type from inventory, current hands or last damage.
//
// Timing proof: movement update0x629A80 calls this early-death routine. Native
// sends command0x92E at0x626816 without recording the weapon. A separate finish
// method0x629AC0 later calls0x6265E0, which records victim+weapon at0x62676E.
// Immediate failure on missing attribution can interrupt that later finish.

} // namespace roulette_native
