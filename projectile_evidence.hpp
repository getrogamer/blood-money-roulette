#pragma once
#include <cstdint>
#include <cmath>

namespace roulette_native {
// A projectile may report CharacterKilled before its life flag changes, or
// change the life flag before reporting CharacterKilled. Neither order should
// lose the weapon belonging to that exact attack.
enum class ProjectileCause { None, DeathNotification, DeadState, ExhaustedHealth, QueuedHit };
// Game scripts can apply a projectile on a later update (Manuel's observed
// hit->death gap was 18 ms, with unchanged HP on return). This is a bounded
// correlation fallback, not proof that every hit is lethal. Require a real
// death and the engine's matching last-damage weapon before using it.
inline constexpr std::uint32_t QueuedHitWindowTicks=1024; // one active game second
inline ProjectileCause ProjectileResult(bool eligible, bool nestedHit,
    bool newDeath, bool nowDead, float beforeHp, float afterHp) {
    if (!eligible || nestedHit) return ProjectileCause::None;
    if (newDeath) return ProjectileCause::DeathNotification;
    if (nowDead) return ProjectileCause::DeadState;
    if (std::isfinite(beforeHp) && std::isfinite(afterHp) && beforeHp >= 0 && afterHp < 0)
        return ProjectileCause::ExhaustedHealth;
    return ProjectileCause::QueuedHit;
}
struct ProjectileCommit {
    std::uintptr_t actor=0, level=0, weaponObject=0;
    std::uint64_t epoch=0;
    int weapon=-1;
    std::uint32_t weaponRef=0;
    std::uint32_t hitTick=0;
    float hitHp=0;
    bool clockKnown=false;
    ProjectileCause cause=ProjectileCause::None;
    bool deathObserved=false;
    bool Matches(std::uintptr_t victim, std::uintptr_t currentLevel,
                 std::uint64_t currentEpoch) const {
        return actor && actor==victim && level && level==currentLevel && epoch==currentEpoch &&
            weapon>=0 && weaponRef && cause!=ProjectileCause::None;
    }
    bool PendingValid(bool dead, bool healthKnown, float hp,
                      bool sourceKnown, std::uintptr_t lastWeapon,
                      bool nowKnown=false, std::uint32_t now=0) const {
        if (deathObserved || cause==ProjectileCause::DeathNotification) return true;
        if (cause==ProjectileCause::DeadState) return dead;
        if (cause==ProjectileCause::QueuedHit)
            return clockKnown && nowKnown && std::uint32_t(now-hitTick)<=QueuedHitWindowTicks &&
                sourceKnown && weaponObject && lastWeapon==weaponObject &&
                healthKnown && std::isfinite(hp) && std::isfinite(hitHp) && hp<=hitHp;
        return cause==ProjectileCause::ExhaustedHealth && healthKnown &&
            std::isfinite(hp) && hp<0 && sourceKnown && weaponObject && lastWeapon==weaponObject;
    }
    bool Usable(std::uintptr_t victim, std::uintptr_t currentLevel,
                std::uint64_t currentEpoch, bool dead, bool accidentKnown, bool accident) const {
        return Matches(victim,currentLevel,currentEpoch) && deathObserved && dead &&
            accidentKnown && !accident;
    }
};
} // namespace roulette_native
