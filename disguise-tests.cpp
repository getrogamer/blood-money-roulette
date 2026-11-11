#include "disguise_identity.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <unordered_map>
#include <vector>

using Address = RouletteDisguise::Address;
namespace RD = RouletteDisguise;
static unsigned checks = 0;
static void Check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

struct Memory {
    std::unordered_map<Address, std::uint32_t> words;
    std::unordered_map<Address, unsigned char> bytes;
    std::unordered_map<Address, std::string> strings;
    unsigned reads = 0;
    Memory() { words[RD::kHmAsVtable + 13 * 4] = RD::kHmAsClassGetter; }
    std::uint32_t Read(Address a) {
        ++reads;
        const auto it = words.find(a);
        return it == words.end() ? 0 : it->second;
    }
    unsigned char Byte(Address a) {
        ++reads;
        const auto it = bytes.find(a);
        return it == bytes.end() ? 0 : it->second;
    }
    std::string Text(Address a) {
        ++reads;
        const auto it = strings.find(a);
        return it == strings.end() ? std::string{} : it->second;
    }
    void Node(Address geom, const std::string& name, Address parent = 0) {
        words[geom + 0x6C] = static_cast<std::uint32_t>(geom + 0x100);
        strings[geom + 0x100] = name;
        words[geom + 0x50] = static_cast<std::uint32_t>(parent);
    }
    void HmAs(Address object, Address geom, const std::string& name) {
        words[object] = RD::kHmAsVtable;
        words[object + 4] = static_cast<std::uint32_t>(geom);
        Node(geom, name);
    }
    RD::Identity Inspect(Address object) {
        return RD::Inspect(object, [this](Address p) { return Read(p); },
                           [this](Address p) { return Text(p); });
    }
};

static void LogicTests() {
    Memory m;
    constexpr Address a = 0x10000, b = 0x11000, c = 0x12000;
    constexpr Address ga = 0x20000, gb = 0x21000, gc = 0x22000;

    // Regression: M10 actor+904 resolved a ZIP scene/root and was offered to
    // two targets as "M10 CHARACTERS.zip". A name is not a native type check.
    m.HmAs(a, ga, "M10/M10_CHARACTERS.zip");
    m.words[a] = 0x765432;
    const auto archiveObject = m.Inspect(a);
    Check(!archiveObject.nativeType && !archiveObject.known, "reject non-HmAs ZIP root");
    Check(archiveObject.label == "Unknown disguise", "archive name never becomes display label");
    m.words[a] = RD::kHmAsVtable;
    Check(m.Inspect(a).nativeType && !m.Inspect(a).known, "reject archive-only name even on HmAs");
    m.Node(ga, "HMAS_CasinoStaffMale_01");
    m.words[a] = 0x765432;
    Check(!m.Inspect(a).known, "a convincing costume name cannot bypass class validation");
    m.words[a] = RD::kHmAsVtable;
    m.words[RD::kHmAsVtable + 13 * 4] = 0;
    Check(!m.Inspect(a).known, "reject mismatched class getter");
    m.words[RD::kHmAsVtable + 13 * 4] = RD::kHmAsClassGetter;

    // The pool and player may point at different skin variants of one costume.
    m.HmAs(a, ga, "Clothbundles!HMAS_CasinoStaffMale_01");
    m.HmAs(b, gb, "ROOT\\M10/M10_CHARACTERS.zip\\Clothbundles!HMAS_CasinoStaffMale_02#01");
    const auto pool = m.Inspect(a), worn = m.Inspect(b);
    Check(pool.known && worn.known && pool.key == worn.key, "M10 variants match across pool/player paths");
    Check(pool.label == "Casino Staff", "M10 readable label");
    m.HmAs(c, gc, "Clothbundles!HMAS_GuardCasinoMale_02");
    Check(m.Inspect(c).key != worn.key, "casino guard and casino staff remain distinct");

    m.HmAs(a, ga, "Ground");
    m.Node(ga, "Ground", gb);
    m.Node(gb, "Clothbundles!HMAS_BodyguardSheik_03", gc);
    m.Node(gc, "M10/M10_CHARACTERS.zip");
    const auto ancestry = m.Inspect(a);
    Check(ancestry.known && ancestry.label == "Sheik's Bodyguard", "find named HmAs ancestry above Ground");
    Check(ancestry.ancestry.find("M10_CHARACTERS.zip") != std::string::npos, "retain diagnostic ancestry");

    // Unknown identities never share a known label, even with familiar substrings.
    m.HmAs(a, ga, "HMAS_BodyguardCustom_01");
    m.HmAs(b, gb, "HMAS_BodyguardCustom_02");
    const auto ua = m.Inspect(a), ub = m.Inspect(b);
    Check(!ua.known && !ub.known && ua.key != ub.key, "unknown variants have object-specific keys");
    Check(ua.key == m.Inspect(a).key, "unknown key remains stable for the current object");
    Check(ua.key != "Bodyguard", "unknown bodyguard suffix cannot alias a known costume");
    m.Node(ga, "HMAS_BodyguardCustom_01", gb);
    m.Node(gb, "HMAS_Bodyguard_01");
    Check(!m.Inspect(a).known, "do not let a known ancestor override meaningful unknown child");

    m.HmAs(a, ga, "Ground");
    m.Node(ga, "Ground", gb);
    m.Node(gb, "Group", ga);
    m.reads = 0;
    Check(!m.Inspect(a).known && m.reads < 20, "cyclic unnamed geometry terminates safely");
    Check(!m.Inspect(0).nativeType && !m.Inspect(0xFFFF).known, "null and invalid object pointers rejected");
    Check(!m.Inspect(0x50000).known, "unreadable object rejected");
    m.HmAs(a, ga, "HMAS_CasinoStaffMale_01");
    m.words[ga + 0x6C] = 0xDEADBEEF;
    Check(!m.Inspect(a).known, "unreadable text remains unknown");
    m.words[a + 4] = 0xDEADBEEF;
    Check(!m.Inspect(a).known, "unreadable geometry remains unknown");

    auto eligible = [&m](Address actor) { return RD::EligibleActor(actor, [&m](Address p) { return m.Byte(p); }); };
    Check(!eligible(a), "missing clothing flags exclude actor");
    m.bytes[a + 0xA3C] = 4;
    Check(eligible(a), "awake clothed actor eligible without pickup bit");
    m.bytes[a + 0xA3C] = 12;
    Check(eligible(a), "clothed pickup-enabled actor eligible");
    m.bytes[a + 0xA3C] = 8;
    Check(!eligible(a), "already undressed actor excluded even if pickup bit set");
    Check(!eligible(0), "null actor excluded");

    struct Alias { const char* raw; const char* expected; };
    const Alias aliases[] = {
        {"Clothbundles!HMAS_ChileanGuard_04", "Guard"},
        {"Clothbundles!HMAS_SoldierChileanMilitia_01", "VIP Guard"},
        {"HitmanAs!BodyguardXMas_03", "Christmas Guard"},
        {"HitmanAs!GuestMale_04_VIP", "VIP Guest"},
        {"HM3AS_OperaActor_01#01", "Actor"}, {"HM3AS_OperaActor_02-Mauser", "Executioner"},
        {"HMASCivilianPatientMale_02", "Patient's robes"}, {"HMASTherapist_01", "Therapist"},
        {"HitmanAs!BodyguardFBI_01_04", "FBI agent"},
        {"HMAS_AssassinCostumeMale_01_Red_DeliveryGuy", "Delivery bird costume"},
        {"HMAS_PartyGuestMale_Blues_09", "Blues Costume"},
        {"HMAS_CrewEngine_02", "Engineer"}, {"HMAS_WaiterVIP_01", "1st Class Purser"},
        {"HMAS_EliteWeddingGangMember_04", "Gang Member"}, {"HMAS_WeddingGangMember_05", "Gang Member"},
        {"HMAS_CasinoStaffMale_01", "Casino Staff"}, {"HMAS_BodyguardSheik_02", "Sheik's Bodyguard"},
        {"HM3AS_GuestMale_01_Heaven_06", "Guest Heaven"}, {"HM3AS_GuestMale_01_Hell_06", "Guest Hell"},
        {"HM3AS_PartyGuard_01_03", "Guard Heaven"}, {"HM3AS_PartyGuard_01_04", "Guard Office"},
        {"HM3AS_Staff_01_Chef_02", "Staff"}, {"HM3AS_Staff_01_Waiter_03", "Staff"},
        {"HMAS_BodyguardSecretService_01", "Secret Service"}, {"HMAS_SoldierUSMarine_02", "US Marine"}
    };
    for (const auto& alias : aliases)
        Check(RD::KnownLabel(alias.raw) == alias.expected, std::string("verified alias: ") + alias.raw);
    for (const char* bad : {"M10/M10_CHARACTERS.zip", "Ground", "Hitman", "HMAS_BodyguardCustom_01",
                            "HMAS_UnknownPurple_01", "HMAS_GuestMale_01_Hell_06_Other"})
        Check(RD::KnownLabel(bad).empty(), std::string("reject invented or generic alias: ") + bad);
}

static void AssetTests(const std::filesystem::path& directory) {
    unsigned paths = 0, files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto filename = RouletteNames::Lower(entry.path().filename().string());
        if (filename.find(".prp.strings.txt") == std::string::npos) continue;
        ++files;
        std::ifstream input(entry.path());
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto lower = RouletteNames::Lower(line);
            if (lower.find("cloth") == std::string::npos ||
                (lower.find("hmas") == std::string::npos && lower.find("hm3as") == std::string::npos &&
                 lower.find("hitmanas!") == std::string::npos)) continue;
            ++paths;
            Check(!RD::KnownLabel(line).empty(), "installed HmAs asset: " + line);
        }
    }
    Check(files >= 12 && paths >= 150, "installed resource fixture contains all supported campaign missions");
    std::cout << "Verified " << paths << " installed disguise paths across " << files << " mission fixtures.\n";
}

template<std::size_t N>
static void Signature(const std::vector<unsigned char>& data, Address address,
                      const std::array<unsigned char, N>& signature, const char* name) {
    const auto offset = address - 0x400000;
    Check(offset + N <= data.size(), std::string(name) + " within module");
    Check(std::equal(signature.begin(), signature.end(), data.begin() + offset), std::string(name) + " native bytes");
    unsigned matches = 0;
    for (std::size_t i = 0; i + N <= data.size(); ++i)
        if (std::equal(signature.begin(), signature.end(), data.begin() + i)) ++matches;
    Check(matches == 1, std::string(name) + " unique signature");
}

static void ModuleTests(const char* filename) {
    std::ifstream input(filename, std::ios::binary);
    Check(input.good(), "module fixture opens");
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    Signature(bytes, RD::kHmAsClassGetter, RD::kHmAsClassGetterBytes, "HmAs class getter");
    Signature(bytes, RD::kIsWearingClothes, RD::kIsWearingClothesBytes, "IsWearingClothes");
    const auto slot = RD::kHmAsVtable + 13 * 4 - 0x400000;
    Check(slot + 4 <= bytes.size(), "class getter vtable slot in module");
    const std::uint32_t getter = bytes[slot] | (bytes[slot + 1] << 8u) |
        (bytes[slot + 2] << 16u) | (bytes[slot + 3] << 24u);
    Check(getter == RD::kHmAsClassGetter, "native HmAs vtable class getter");
}

int main(int argc, char** argv) {
    LogicTests();
    if (argc > 1) AssetTests(argv[1]);
    if (argc > 2) ModuleTests(argv[2]);
    std::cout << "Disguise identity: " << checks << " checks passed.\n";
}
