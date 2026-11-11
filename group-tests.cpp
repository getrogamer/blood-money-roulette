#include "group_requirements.hpp"
#include <cstdlib>
#include <iostream>
#include <set>

namespace group = roulette_group;
static unsigned checks = 0;
static void Check(bool condition, const char* message) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
static group::Requirement Weapon(int type, const char* outfit = "Suit") {
    return {type, false, outfit};
}
static group::Requirement Accident(const char* outfit = "Suit") {
    return {-1000, true, outfit};
}
static group::ObservedDeath Kill(const char* key, int weapon, const char* outfit = "Suit", bool accident = false) {
    group::ObservedDeath d;
    d.key = key; d.dead = true; d.ageMs = 0;
    d.evidence.hasWeapon = true; d.evidence.weapon = weapon;
    d.evidence.weaponOutfit = outfit; d.evidence.hasDeath = true;
    d.evidence.deathOutfit = outfit; d.evidence.accidentKnown = true; d.evidence.accident = accident;
    return d;
}
static group::ObservedDeath Missing(const char* key, const char* outfit = "Suit", std::uint64_t age = 0) {
    auto d = Kill(key, -1, outfit);
    d.evidence.hasWeapon = false; d.ageMs = age;
    return d;
}
static void UniqueProof(const group::Result& r) {
    std::set<std::string> seen;
    std::size_t matched = 0;
    for (std::size_t slot = 0; slot < r.slots.size(); ++slot) {
        const auto& s = r.slots[slot];
        if (s.verdict != roulette::Passed) {
            Check(s.deathKey.empty() && s.deathIndex == -1, "unpassed row cannot claim evidence");
            continue;
        }
        ++matched;
        Check(!s.deathKey.empty() && seen.insert(s.deathKey).second, "one physical death consumes at most one row");
        Check(s.deathIndex >= 0 && static_cast<std::size_t>(s.deathIndex) < r.deaths.size(), "proof index in bounds");
        const auto& d = r.deaths[s.deathIndex];
        Check(d.key == s.deathKey && d.slot == static_cast<int>(slot) && d.verdict == roulette::Passed,
              "slot and death results agree");
    }
    Check(matched == r.matched, "matched count agrees with proof rows");
}

static void RegressionTests() {
    const std::vector<group::Requirement> requirements{Weapon(38), Weapon(2, "Sailor"), Accident()};
    auto empty = group::Match(requirements, {});
    Check(!empty.complete && !empty.pendingEvidence && empty.failure == group::Failure::None,
          "living gang starts with pending rows and no failure");
    UniqueProof(empty);

    // Physical actor 6 may satisfy rule 1. Names/physical positions never enter
    // matching; Skip is a separate target and must be excluded by the caller.
    auto wire = Kill("native-ref:gang6", 38);
    auto one = group::Match(requirements, {wire});
    Check(one.failure == group::Failure::None && one.slots[0].deathKey == wire.key && one.matched == 1,
          "any member can satisfy any compatible rule");
    UniqueProof(one);
    auto repeated = group::Match(requirements, {wire}, group::SlotDeathKeys(one));
    Check(repeated.matched == 1 && repeated.slots[0].deathKey == wire.key, "repeated frame never consumes a second row");

    const std::vector<group::Requirement> duplicateRules{Weapon(38), Weapon(38)};
    auto duplicateDeath = group::Match(duplicateRules, {wire, wire});
    Check(duplicateDeath.deaths.size() == 1 && duplicateDeath.matched == 1 && !duplicateDeath.complete,
          "duplicate callback for one actor cannot satisfy duplicate rows");
    auto anotherWire = Kill("native-ref:gang1", 38);
    auto duplicatePass = group::Match(duplicateRules, {wire, anotherWire}, group::SlotDeathKeys(duplicateDeath));
    Check(duplicatePass.complete && duplicatePass.matched == 2 && duplicatePass.slots[0].deathKey == wire.key,
          "two distinct deaths satisfy identical requirements with stable first link");
    UniqueProof(duplicatePass);

    // Greedy matching would consume the mine row with dualProof, then reject
    // ordinaryMine. The full matcher must move dualProof to the accident row.
    const std::vector<group::Requirement> overlapping{Weapon(8), Accident()};
    const auto dualProof = Kill("blast-accident", 8, "Suit", true);
    const auto ordinaryMine = Kill("ordinary-mine", 8);
    const auto first = group::Match(overlapping, {dualProof});
    Check(first.slots[0].deathKey == dualProof.key, "initial ambiguous kill uses first free compatible row");
    const auto reassigned = group::Match(overlapping, {dualProof, ordinaryMine}, group::SlotDeathKeys(first));
    Check(reassigned.complete && reassigned.failure == group::Failure::None,
          "augmenting match prevents greedy accident/weapon false failure");
    Check(reassigned.slots[0].deathKey == ordinaryMine.key && reassigned.slots[1].deathKey == dualProof.key,
          "prior row may move while unique proofs remain valid");
    UniqueProof(reassigned);
    const auto reverse = group::Match(overlapping, {ordinaryMine, dualProof});
    Check(reverse.complete, "simultaneous death order does not change success");
    UniqueProof(reverse);

    std::vector<group::Requirement> six;
    std::vector<group::ObservedDeath> sixDeaths;
    for (int i = 0; i < 6; ++i) {
        six.push_back(Weapon(38, i % 2 ? "Sailor" : "Suit"));
        const auto key = "gang:" + std::to_string(6 - i);
        sixDeaths.push_back(Kill(key.c_str(), 38, i % 2 ? "Sailor" : "Suit"));
    }
    const auto simultaneous = group::Match(six, sixDeaths);
    Check(simultaneous.complete && simultaneous.matched == 6, "six simultaneous correct deaths complete six rules");
    UniqueProof(simultaneous);
    std::reverse(sixDeaths.begin(), sixDeaths.end());
    const auto shuffled = group::Match(six, sixDeaths, group::SlotDeathKeys(simultaneous));
    Check(group::SlotDeathKeys(shuffled) == group::SlotDeathKeys(simultaneous), "input reordering preserves still-valid slot proofs");

    const auto missing = Missing("late-wire", "Suit", 9999);
    const auto waiting = group::Match({Weapon(38), Weapon(2, "Sailor")},
                                     {missing, Kill("gun", 2, "Sailor")});
    Check(waiting.failure == group::Failure::None && waiting.pendingEvidence && waiting.matched == 1,
          "missing weapon during grace waits while another death passes");
    Check(waiting.deaths[0].verdict == roulette::Pending && waiting.slots[0].verdict == roulette::Pending,
          "optimistic matching cannot pass a row");
    UniqueProof(waiting);
    const auto arrived = group::Match({Weapon(38), Weapon(2, "Sailor")},
                                     {Kill("late-wire", 38), Kill("gun", 2, "Sailor")}, group::SlotDeathKeys(waiting));
    Check(arrived.complete, "delayed evidence consumes remaining compatible rule");
    const auto expired = group::Match({Weapon(38)}, {Missing("late-wire", "Suit", 10000)});
    Check(expired.failure == group::Failure::Unattributed && !expired.complete, "grace expires exactly at ten seconds");
    const auto mixedExpired = group::Match({Weapon(38, "Sailor"), Weapon(2, "Suit")},
                                          {Missing("late-wire", "Suit", 10000)});
    Check(mixedExpired.failure == group::Failure::Unattributed,
          "wrong outfit for one row cannot hide missing method proof for a compatible outfit row");

    auto lateAccident = Kill("late-accident", 8);
    lateAccident.evidence.accidentKnown = false;
    const auto pendingAccident = group::Match(overlapping, {ordinaryMine, lateAccident});
    Check(pendingAccident.failure == group::Failure::None && pendingAccident.pendingEvidence,
          "unreadable accident flag leaves a possible unique match during grace");
    lateAccident.evidence.accidentKnown = true; lateAccident.evidence.accident = true;
    Check(group::Match(overlapping, {ordinaryMine, lateAccident}).complete, "late accident proof completes reassigned matching");

    const auto badMethod = group::Match({Weapon(38)}, {Kill("wrong-method", 2)});
    Check(badMethod.failure == group::Failure::WrongWeapon, "known incompatible method fails immediately");
    const auto badOutfit = group::Match({Weapon(38)}, {Kill("wrong-outfit", 38, "Sailor")});
    Check(badOutfit.failure == group::Failure::WrongDisguise, "correct method wrong outfit fails immediately");
    const auto missingBadOutfit = group::Match({Weapon(38)}, {Missing("wrong-outfit", "Sailor")});
    Check(missingBadOutfit.failure == group::Failure::WrongDisguise, "late weapon cannot repair observed wrong death outfit");
    auto triggerOutfit = Kill("changed-clothes", 38, "Sailor");
    triggerOutfit.evidence.weaponOutfit = "Suit";
    Check(group::Match({Weapon(38)}, {triggerOutfit}).failure == group::Failure::WrongDisguise,
          "death outfit takes precedence over trigger outfit");

    const auto exhausted = group::Match({Weapon(38), Weapon(2)}, {wire, anotherWire});
    Check(exhausted.failure == group::Failure::NoRemainingMatch,
          "two individually valid wire deaths cannot both consume one wire row");
    const auto pendingConflict = group::Match({Weapon(38, "Suit"), Weapon(2, "Sailor")},
                                            {Missing("a"), Missing("b")});
    Check(pendingConflict.failure == group::Failure::NoRemainingMatch,
          "pending deaths must also have distinct possible rows");
    const auto extra = group::Match({Weapon(38)}, {wire, anotherWire});
    Check(extra.failure == group::Failure::NoRemainingMatch && !extra.complete, "extra unique kill cannot consume an exhausted group");

    auto living = wire; living.dead = false;
    Check(group::Match({Weapon(38)}, {living}).matched == 0, "living actor never consumes a row despite recorded event");
    const auto restored = group::Match({Weapon(38)}, {living}, {wire.key});
    Check(restored.matched == 0 && !restored.complete, "stale prior pass after revival is not proof");
    const auto stalePreference = group::Match(overlapping, {ordinaryMine, dualProof}, {"absent", "absent"});
    Check(stalePreference.complete, "invalid prior keys do not prevent full matching");
    UniqueProof(stalePreference);

    auto noKey = wire; noKey.key.clear();
    Check(group::Match({Weapon(38)}, {noKey}).failure == group::Failure::InvalidInput, "dead actor without identity fails closed");
    auto contradictory = wire; contradictory.evidence.weapon = 2;
    Check(group::Match({Weapon(38)}, {wire, contradictory}).failure == group::Failure::InvalidInput,
          "conflicting duplicate identity does not invent combined proof");
    Check(group::Match({}, {}).failure == group::Failure::InvalidInput, "empty requirement group fails closed");
    Check(group::Match({Weapon(38, "")}, {}).failure == group::Failure::InvalidInput,
          "requirement without disguise identity fails closed");
    Check(group::Match({Weapon(-1)}, {}).failure == group::Failure::InvalidInput,
          "requirement without weapon identity fails closed");
    Check(group::Match(std::vector<group::Requirement>(7, Weapon(38)), {}).failure == group::Failure::InvalidInput,
          "oversized requirement group fails closed");
}

static unsigned BruteForce(const group::detail::Graph& graph, std::size_t death, unsigned used) {
    if (death == graph.size()) return 0;
    unsigned best = BruteForce(graph, death + 1, used);
    for (unsigned slot = 0; slot < graph[death].size(); ++slot)
        if (graph[death][slot] && !(used & (1u << slot)))
            best = std::max(best, 1u + BruteForce(graph, death + 1, used | (1u << slot)));
    return best;
}

static void ExhaustiveMatchingTests() {
    // Every possible 3x3 compatibility graph, checked against independent
    // exhaustive enumeration, with valid, conflicting and stale preferences.
    for (unsigned bits = 0; bits < 512; ++bits) {
        group::detail::Graph graph(3, std::vector<bool>(3));
        for (unsigned d = 0; d < 3; ++d)
            for (unsigned s = 0; s < 3; ++s) graph[d][s] = (bits & (1u << (d * 3 + s))) != 0;
        const auto expected = BruteForce(graph, 0, 0);
        for (const std::vector<int>& prior : {std::vector<int>{}, {0, 1, 2}, {2, 0, 1}, {0, 0, 99}}) {
            const auto matched = group::detail::Maximum(graph, 3, prior);
            Check(group::detail::Count(matched) == expected, "maximum matching agrees with exhaustive oracle");
            std::set<int> assigned;
            for (unsigned slot = 0; slot < matched.size(); ++slot) {
                if (matched[slot] < 0) continue;
                Check(assigned.insert(matched[slot]).second && graph[matched[slot]][slot],
                      "exhaustive match contains only unique valid evidence links");
            }
        }
    }
}

int main() {
    RegressionTests();
    ExhaustiveMatchingTests();
    std::cout << "Group requirements: " << checks << " checks passed.\n";
}
