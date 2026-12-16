#ifndef HITMAN_ROULETTE_ROGUELIKE_STATE_HPP
#define HITMAN_ROULETTE_ROGUELIKE_STATE_HPP

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <limits>
#include <string_view>

namespace roulette_rogue {

inline constexpr int NoMission = -1;
inline constexpr std::array<int, 11> RegularMissions{{1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12}};
using Score = std::uint32_t;
inline Score ParseBestScore(std::string_view text) {
    constexpr auto whitespace = " \t\r\n\f\v";
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) return 0;
    const char* end = text.data() + text.find_last_not_of(whitespace) + 1;
    Score value = 0;
    const auto result = std::from_chars(text.data() + first, end, value);
    return result.ec == std::errc{} && result.ptr == end ? value : 0;
}

enum class Phase { Inactive, Loading, Playing, AwaitingNext };

struct Award {
    bool accepted = false;
    unsigned points = 0;
    Score score = 0;
    Score best = 0;
};

inline bool IsRegularMission(int mission) {
    return std::find(RegularMissions.begin(), RegularMissions.end(), mission) != RegularMissions.end();
}

// Pure run state: no native calls, clocks, file access, or internal randomness.
// The caller supplies random values, starts the requested mission, and calls
// MissionStarted only after its actual main scene is ready. Persist Best() in
// the host integration whenever it rises; an invalid/missing save starts at 0.
class RunState {
public:
    explicit RunState(roulette_rogue::Score savedBest = 0) : best_(savedBest) {}

    bool Active() const { return phase_ != Phase::Inactive; }
    bool CanReroll() const { return !Active(); } // Host also applies normal pre-kill restrictions.
    Phase GetPhase() const { return phase_; }
    roulette_rogue::Score Score() const { return score_; }
    roulette_rogue::Score Best() const { return best_; }
    unsigned LastAward() const { return lastAward_; }
    int CurrentMission() const { return currentMission_; }
    int RequestedMission() const { return phase_ == Phase::Loading ? requestedMission_ : NoMission; }
    std::uint64_t MissionSerial() const { return missionSerial_; }

    // Ctrl+F9 while a run is active is deliberately a no-op. It must not reset
    // the score or request a new scene, otherwise it would bypass locked rolls.
    int Start(std::uint32_t randomValue) {
        if (Active()) return NoMission;
        score_ = 0;
        lastAward_ = 0;
        return RequestMission(randomValue);
    }

    bool MissionStarted(int mission) {
        if (phase_ != Phase::Loading || mission != requestedMission_ || !IsRegularMission(mission)) return false;
        currentMission_ = mission;
        requestedMission_ = NoMission;
        phase_ = Phase::Playing;
        return true;
    }

    // The native integration calls this only for a verified roulette success,
    // with the native Silent Assassin result. Five is the TOTAL SA award.
    // Optional serial guards an asynchronously retained completion callback.
    Award Complete(int mission, bool silentAssassin, std::uint64_t serial = 0) {
        if (phase_ != Phase::Playing || mission != currentMission_ ||
            (serial != 0 && serial != missionSerial_)) return {false, 0, score_, best_};
        const unsigned points = silentAssassin ? 5u : 1u;
        const auto maximum = std::numeric_limits<roulette_rogue::Score>::max();
        score_ = score_ > maximum - points ? maximum : score_ + points;
        best_ = std::max(best_, score_);
        lastAward_ = points;
        phase_ = Phase::AwaitingNext;
        return {true, points, score_, best_};
    }

    // Only one next-mission request is emitted per accepted completion. The
    // native host decides when its results screen/scene transition is safe.
    int Next(std::uint32_t randomValue) {
        return phase_ == Phase::AwaitingNext ? RequestMission(randomValue) : NoMission;
    }

    // Native failure, player death, abandoned mission, or a manual scene change
    // while Playing all end the run. Best survives; the current score does not.
    void Fail() {
        score_ = 0;
        lastAward_ = 0;
        currentMission_ = NoMission;
        requestedMission_ = NoMission;
        phase_ = Phase::Inactive;
    }
    void Death() { Fail(); }

private:
    int RequestMission(std::uint32_t randomValue) {
        std::array<int, RegularMissions.size()> choices{};
        std::size_t count = 0;
        for (int mission : RegularMissions)
            if (mission != lastSelectedMission_) choices[count++] = mission;
        // Eleven regular missions guarantee at least ten choices.
        requestedMission_ = choices[static_cast<std::size_t>(randomValue) % count];
        lastSelectedMission_ = requestedMission_;
        currentMission_ = NoMission;
        phase_ = Phase::Loading;
        ++missionSerial_;
        if (missionSerial_ == 0) ++missionSerial_; // 0 is the unchecked serial sentinel.
        return requestedMission_;
    }

    Phase phase_ = Phase::Inactive;
    roulette_rogue::Score score_ = 0;
    roulette_rogue::Score best_ = 0;
    unsigned lastAward_ = 0;
    int currentMission_ = NoMission;
    int requestedMission_ = NoMission;
    int lastSelectedMission_ = NoMission;
    std::uint64_t missionSerial_ = 0;
};

} // namespace roulette_rogue
#endif
