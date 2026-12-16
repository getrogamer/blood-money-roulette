#include "roguelike_state.hpp"
#include <iostream>
#include <limits>
#include <set>

namespace {
int checks = 0;
int failures = 0;
void Expect(const char* label, bool result) {
    ++checks;
    if (!result) { ++failures; std::cerr << "FAIL: " << label << '\n'; }
}
}

int main() {
    using namespace roulette_rogue;
    Expect("decimal score with Windows newline", ParseBestScore(" 51\r\n") == 51);
    Expect("maximum score", ParseBestScore("4294967295") == 4294967295u);
    Expect("overflow rejected", ParseBestScore("4294967296") == 0);
    Expect("negative unsigned wrap rejected", ParseBestScore("-18446744073709551615") == 0);
    Expect("trailing data rejected", ParseBestScore("25\n12") == 0);
    Expect("empty file", ParseBestScore("") == 0);
    Expect("embedded null rejected", ParseBestScore(std::string_view("2\0x",3)) == 0);
    RunState run(12);
    Expect("saved best loaded with inactive zero-score run", !run.Active() && run.Score() == 0 && run.Best() == 12);
    Expect("normal roulette may reroll when rogue inactive", run.CanReroll());
    Expect("inactive completion rejected", !run.Complete(1, true).accepted);
    Expect("inactive next request rejected", run.Next(0) == NoMission);
    Expect("unsolicited scene cannot start inactive run", !run.MissionStarted(1));

    const int first = run.Start(0);
    const auto firstSerial = run.MissionSerial();
    Expect("start requests a regular mission and enters loading", first == 1 && run.GetPhase() == Phase::Loading);
    Expect("start retains saved best and clears current score", run.Score() == 0 && run.Best() == 12);
    Expect("loading run locks reroll", !run.CanReroll());
    Expect("repeated start cannot change pending mission", run.Start(9) == NoMission && run.RequestedMission() == first && run.MissionSerial() == firstSerial);
    Expect("completion before requested scene starts rejected", !run.Complete(first, true).accepted);
    Expect("wrong scene does not satisfy transition", !run.MissionStarted(2) && run.GetPhase() == Phase::Loading);
    Expect("tutorial cannot satisfy transition", !run.MissionStarted(0));
    Expect("finale cannot satisfy transition", !run.MissionStarted(13));
    Expect("hideout cannot satisfy transition", !run.MissionStarted(7));
    Expect("matching requested scene starts play", run.MissionStarted(first) && run.GetPhase() == Phase::Playing);
    Expect("duplicate scene start does not reset run", !run.MissionStarted(first));
    Expect("playing run locks reroll", !run.CanReroll());
    Expect("next cannot skip a live mission", run.Next(1) == NoMission);
    Expect("wrong-mission callback cannot award", !run.Complete(2, true).accepted && run.Score() == 0);

    auto ordinary = run.Complete(first, false, firstSerial);
    Expect("ordinary completion awards exactly one", ordinary.accepted && ordinary.points == 1 && ordinary.score == 1);
    Expect("completion preserves a larger saved best", run.Best() == 12 && ordinary.best == 12);
    Expect("completion awaits a new transition", run.GetPhase() == Phase::AwaitingNext && run.LastAward() == 1);
    Expect("duplicate completion does not award twice", !run.Complete(first, true).accepted && run.Score() == 1 && run.LastAward() == 1);
    Expect("completed active run still locks reroll", !run.CanReroll());
    Expect("F9 after success cannot reset score or reroll", run.Start(4) == NoMission && run.Score() == 1);

    const int second = run.Next(0);
    const auto secondSerial = run.MissionSerial();
    Expect("next mission avoids immediate repetition", second == 2 && second != first);
    Expect("transition advances serial and keeps earned points", secondSerial != firstSerial && run.Score() == 1);
    Expect("duplicate transition request does not change selected mission", run.Next(7) == NoMission && run.RequestedMission() == second);
    Expect("old completion during loading does not award", !run.Complete(first, true).accepted && run.Score() == 1);
    Expect("second requested mission starts", run.MissionStarted(second));
    Expect("stale serial rejected even for current mission", !run.Complete(second, true, firstSerial).accepted && run.Score() == 1);
    auto sa = run.Complete(second, true, secondSerial);
    Expect("Silent Assassin awards five total, not six", sa.accepted && sa.points == 5 && run.Score() == 6);
    Expect("SA award exposed for results display", run.LastAward() == 5);
    Expect("duplicate SA cannot award again", !run.Complete(second, true).accepted && run.Score() == 6);

    run.Fail();
    Expect("failure stops run and loses entire current score", !run.Active() && run.Score() == 0);
    Expect("failure preserves best and clears transition", run.Best() == 12 && run.RequestedMission() == NoMission && run.CurrentMission() == NoMission);
    Expect("failure clears last award and permits normal rerolls", run.LastAward() == 0 && run.CanReroll());
    Expect("late completion after failure rejected", !run.Complete(second, true).accepted && run.Score() == 0);
    Expect("new run may start after failure", run.Start(0) != NoMission && run.Score() == 0 && run.Best() == 12);
    run.Death();
    Expect("death during loading cancels run", !run.Active() && run.Score() == 0 && run.Best() == 12);
    run.Fail();
    Expect("duplicate failure is harmless", !run.Active() && run.Best() == 12);

    RunState high;
    int mission = high.Start(4);
    Expect("fresh best begins at zero", high.Best() == 0);
    Expect("fresh mission starts", high.MissionStarted(mission));
    Expect("first award raises best immediately", high.Complete(mission, true).accepted && high.Score() == 5 && high.Best() == 5);
    mission = high.Next(9);
    Expect("second fresh mission starts", high.MissionStarted(mission));
    Expect("ordinary result adds one to streak and best", high.Complete(mission, false).accepted && high.Score() == 6 && high.Best() == 6);
    high.Death();
    Expect("death after earned points loses score but keeps peak", high.Score() == 0 && high.Best() == 6 && !high.Active());
    const auto resumedBest = high.Best();
    RunState persisted(resumedBest);
    Expect("host can persist and reload best independently", persisted.Score() == 0 && persisted.Best() == 6 && !persisted.Active());

    std::set<int> selected;
    bool startPoolValid = true;
    for (std::uint32_t value = 0; value < 110; ++value) {
        RunState candidate;
        int chosen = candidate.Start(value);
        selected.insert(chosen);
        startPoolValid &= IsRegularMission(chosen) && chosen != 0 && chosen != 7 && chosen != 13;
    }
    Expect("selection excludes tutorial finale and hideout for every residue", startPoolValid);
    Expect("every regular mission can be selected", selected == std::set<int>(RegularMissions.begin(), RegularMissions.end()));
    RunState cycle;
    mission = cycle.Start(std::numeric_limits<std::uint32_t>::max());
    bool transitionsValid = IsRegularMission(mission);
    for (unsigned index = 0; index < 500; ++index) {
        const int previous = mission;
        transitionsValid &= cycle.MissionStarted(mission);
        transitionsValid &= cycle.Complete(mission, false).accepted;
        mission = cycle.Next(index * 7919u);
        transitionsValid &= IsRegularMission(mission) && mission != previous;
    }
    Expect("long deterministic sequence never repeats immediately or leaves pool", transitionsValid && cycle.Score() == 500 && cycle.Best() == 500);

    if (failures) return 1;
    std::cout << "PASS: all " << checks << " roguelike state checks\n";
    return 0;
}
