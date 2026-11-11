#ifndef HITMAN_ROULETTE_RULES_HPP
#define HITMAN_ROULETTE_RULES_HPP

#include <string>

namespace roulette {

enum Verdict { Pending, Passed, WrongWeapon, WrongDisguise, Unattributed };

struct Evidence {
    bool hasWeapon = false;
    int weapon = -1;
    std::string weaponOutfit;
    bool hasDeath = false;
    std::string deathOutfit;
    bool accidentKnown = false;
    bool accident = false;
};

// Accident classification alone can precede death or come from a loaded corpse.
// Require a death observed in this run and its outfit, never the outfit at the
// earlier push/explosion trigger or the player's current equipment.
inline Verdict EvaluateKill(bool dead, const Evidence& evidence, int requiredWeapon,
                            bool requireAccident, const std::string& requiredDisguise) {
    if (!dead) return Pending;
    // A missing method cannot repair an observed wrong outfit. Preserve the
    // usual weapon-first diagnostic when the method is already known wrong.
    const auto missingMethod = evidence.hasDeath && !evidence.deathOutfit.empty() &&
        evidence.deathOutfit != requiredDisguise ? WrongDisguise : Unattributed;
    if (requireAccident) {
        if (!evidence.hasDeath || !evidence.accidentKnown) return missingMethod;
        if (!evidence.accident) return WrongWeapon;
    } else {
        if (!evidence.hasWeapon) return missingMethod;
        if (evidence.weapon != requiredWeapon) return WrongWeapon;
    }
    const auto& outfit = evidence.hasDeath ? evidence.deathOutfit : evidence.weaponOutfit;
    if (outfit != requiredDisguise) return WrongDisguise;
    return Passed;
}

// Call with the recorded lethal event's weapon and the disguise worn during
// that event, not the player's equipment when this function is evaluated.
inline Verdict Evaluate(bool dead, bool hasEvent, int actualWeapon, int requiredWeapon,
                        const std::string& actualDisguise, const std::string& requiredDisguise) {
    Evidence evidence;
    evidence.hasWeapon = hasEvent; evidence.weapon = actualWeapon;
    evidence.weaponOutfit = actualDisguise;
    return EvaluateKill(dead,evidence,requiredWeapon,false,requiredDisguise);
}

} // namespace roulette

#endif
