#include "roguelike_native.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace roulette_native;
namespace {
unsigned checks = 0;
void Check(bool okay, const char* message) {
    ++checks;
    if (!okay) { std::fprintf(stderr, "FAILED: %s\n", message); std::exit(1); }
}
struct FakeProfile {
    std::map<int, ProfileWeaponEntry> entries;
    int selectedCount = 0;
    int preparations = 0;
    int changes = 0;
    bool denySelection = false;
    void add(ProfileWeaponEntry entry) {
        entries[entry.type] = entry;
        selectedCount += entry.selected != 0;
    }
    bool find(int type, ProfileWeaponEntry& out) const {
        const auto item = entries.find(type);
        if (item == entries.end()) return false;
        out = item->second;
        return true;
    }
    bool select(int type) {
        if (denySelection || !entries.count(type)) return false;
        auto& entry = entries.at(type);
        if (!entry.selected) { ++selectedCount; ++changes; }
        entry.selected = 1;
        return true;
    }
    bool deselect(int type) {
        if (!entries.count(type)) return false;
        auto& entry = entries.at(type);
        if (entry.selected) { --selectedCount; ++changes; }
        entry.selected = 0;
        return true;
    }
    bool upsert(ProfileWeaponEntry item) {
        ++changes;
        const auto old = entries.find(item.type);
        if (old == entries.end()) { add(item); return true; }
        // Reproduce the unusual native existing-entry behavior at 6B0877:
        // count changes for the requested byte, but the old byte is retained.
        auto& existing = old->second;
        selectedCount += int(item.selected != 0) - int(existing.selected != 0);
        existing.ammunition = item.ammunition;
        std::memcpy(existing.upgrades, item.upgrades, sizeof(item.upgrades));
        return true;
    }
    void prepareEquipment() { ++preparations; }
    bool countConsistent() const {
        int actual = 0;
        for (const auto& pair : entries) actual += pair.second.selected != 0;
        return actual == selectedCount;
    }
};
ProfileWeaponEntry Single(bool selected, bool dual) {
    ProfileWeaponEntry item{};
    item.type = 2;
    item.ammunition = 18;
    item.upgrades[0] = 0x30248u | (dual ? 0x1000u : 0u);
    item.upgrades[1] = 0x12345678u;
    item.upgrades[2] = 0xA5A55A5Au;
    item.upgrades[3] = 0x87654321u;
    item.selected = selected;
    for (unsigned i = 0; i < sizeof(item.reserved); ++i) item.reserved[i] = 0x90u + i;
    return item;
}
bool SameUpgrades(const ProfileWeaponEntry& a, const ProfileWeaponEntry& b) {
    return std::memcmp(a.upgrades, b.upgrades, sizeof(a.upgrades)) == 0;
}
template<std::size_t N>
void SignatureFixture(const std::vector<std::uint8_t>& image, std::uintptr_t address,
                      const std::uint8_t (&signature)[N]) {
    const auto offset = address - 0x400000u;
    Check(offset + N <= image.size(), "signature lies in fixture");
    Check(std::memcmp(image.data() + offset, signature, N) == 0, "signature matches native function");
    std::size_t matches = 0;
    auto where = image.begin();
    while ((where = std::search(where, image.end(), std::begin(signature), std::end(signature))) != image.end()) {
        ++matches;
        ++where;
    }
    Check(matches == 1, "native function signature is unique");
}
}

int main(int argc, char** argv) {
    {
        FakeProfile profile;
        const auto original = Single(false, false);
        profile.add(original);
        ProfileWeaponEntry other{};
        other.type = 7; other.selected = 1; other.upgrades[0] = 0xFFFF;
        profile.add(other);
        LoadoutDiagnostics out{};
        Check(PrepareSilverballer(profile, out), "select existing single Silverballer");
        Check(out.selectedType == 2 && !out.failure, "single diagnostics");
        Check(profile.entries.at(2).selected, "single is equipped");
        Check(SameUpgrades(original, profile.entries.at(2)), "single four upgrade words retained");
        Check(std::memcmp(original.reserved, profile.entries.at(2).reserved, 7) == 0,
              "single unknown fields retained");
        Check(profile.entries.at(2).ammunition == original.ammunition, "single ammunition retained");
        Check(std::memcmp(&other, &profile.entries.at(7), sizeof(other)) == 0,
              "other profile equipment untouched");
        Check(profile.countConsistent() && profile.selectedCount == 2, "single count updated once");
        Check(profile.preparations == 1, "native standard equipment preparation runs");
        Check(PrepareSilverballer(profile, out), "repeat single preparation");
        Check(profile.countConsistent() && profile.selectedCount == 2, "repeat single count stable");
    }
    for (const int previousDualState : {-1, 0, 1}) {
        FakeProfile profile;
        const auto original = Single(previousDualState != 1, true);
        profile.add(original);
        if (previousDualState >= 0) {
            ProfileWeaponEntry old{};
            old.type = 3; old.selected = static_cast<std::uint8_t>(previousDualState);
            old.upgrades[0] = 0x1000u; old.ammunition = 1;
            profile.add(old);
        }
        LoadoutDiagnostics out{};
        Check(PrepareSilverballer(profile, out), "prepare currently equipped dual upgrade");
        Check(out.selectedType == 3 && profile.entries.at(3).selected, "dual entry equipped");
        Check(!profile.entries.at(2).selected, "single deselected for dual");
        Check(SameUpgrades(original, profile.entries.at(2)), "authoritative single upgrades retained");
        Check(SameUpgrades(original, profile.entries.at(3)), "dual gets current profile upgrades");
        Check(std::memcmp(out.upgrades, original.upgrades, sizeof(out.upgrades)) == 0,
              "diagnostics show equipped upgrades");
        Check(profile.entries.at(3).ammunition == 36, "dual native ammunition value");
        Check(profile.countConsistent() && profile.selectedCount == 1,
              "new or existing dual count remains exact");
        Check(PrepareSilverballer(profile, out), "repeat dual preparation");
        Check(profile.countConsistent() && profile.selectedCount == 1, "repeat dual count remains exact");
    }
    {
        FakeProfile profile;
        const auto single = Single(false, false);
        profile.add(single);
        auto dual = Single(true, true); dual.type = 3;
        profile.add(dual);
        LoadoutDiagnostics out{};
        Check(PrepareSilverballer(profile, out), "equipped upgrade changed from dual to single");
        Check(out.selectedType == 2 && !profile.entries.at(3).selected, "stale dual is deselected");
        Check(SameUpgrades(dual, profile.entries.at(3)), "stale dual owned upgrades retained");
        Check(profile.countConsistent() && profile.selectedCount == 1, "single after dual count correct");
    }
    {
        FakeProfile missing;
        LoadoutDiagnostics out{};
        Check(!PrepareSilverballer(missing, out), "missing gun does not invent profile equipment");
        Check(out.failure && missing.changes == 0 && missing.preparations == 0,
              "missing gun produces diagnostic without changes");
        missing.add(Single(false, false)); missing.denySelection = true;
        out = {};
        Check(!PrepareSilverballer(missing, out), "selection failure stops preparation");
        Check(out.failure && missing.changes == 0 && missing.preparations == 0,
              "selection failure does not continue native work");
    }
    for (const auto& mission : NativeRegularMissions) {
        Check(NativeScenePathMatches(mission.preparationScene, mission.preparationScene),
              "premission scene matches itself");
        auto engineName = std::string(mission.preparationScene) + ".gms";
        std::replace(engineName.begin(), engineName.end(), '/', '\\');
        Check(NativeScenePathMatches(engineName.c_str(), mission.preparationScene),
              "native slash and extension variation accepted");
        engineName = "SCENES\\" + engineName;
        Check(NativeScenePathMatches(engineName.c_str(), mission.preparationScene),
              "native SCENES root accepted");
        Check(!NativeScenePathMatches(mission.mainScene, mission.preparationScene),
              "main scene cannot masquerade as preparation scene");
    }
    Check(!NativeScenePathMatches("M01/M01_Premission_extra", "M01/M01_Premission"), "extra suffix rejected");
    Check(!NativeScenePathMatches("M02/M02_Premission", "M01/M01_Premission"), "different mission rejected");
    Check(!NativeScenePathMatches("OTHER/M01/M01_Premission", "M01/M01_Premission"), "arbitrary root rejected");
    Check(!NativeScenePathMatches(nullptr, "M01/M01_Premission"), "null scene rejected");
    Check(AdvanceQueuedMission("M13/M13_main.gms") == AdvanceMissionResult::InvalidMission,
          "advance rejects excluded mission without native invocation");

    if (argc > 1) {
        std::ifstream file(argv[1], std::ios::binary);
        Check(bool(file), "runtime fixture opens");
        const std::vector<std::uint8_t> image{std::istreambuf_iterator<char>(file), {}};
        SignatureFixture(image, FindProfileItemAddress, FindProfileItemSignature);
        SignatureFixture(image, SelectProfileItemAddress, SelectProfileItemSignature);
        SignatureFixture(image, DeselectProfileItemAddress, DeselectProfileItemSignature);
        SignatureFixture(image, UpsertProfileItemAddress, UpsertProfileItemSignature);
        SignatureFixture(image, PrepareEquipmentAddress, PrepareEquipmentSignature);
        SignatureFixture(image, GetWeaponHashesAddress, GetWeaponHashesSignature);
        SignatureFixture(image, PropertySetBlockAddress, PropertySetBlockSignature);
        SignatureFixture(image, PropertySetIntAddress, PropertySetIntSignature);
        std::uint32_t address = 0;
        std::memcpy(&address, image.data() + 0x755514u - 0x400000u + 0x2Cu, 4);
        Check(address == PropertySetBlockAddress, "native global property block setter slot");
        std::memcpy(&address, image.data() + 0x755514u - 0x400000u + 0x50u, 4);
        Check(address == PropertySetIntAddress, "native global property integer setter slot");
        std::memcpy(&address, image.data() + 0x7A7B4Cu - 0x400000u + 0x74u, 4);
        Check(address == GetWeaponHashesAddress, "native game data weapon hash getter slot");
    }
    std::printf("Loadout: %u checks passed%s. No live game calls.\n", checks,
                argc > 1 ? " with runtime fixture" : "");
}
