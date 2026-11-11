#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "evidence_settlement.hpp"

// Pure matching for interchangeable targets. The caller supplies only members
// of one group: M08's six Gator Gang Members, never Skip Muldoon. Requirement
// indices are stable HUD rows ("Gang requirement 1" etc.), not physical NPCs.
namespace roulette_group {

struct Requirement {
    int weapon = -1;
    bool requireAccident = false;
    std::string outfit;
};

struct ObservedDeath {
    std::string key; // Stable native actor identity; never a display name.
    bool dead = false;
    roulette::Evidence evidence;
    std::uint64_t ageMs = 0; // From the first dead observation, using game time.
};

enum class Failure {
    None, WrongWeapon, WrongDisguise, Unattributed, NoRemainingMatch, InvalidInput
};

struct SlotResult {
    roulette::Verdict verdict = roulette::Pending;
    std::string deathKey;
    int deathIndex = -1; // Index in Result::deaths, not the caller's input array.
};

struct DeathResult {
    std::string key;
    std::size_t inputIndex = 0;
    roulette::Verdict verdict = roulette::Pending;
    int slot = -1;
};

struct Result {
    std::vector<SlotResult> slots;
    std::vector<DeathResult> deaths; // One entry per unique, currently dead actor.
    Failure failure = Failure::None;
    std::string failureDeathKey;
    bool pendingEvidence = false;
    bool complete = false;
    std::size_t matched = 0;
};

inline bool SameEvidence(const roulette::Evidence& a, const roulette::Evidence& b) {
    return a.hasWeapon == b.hasWeapon && a.weapon == b.weapon &&
        a.weaponOutfit == b.weaponOutfit && a.hasDeath == b.hasDeath &&
        a.deathOutfit == b.deathOutfit && a.accidentKnown == b.accidentKnown &&
        a.accident == b.accident;
}

namespace detail {
using Graph = std::vector<std::vector<bool>>;

// A conventional augmenting-path matcher with deterministic order. Seeded
// previous links are kept whenever free slots suffice; augmenting paths can
// move them when necessary to find a full match after new evidence/deaths.
inline bool Augment(std::size_t death, const Graph& graph, std::vector<int>& slots,
                    std::vector<bool>& seen) {
    for (unsigned occupied = 0; occupied < 2; ++occupied) {
        for (std::size_t slot = 0; slot < slots.size(); ++slot) {
            if (!graph[death][slot] || seen[slot] || (slots[slot] >= 0) != (occupied != 0)) continue;
            seen[slot] = true;
            if (slots[slot] < 0 || Augment(static_cast<std::size_t>(slots[slot]), graph, slots, seen)) {
                slots[slot] = static_cast<int>(death);
                return true;
            }
        }
    }
    return false;
}

inline std::vector<int> Maximum(const Graph& graph, std::size_t slotCount,
                                const std::vector<int>& preferred) {
    std::vector<int> slots(slotCount, -1);
    std::vector<bool> seeded(graph.size(), false);
    for (std::size_t slot = 0; slot < slotCount && slot < preferred.size(); ++slot) {
        const int death = preferred[slot];
        if (death >= 0 && static_cast<std::size_t>(death) < graph.size() &&
            !seeded[death] && graph[death][slot]) {
            slots[slot] = death;
            seeded[death] = true;
        }
    }
    for (std::size_t death = 0; death < graph.size(); ++death) {
        if (seeded[death]) continue;
        std::vector<bool> seen(slotCount, false);
        Augment(death, graph, slots, seen);
    }
    return slots;
}

inline std::size_t Count(const std::vector<int>& slots) {
    return static_cast<std::size_t>(std::count_if(slots.begin(), slots.end(), [](int i) { return i >= 0; }));
}

inline bool OutfitCanStillMatch(const roulette::Evidence& evidence, const Requirement& requirement) {
    // Once observed, the outfit at death is immutable. Missing weapon metadata
    // cannot repair a known wrong outfit. A trigger outfit without a death
    // callback can still be superseded by the delayed death callback.
    return !evidence.hasDeath || evidence.deathOutfit == requirement.outfit;
}

inline roulette::Verdict Diagnostic(const ObservedDeath& death,
                                    const std::vector<Requirement>& requirements) {
    if (death.evidence.hasDeath && std::none_of(requirements.begin(), requirements.end(),
        [&](const Requirement& requirement) { return requirement.outfit == death.evidence.deathOutfit; }))
        return roulette::WrongDisguise;
    bool methodMatched = false, missing = false;
    for (const auto& requirement : requirements) {
        const auto verdict = roulette::EvaluateKill(true, death.evidence, requirement.weapon,
                                                    requirement.requireAccident, requirement.outfit);
        if (verdict == roulette::Passed) return roulette::Passed;
        const bool attributionMissing = requirement.requireAccident
            ? !death.evidence.hasDeath || !death.evidence.accidentKnown
            : !death.evidence.hasWeapon;
        // EvaluateKill may reject a known outfit before missing method evidence
        // arrives. Such an outfit-only rejection is not proof of the method.
        methodMatched |= verdict == roulette::WrongDisguise && !attributionMissing;
        missing |= attributionMissing;
    }
    if (methodMatched) return roulette::WrongDisguise;
    if (missing) return roulette::Unattributed;
    return roulette::WrongWeapon;
}
}

// Recompute from current immutable death snapshots each frame; do not delete a
// consumed death. A repeated key cannot consume another slot. Previous links
// are hints, never evidence: stale/invalid links are discarded automatically.
// Actual matching and possible matching are separate. Possible edges receive
// the usual evidence grace but NEVER pass a HUD row or permit mission success.
inline Result Match(const std::vector<Requirement>& requirements,
                    const std::vector<ObservedDeath>& observations,
                    const std::vector<std::string>& previousSlotDeathKeys = {}) {
    Result out;
    out.slots.resize(requirements.size());
    // This helper intentionally bounds the group to the six gang requirements.
    // Smaller groups are useful in tests; larger groups must be designed anew.
    if (requirements.empty() || requirements.size() > 6 || observations.size() > 64) {
        out.failure = Failure::InvalidInput;
        return out;
    }
    for (const auto& requirement : requirements) {
        if (requirement.outfit.empty() || (!requirement.requireAccident && requirement.weapon < 0)) {
            out.failure = Failure::InvalidInput;
            return out;
        }
    }
    std::vector<ObservedDeath> deaths;
    for (std::size_t input = 0; input < observations.size(); ++input) {
        const auto& observation = observations[input];
        if (!observation.dead) continue;
        if (observation.key.empty()) { out.failure = Failure::InvalidInput; return out; }
        const auto duplicate = std::find_if(deaths.begin(), deaths.end(), [&](const ObservedDeath& existing) {
            return existing.key == observation.key;
        });
        if (duplicate != deaths.end()) {
            if (!SameEvidence(duplicate->evidence, observation.evidence)) {
                out.failure = Failure::InvalidInput;
                out.failureDeathKey = observation.key;
                return out;
            }
            // Duplicate snapshots do not accelerate the grace deadline.
            duplicate->ageMs = std::min(duplicate->ageMs, observation.ageMs);
            continue;
        }
        deaths.push_back(observation);
        out.deaths.push_back({observation.key, input, roulette::Pending, -1});
    }

    detail::Graph exact(deaths.size(), std::vector<bool>(requirements.size(), false));
    detail::Graph possible = exact;
    for (std::size_t death = 0; death < deaths.size(); ++death) {
        for (std::size_t slot = 0; slot < requirements.size(); ++slot) {
            const auto& d = deaths[death];
            const auto& r = requirements[slot];
            const auto verdict = roulette::EvaluateKill(true, d.evidence, r.weapon, r.requireAccident, r.outfit);
            exact[death][slot] = verdict == roulette::Passed;
            possible[death][slot] = exact[death][slot] ||
                (roulette::Settle(verdict, d.ageMs) == roulette::Pending &&
                 detail::OutfitCanStillMatch(d.evidence, r));
        }
    }
    std::vector<int> preferred(requirements.size(), -1);
    for (std::size_t slot = 0; slot < requirements.size() && slot < previousSlotDeathKeys.size(); ++slot) {
        for (std::size_t death = 0; death < deaths.size(); ++death) {
            if (deaths[death].key == previousSlotDeathKeys[slot]) preferred[slot] = static_cast<int>(death);
        }
    }
    const auto exactSlots = detail::Maximum(exact, requirements.size(), preferred);
    out.matched = detail::Count(exactSlots);
    for (std::size_t slot = 0; slot < exactSlots.size(); ++slot) {
        const int death = exactSlots[slot];
        if (death < 0) continue;
        out.slots[slot] = {roulette::Passed, deaths[death].key, death};
        out.deaths[death].slot = static_cast<int>(slot);
        out.deaths[death].verdict = roulette::Passed;
    }

    const auto possibleSlots = detail::Maximum(possible, requirements.size(), exactSlots);
    if (detail::Count(possibleSlots) == deaths.size()) {
        out.pendingEvidence = out.matched < deaths.size();
        out.complete = out.matched == requirements.size() && deaths.size() == requirements.size();
        return out;
    }

    std::vector<bool> possibleAssigned(deaths.size(), false);
    for (int death : possibleSlots) if (death >= 0) possibleAssigned[death] = true;
    out.failure = Failure::NoRemainingMatch;
    for (std::size_t death = 0; death < deaths.size(); ++death) {
        if (possibleAssigned[death]) continue;
        const auto diagnostic = detail::Diagnostic(deaths[death], requirements);
        out.deaths[death].verdict = diagnostic == roulette::Passed ? roulette::WrongWeapon : diagnostic;
        if (out.failureDeathKey.empty()) {
            out.failureDeathKey = deaths[death].key;
            const bool anyPossible = std::any_of(possible[death].begin(), possible[death].end(), [](bool edge) { return edge; });
            if (!anyPossible) {
                if (diagnostic == roulette::WrongDisguise) out.failure = Failure::WrongDisguise;
                else if (diagnostic == roulette::Unattributed) out.failure = Failure::Unattributed;
                else if (diagnostic == roulette::WrongWeapon) out.failure = Failure::WrongWeapon;
            }
        }
    }
    return out;
}

inline std::vector<std::string> SlotDeathKeys(const Result& result) {
    std::vector<std::string> keys;
    for (const auto& slot : result.slots) keys.push_back(slot.deathKey);
    return keys;
}
}
