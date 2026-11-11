#ifndef HITMAN_ROULETTE_EVIDENCE_SETTLEMENT_HPP
#define HITMAN_ROULETTE_EVIDENCE_SETTLEMENT_HPP

#include <cstdint>
#include "rules.hpp"

namespace roulette {

inline constexpr std::uint64_t EvidenceGraceMs = 10000;

// Some native lethal actions report death before their finishing animation
// records the weapon. Only missing attribution receives grace; known evidence
// is decisive immediately. Age must be measured from this target's first dead
// observation and cleared on a new mission, reroll, or save restoration.
inline Verdict Settle(Verdict immediate, std::uint64_t ageMs) {
    return immediate == Unattributed && ageMs < EvidenceGraceMs ? Pending : immediate;
}

} // namespace roulette
#endif
