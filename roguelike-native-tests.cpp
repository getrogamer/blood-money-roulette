#include "roguelike_native.hpp"
#include "roguelike_state.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace {
int checks = 0;
int failures = 0;
void Expect(const std::string& label, bool result) {
    ++checks;
    if (!result) { ++failures; std::cerr << "FAIL: " << label << '\n'; }
}

void CheckWhitelist() {
    using namespace roulette_native;
    const std::set<std::string> expected{
        "M01", "M02", "M03", "M04", "M05", "M06", "M08", "M09", "M10", "M11", "M12"};
    std::set<std::string> actualIds, actualPaths;
    for (const auto& mission : NativeRegularMissions) {
        actualIds.insert(mission.id);
        actualPaths.insert(mission.mainScene);
        const std::string expectedPath = std::string(mission.id) + "/" + mission.id + "_main.gms";
        Expect(std::string(mission.id) + " maps to its own main scene", expectedPath == mission.mainScene);
        const int missionNumber = std::stoi(std::string(mission.id).substr(1));
        Expect(std::string(mission.id) + " belongs to roguelike's mission pool",
               roulette_rogue::IsRegularMission(missionNumber));
    }
    Expect("native mission IDs exactly cover the eleven regular missions", actualIds == expected);
    Expect("native paths contain no duplicates", actualPaths.size() == 11);
    Expect("native mission entries contain no duplicates", std::size(NativeRegularMissions) == 11);
    Expect("restart retains the same scene across engine path formats",
           NativeScenePathMatches("SCENES\\M11\\M11_main.gms", "m11/m11_main"));
    Expect("different missions have different rolls",
           !NativeScenePathMatches("M11/M11_main.gms", "SCENES\\M12\\M12_main.gms"));
    Expect("preparation is distinct from gameplay",
           !NativeScenePathMatches("M11/M11_Premission", "M11/M11_main.gms"));

    // These all return before accessing native memory or calling native code.
    const char* rejected[] = {
        nullptr, "", "M00/M00_main.gms", "M13/M13_main.gms",
        "hideout/hideout_main.gms", "M07/M07_main.gms",
        "M01", "M01/M01_Premission", "M01/M01_briefing.gms",
        "M01/M02_main.gms", "../M01/M01_main.gms",
        "M01/M01_main.gms/extra", "M01/M01_main.gms ",
        "NextScene", "CurrentScene", "PreviousScene"
    };
    for (const auto* candidate : rejected)
        Expect(std::string("unsafe/non-mission path rejected: ") + (candidate ? candidate : "<null>"),
               QueueMission(candidate) == QueueMissionResult::InvalidMission);
}

void CheckSafeSignatureReader() {
    using namespace roulette_native;
    const std::uint8_t expected[]{0x12,0x34,0x56,0x78};
    std::array<std::uint8_t, 4> matching{0x12,0x34,0x56,0x78};
    const auto before = matching;
    Expect("local readable signature matches",
           TransitionSignature(reinterpret_cast<std::uintptr_t>(matching.data()), expected));
    matching[2] ^= 1;
    Expect("one incorrect signature byte fails closed",
           !TransitionSignature(reinterpret_cast<std::uintptr_t>(matching.data()), expected));
    matching = before;
    Expect("null signature address fails closed", !TransitionSignature(0, expected));
    Expect("unreadable signature address fails closed", !TransitionSignature(1, expected));
    Expect("signature checking does not mutate memory", matching == before);
}

template<std::size_t N>
void CheckFixtureSignature(const std::vector<std::uint8_t>& dump,
                           std::uintptr_t address,
                           const std::uint8_t (&signature)[N], const char* name) {
    const auto first = std::search(dump.begin(), dump.end(), signature, signature + N);
    const bool found = first != dump.end();
    const bool unique = found &&
        std::search(first + 1, dump.end(), signature, signature + N) == dump.end();
    Expect(std::string(name) + " signature exists exactly once", unique);
    Expect(std::string(name) + " signature is at the declared Steam address",
           found && std::uintptr_t(first - dump.begin()) + 0x400000u == address);
}

void CheckOptionalFixture(const char* path) {
    using namespace roulette_native;
    if (!path) { std::cout << "Runtime fixture not supplied; static signature scan skipped.\n"; return; }
    std::ifstream in(path, std::ios::binary);
    if (!in) { std::cout << "Runtime fixture unavailable; static signature scan skipped.\n"; return; }
    const std::vector<std::uint8_t> dump{std::istreambuf_iterator<char>(in), {}};
    Expect("runtime fixture contains mapped native code", dump.size() >= 0x400000u);
    CheckFixtureSignature(dump, SceneDispatcherAddress, SceneDispatcherSignature, "scene dispatcher");
    CheckFixtureSignature(dump, SelectMissionAddress, SelectMissionSignature, "mission selector");
    CheckFixtureSignature(dump, EngineLoadSceneAddress, EngineLoadSceneSignature, "deferred load wrapper");
    CheckFixtureSignature(dump, EngineUnloadSceneAddress, EngineUnloadSceneSignature, "deferred unload wrapper");

    // Ensure the direct call/branch interpretation used by the helper remains
    // true, beyond merely finding a function prologue in the expected place.
    auto Read32 = [&](std::uintptr_t va) {
        std::uint32_t value = 0;
        const auto offset = va - 0x400000u;
        if (offset <= dump.size() && dump.size() - offset >= sizeof(value))
            std::memcpy(&value, dump.data() + offset, sizeof(value));
        return value;
    };
    Expect("native vtable still uses the deferred load wrapper", Read32(0x75FD34u + 0xA0u) == EngineLoadSceneAddress);
    Expect("native vtable still uses the deferred unload wrapper", Read32(0x75FD34u + 0x9Cu) == EngineUnloadSceneAddress);
    Expect("native current-scene getter remains separate from queued path", Read32(0x75FD34u + 0x44u) == 0x45A4D0u);
    Expect("native engine owns deferred scene change processing", Read32(0x75FD34u + 0x98u) == 0x45E320u);
}
} // namespace

int main(int argc, char** argv) {
    static_assert(sizeof(void*) == 4, "Compile these checks with the game's x86 compiler");
    CheckWhitelist();
    CheckSafeSignatureReader();
    CheckOptionalFixture(argc > 1 ? argv[1] : nullptr);
    std::cout << checks << " checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
