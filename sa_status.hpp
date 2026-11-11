#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

// Read-only interpretation of the supported Steam x86 build. See sa-evidence.md.
// These APIs never modify native statistics or call a native iterator.
namespace RouletteSA {

inline constexpr std::uintptr_t StatsAddress = 0x009B2538u;
inline constexpr std::uintptr_t RatingAddress = 0x006CFE80u;
inline constexpr std::uintptr_t SpecialRatingAddress = 0x006D0130u;
inline constexpr std::uintptr_t StatsResetSignatureAddress = 0x006ABC69u;
inline constexpr std::uint8_t StatsResetSignature[] = {
    0xBF,0x38,0x25,0x9B,0x00,0xF3,0xAB,0xB8,0x02,0x00,0x00,0x00,0x5F
};
inline constexpr std::uint8_t RatingSignature[] = {
    0x83,0xEC,0x08,0x56,0x8B,0x74,0x24,0x10,0x8B,0x86,0xC8,0x00,0x00,0x00,
    0x83,0xF8,0x22,0x72,0x05,0xB8,0x21,0x00,0x00,0x00
};
inline constexpr std::uint8_t SpecialRatingSignature[] = {
    0x55,0x8B,0xEC,0x83,0xE4,0xF8,0x83,0xEC,0x14,0xA1,0x3C,0xF8,0x81,0x00,
    0x53,0x56,0x8B,0x75,0x08,0x57,0x8B,0xB8,0x48,0x0A,0x00,0x00
};

enum Offset : std::size_t {
    Rating1 = 0x04, Rating0 = 0x08, SpecialRating = 0x0C,
    ShotsFired = 0x1C, AccidentKills = 0x34, Alarms = 0x38, Witnesses = 0x3C,
    EnemiesKilled = 0x40, EnemiesWounded = 0x48,
    PoliceKilled = 0x50, PoliceWounded = 0x54,
    InnocentsKilled = 0x58, InnocentsWounded = 0x5C,
    TargetsKilled = 0x6C, NoisyShots = 0x84, SuitLeft = 0xA4,
    FriskFailed = 0xC8, BodiesFound = 0xD0, TargetBodiesFound = 0xD4,
    UnconsciousBodiesFound = 0xD8, CoverBlown = 0xDC,
    CameraCaught = 0xEC, CustomWeaponsLeft = 0xF4
};

struct Stats {
    bool valid = false;
    std::array<std::uint32_t, 0x10C / 4> words{};
    std::uint32_t Get(Offset offset) const { return words[std::size_t(offset) / 4]; }
    void Set(Offset offset, std::uint32_t value) { words[std::size_t(offset) / 4] = value; }
};

// ReaderBytes: bool(uintptr_t address, void* destination, size_t bytes).
// Call only after the signatures above have been checked in the running module.
template<class ReaderBytes>
Stats ReadStats(std::uintptr_t address, ReaderBytes read) {
    Stats out;
    if (address < 0x10000u || address > 0xFFFFFFFFu - sizeof(out.words)) return out;
    out.valid = read(address, out.words.data(), sizeof(out.words));
    return out;
}

struct LiveInputs {
    int difficulty = -1;         // gameData+0x6664; 0 Rookie .. 3 Professional.
    int witnesses = -1;          // Derived live; native stats+3C is exit-only.
    int suitLeft = -1;           // player+FD0 != player+FD4; -1 means unknown.
    int customWeaponsLeft = -1;  // Native +F4 is exit-only; never trust it live.
};

enum class State { Unknown, Possible, AtRisk, Lost };
struct Assessment {
    State state = State::Unknown;
    std::string reason = "Waiting for mission statistics";
};

inline Assessment AssessLive(const Stats& s, const LiveInputs& live) {
    if (!s.valid || live.difficulty < 0 || live.difficulty > 3) return {};

    // Every corresponding native weight is strictly positive. Native counters
    // already exclude target/accident cases as appropriate; do not subtract
    // AccidentKills or count every death/body/shot independently.
    if (s.Get(InnocentsKilled) || s.Get(EnemiesKilled) || s.Get(PoliceKilled))
        return {State::Lost, "Non-target kill recorded"};
    if (s.Get(InnocentsWounded) || s.Get(EnemiesWounded) || s.Get(PoliceWounded))
        return {State::Lost, "Non-target wounded"};
    if (s.Get(FriskFailed)) return {State::Lost, "Frisk failed"};
    if (s.Get(CoverBlown)) return {State::Lost, "Cover blown"};
    if (s.Get(BodiesFound) || (live.difficulty > 1 && s.Get(TargetBodiesFound)))
        return {State::Lost, "Body found"};
    if (s.Get(UnconsciousBodiesFound)) return {State::Lost, "Unconscious body found"};

    if (s.Get(CameraCaught)) return {State::AtRisk, "Recover the camera tape"};
    if (live.witnesses > 0) return {State::AtRisk, "Living witnesses: " + std::to_string(live.witnesses)};
    if (live.difficulty == 3 && live.suitLeft > 0)
        return {State::AtRisk, "Recover your suit before exiting"};
    if (live.difficulty == 3 && live.customWeaponsLeft > 0)
        return {State::AtRisk, "Recover agency weapons before exiting"};
    if (live.witnesses < 0) return {State::Unknown, "Witness check unavailable"};
    if (live.difficulty == 3 && (live.suitLeft < 0 || live.customWeaponsLeft < 0))
        return {State::Possible, "Clean so far; suit and weapons checked at exit"};
    return {State::Possible, "Clean so far; confirmed at mission end"};
}

struct FinalResult { bool known = false; bool silentAssassin = false; };

// `calculationFinished` MUST come from this mission's native completion call,
// never a zero-filled live stats block. At a post-SpecialRating detour, pass its
// return value because the caller has not yet assigned native stats+0C.
inline FinalResult Final(const Stats& s, bool calculationFinished, int specialOverride = -1) {
    if (!calculationFinished || !s.valid) return {};
    const auto special = specialOverride >= 0 ? std::uint32_t(specialOverride) : s.Get(SpecialRating);
    if (s.Get(Rating0) > 6 || s.Get(Rating1) > 6 || special > 20) return {};
    return {true, s.Get(Rating0) == 0 && s.Get(Rating1) == 0 && special == 0};
}

inline bool PlausiblePointer(std::uintptr_t p) { return p >= 0x10000u && p <= 0xFFFFFF00u && (p & 3u) == 0; }

// Read-only equivalent of the native witness loop in MissionCompleted2.
// REFTAB32 at level+474 stores ZREFs in 32-slot blocks; dead witnesses do not
// count, but unconscious living witnesses DO. Return -1 if incomplete/unsafe.
// Read32/Read8: bool(uintptr_t, uint32_t& / uint8_t&); ResolveRef: uintptr_t(uint32_t).
template<class Read32, class Read8, class ResolveRef>
int ReadLiveWitnesses(std::uintptr_t level, Read32 read32, Read8 read8, ResolveRef resolve) {
    if (!PlausiblePointer(level) || level > 0xFFFFFFFFu - 0x500u) return -1;
    const auto table = level + 0x474u;
    std::uint32_t vtable = 0, first = 0, last = 0, capacity = 0, count = 0, stride = 0;
    if (!read32(table, vtable) || vtable != 0x755ADCu ||
        !read32(table + 4, first) || !read32(table + 8, last) ||
        !read32(table + 0x10, capacity) || !read32(table + 0x14, count) ||
        !read32(table + 0x18, stride) || capacity != 32 || stride != 1 || count > 512) return -1;
    if (!first) return count == 0 && !last ? 0 : -1;
    if (!PlausiblePointer(first) || !PlausiblePointer(last)) return -1;
    std::uint32_t finalUsed = 0;
    if (!read32(last + 8, finalUsed) || finalUsed > capacity) return -1;
    std::array<std::uint32_t, 17> visited{};
    std::uint32_t block = first, seen = 0;
    unsigned blocks = 0;
    int alive = 0;
    while (block) {
        if (!PlausiblePointer(block) || blocks == visited.size()) return -1;
        for (unsigned i = 0; i < blocks; ++i) if (visited[i] == block) return -1;
        visited[blocks++] = block;
        const auto used = block == last ? finalUsed : capacity;
        if (seen + used > count) return -1;
        for (std::uint32_t i = 0; i < used; ++i) {
            std::uint32_t ref = 0;
            if (!read32(block + 0x10u + i * 4u, ref) || !ref) return -1;
            const auto actor = resolve(ref);
            std::uint8_t state = 0;
            if (!PlausiblePointer(actor) || actor > 0xFFFFFFFFu - 0x5E3u ||
                !read8(actor + 0x5E2u, state) || state > 3) return -1;
            if (state != 0) ++alive;
        }
        seen += used;
        std::uint32_t next = 0;
        if (!read32(block + 4, next)) return -1;
        if (block == last) return next == 0 && seen == count ? alive : -1;
        block = next;
    }
    return -1;
}

} // namespace RouletteSA
