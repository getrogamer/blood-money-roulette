#pragma once

#include <windows.h>
#include <cstdint>

namespace roulette_native {

// ZHM3Actor projectile-impact handler in the supported Steam x86 executable.
// ECX is the victim actor, one stack argument is the impact descriptor; RET 4.
inline constexpr std::uintptr_t BulletDamageAddress = 0x0063CE60u;
using BulletDamageMethod = void (__thiscall*)(void*, void*);
// Shared weapon-impact handler (melee and other non-projectile attacks).
// ECX=victim, one impact descriptor argument; RET4 at63CE59. It carries
// weaponRef at+8 and attackerRef at+C and writes the actual weapon to+914.
inline constexpr std::uintptr_t WeaponImpactAddress=0x0063CC50u;
inline constexpr std::uint8_t WeaponImpactSignature[]{
    0x83,0xEC,0x50,0x53,0x56,0x8B,0x74,0x24,0x5C,0x57,0x8B,0xF9,
    0x8A,0x87,0x3F,0x0A,0x00,0x00,0x8B,0x17,0x0C,0x80
};
// Alternate (non-projectile) impact path, same thiscall/RET4 ABI. Observing it
// invalidates a queued bullet candidate before a different attack can kill.
inline constexpr std::uintptr_t OtherDamageAddress = 0x0063E630u;
inline constexpr std::uint8_t OtherDamageSignature[]{
    0x53,0x56,0x8B,0xF1,0x8A,0x96,0x3F,0x0A,0x00,0x00,
    0xB3,0x80,0x0A,0xD3,0x57,0x8B,0x7C,0x24,0x10
};
inline constexpr std::uint8_t BulletDamageSignature[] {
    0x83,0xEC,0x5C,0x53,0x56,0x57,0x8B,0x7C,0x24,0x6C,
    0x8B,0x47,0x0C,0x50,0x8B,0xF1,0xE8,0x9B,0x82,0xEA,0xFF,
    0x8B,0xD8,0x83,0xC4,0x04,0x85,0xDB
};

struct BulletDamageSnapshot {
    bool known = false;
    bool eligible = false;
    std::uintptr_t victim = 0;
    std::uintptr_t impact = 0;
    std::uint32_t collision = 0;
    std::uint32_t projectileInfo = 0;
    std::uint32_t weaponRef = 0;
    std::uint32_t attackerRef = 0;
    std::uint32_t templateRef = 0;
    std::uint32_t damageKind = 0;
    std::uint8_t lifeState = 0;
    std::uint8_t damageFlags = 0;
    float hitpoints = 0;
};

template<class T>
inline bool DamageRead(std::uintptr_t address, T& value) noexcept {
    SIZE_T copied = 0;
    return address && ReadProcessMemory(GetCurrentProcess(),
        reinterpret_cast<const void*>(address), &value, sizeof(value), &copied)
        && copied == sizeof(value);
}

// Only read at ENTRY to the signature-verified BulletDamageAddress. References
// belong to this projectile hit, not the player's hands or inventory. Native
// code resolves +0xC as attacker, +8 as weapon and +0x10 as weapon template.
// Caller63EA2B routes a nonzero descriptor+4 to this handler. The handler exits
// without applying damage for victim+B49 bit0x40 or missing attacker/template.
inline BulletDamageSnapshot ReadBulletDamageSnapshot(std::uintptr_t victim,
                                                      std::uintptr_t impact) noexcept {
    BulletDamageSnapshot out;
    out.victim = victim;
    out.impact = impact;
    if (!victim || !impact ||
        !DamageRead(impact, out.collision) ||
        !DamageRead(impact + 4u, out.projectileInfo) ||
        !DamageRead(impact + 8u, out.weaponRef) ||
        !DamageRead(impact + 0xCu, out.attackerRef) ||
        !DamageRead(impact + 0x10u, out.templateRef) ||
        !DamageRead(victim + 0x5E2u, out.lifeState) ||
        !DamageRead(victim + 0xB49u, out.damageFlags) ||
        !DamageRead(victim + 0x928u, out.hitpoints)) return out;
    out.known = true;
    out.eligible = out.collision && out.projectileInfo && out.weaponRef &&
        out.attackerRef && out.templateRef && out.lifeState != 0 &&
        (out.damageFlags & 0x40u) == 0;
    return out;
}

inline BulletDamageSnapshot ReadWeaponImpactSnapshot(std::uintptr_t victim,
                                                      std::uintptr_t impact) noexcept {
    BulletDamageSnapshot out;
    out.victim=victim;out.impact=impact;
    if(!victim || !impact || !DamageRead(impact,out.collision) ||
       !DamageRead(impact+8u,out.weaponRef) || !DamageRead(impact+0xCu,out.attackerRef) ||
       !DamageRead(impact+0x80u,out.damageKind) ||
       !DamageRead(victim+0x5E2u,out.lifeState) || !DamageRead(victim+0x928u,out.hitpoints))return out;
    out.known=true;
    // This path has no projectile discriminator or weapon-template argument.
    // A successful impact is still only a candidate until actual death.
    out.eligible=out.collision && out.weaponRef && out.attackerRef && out.lifeState!=0;
    return out;
}

// Hook bridge: void __fastcall OnBulletDamage(void* victim, void* /*EDX*/,
//                                            void* impact).
// The snapshot alone proves a hit, NOT a kill. A conservative fallback needs:
//  * eligible, Resolve(attackerRef)==current player and a classified weaponRef;
//  * victim alive and no previous CharacterKilled notification at entry;
//  * original called exactly once;
//  * a NEW CharacterKilled for this same victim observed INSIDE original,
//    or a native alive-to-dead transition followed by that notification;
//  * victim dead at evaluation, same scene/load epoch and same active level;
//  * no valid native killing-weapon record for this victim.
// Use the CharacterKilled callback's outfit, never the impact-time outfit.
// A hit alone never grants a kill. For queued scripts, retain a candidate for
// at most one active game second, requiring a matching native last-damage
// weapon at the real death callback. Competing projectiles, other impacts,
// close-combat actions, healing, scene changes and expiry discard candidates.
// projectile_evidence.hpp also handles the shared script's strictly-negative
// HP branch provisionally: require an observed nonnegative-to-negative change
// within this shot, unchanged native damage-weapon object, then actual death
// notification and known nonaccident. Healing/source changes discard it. Zero
// HP alone is not fatal in every script. Callback ordering never skips the
// final real-death gate, and valid native kill records retain priority.
// A scripted animation or mock execution with no new actual death fails these
// postconditions. Existing corpses and bullets from NPCs are excluded.
//
// Proven native chain: 63CE60 builds damage from this impact and calls5C68F0
// at63D1CD, which sends actor command0x921 with a56-byte stack payload. The
// attack weaponRef is carried in that payload and actor+0x914 is set from the
// same impact+8 after dispatch. Reading +0x914 alone is insufficient: it also
// persists after nonlethal hits. For diagnostics, +0x928 is current hitpoints
// (GetHitpoints631B30; TakeDamage632EA0), while +0x924 is maximum hitpoints.
// opera_damage.hpp additionally verifies M03's explicit fatal-animation state
// transition within this transaction and carries that committed shot until
// actual death. Bounded queued candidates are separate from fatal proof.

} // namespace roulette_native
