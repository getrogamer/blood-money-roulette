#include "actor_identity.hpp"

#include <functional>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using RouletteActorIdentity::Address;
void Require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }

// Models the production guarded-reader contract: unmapped data returns zero or
// an empty string. This never dereferences real process memory.
struct Memory {
    static constexpr Address actor1 = 0x20000, actor2 = 0x21000;
    static constexpr Address database = 0x30000, allocator = 0x40000;
    static constexpr Address pool = 0x50000, generations = 0xD0000;
    static constexpr Address parent1 = 0xE0000, parent2 = 0xE0100;
    static constexpr unsigned capacity = 0x1000, stride = 0x70;
    static constexpr Address geom1 = pool + (0x2E1 - 1) * stride;
    static constexpr Address geom2 = pool + (0x2E3 - 1) * stride;
    std::map<Address, std::uint32_t> words;
    std::map<Address, std::uint16_t> halves;
    std::map<Address, std::string> strings;
    Address nextString = 0xF0000;
    unsigned reads = 0;

    Memory() {
        words[database + 0x0C] = allocator;
        words[allocator + 4] = stride; words[allocator + 8] = capacity;
        words[allocator + 0x0C] = pool; words[allocator + 0x10] = generations;
        words[actor1 + 4] = geom1; words[actor2 + 4] = geom2;
        words[geom1 + 0x60] = actor1; words[geom2 + 0x60] = actor2;
        Name(geom1, "Ground"); Name(geom2, "Ground");
        words[geom1 + 0x50] = parent1; words[geom2 + 0x50] = parent2;
        Name(parent1, "Characters!Special_characters!DonChilean");
        Name(parent2, "Characters!Special_characters!DonChileanSon");
    }
    void Name(Address geom, const std::string& name) {
        words[geom + 0x6C] = static_cast<std::uint32_t>(nextString);
        strings[nextString] = name; nextString += 0x100;
    }
    std::uint32_t Word(Address p) {
        ++reads; const auto found = words.find(p);
        return found == words.end() ? 0 : found->second;
    }
    std::uint16_t Half(Address p) {
        ++reads; const auto found = halves.find(p);
        return found == halves.end() ? 0 : found->second;
    }
    std::string Text(Address p) {
        ++reads; const auto found = strings.find(p);
        return found == strings.end() ? std::string{} : found->second;
    }
    RouletteActorIdentity::Identity Inspect(Address actor, unsigned index, Address db = database) {
        return RouletteActorIdentity::Inspect(actor, db, index,
            [&](Address p) { return Word(p); }, [&](Address p) { return Half(p); },
            [&](Address p) { return Text(p); });
    }
    std::uint32_t Reference(Address actor = actor1) {
        return RouletteActorIdentity::Reference(actor, database,
            [&](Address p) { return Word(p); }, [&](Address p) { return Half(p); });
    }
    std::string ActorName(Address actor = actor1, std::string* ancestry = nullptr) {
        return RouletteActorIdentity::Name(actor, [&](Address p) { return Word(p); },
            [&](Address p) { return Text(p); }, ancestry);
    }
};

void VintageYearRegression() {
    Memory memory;
    const auto father = memory.Inspect(Memory::actor1, 0);
    const auto son = memory.Inspect(Memory::actor2, 1);
    Require(father.reference == 0x2E1 && son.reference == 0x2E3, "native references must distinguish Ground actors");
    Require(father.key != son.key, "distinct targets must not share an assignment key");
    Require(RouletteNames::Target(father.rawName, "SCENES\\M01\\M01_MAIN.gms") == "Fernando Delgado", "father name must come from parent geometry");
    Require(RouletteNames::Target(son.rawName, "SCENES\\M01\\M01_MAIN.gms") == "Manuel Delgado", "son name must come from parent geometry");
    Require(father.ancestry.find("Ground <- Characters!") == 0, "ancestry must retain Ground and the source name");
    // Reproduces the observed assignment-map failure: two Ground strings used to
    // overwrite the same record. Separate keys preserve independently chosen rules.
    std::map<std::string, std::string> assignments;
    assignments[father.key] = "Fiber Wire / Worker";
    assignments[son.key] = "Silverballer / Guard";
    Require(assignments.size() == 2 && assignments[father.key] != assignments[son.key], "assignment records collided");
    Require(memory.Inspect(Memory::actor1, 0).key == father.key, "identity must remain stable across repeated reads");
}

void MissingNamesRemainDistinct() {
    Memory memory;
    memory.words[Memory::geom1 + 0x50] = 0; memory.words[Memory::geom2 + 0x50] = 0;
    const auto first = memory.Inspect(Memory::actor1, 3), second = memory.Inspect(Memory::actor2, 4);
    Require(first.rawName.empty() && second.rawName.empty(), "generic Ground must not be presented as a name");
    Require(first.reference && second.reference && first.key != second.key, "missing names must not collapse native identity");
    const auto a = memory.Inspect(Memory::actor1, 3, 0), b = memory.Inspect(Memory::actor2, 4, 0);
    Require(!a.reference && !b.reference && a.key != b.key, "actor-index fallback must remain unique without a database");
}

void NearestNameAndNestedGround() {
    Memory memory;
    memory.Name(Memory::parent1, "Actors");
    memory.words[Memory::parent1 + 0x50] = 0xE0200;
    memory.Name(0xE0200, "ROOT\\Characters!Special_characters!DonChilean\\Ground");
    memory.words[0xE0200 + 0x50] = 0xE0300;
    memory.Name(0xE0300, "DonChileanSon");
    Require(RouletteNames::Target(memory.ActorName(), "m01_main") == "Fernando Delgado", "nearest meaningful parent must win over outer ancestors");
    memory.Name(Memory::geom1, "DonChileanSon");
    Require(RouletteNames::Target(memory.ActorName(), "m01_main") == "Manuel Delgado", "an actor with its own meaningful name must retain it");
}

void UnreadableMemoryAndCycles() {
    Memory memory;
    Require(memory.ActorName(0).empty() && memory.reads == 0, "null actor must not trigger memory reads");
    Require(memory.ActorName(0xFFFF).empty() && memory.reads == 0, "low invalid actor address must not trigger memory reads");
    memory.words[Memory::actor1 + 4] = 0xFFFFF000;
    const auto unreadable = memory.Inspect(Memory::actor1, 7);
    Require(unreadable.rawName.empty() && unreadable.reference == 0 && unreadable.key == "actor-index:7", "unreadable geometry must safely use fallback identity");
    memory = Memory{};
    memory.Name(Memory::parent1, "Ground");
    memory.words[Memory::parent1 + 0x50] = Memory::geom1;
    Require(memory.ActorName().empty() && memory.reads <= 8, "cyclic generic ancestry must terminate");
    memory = Memory{};
    memory.words[Memory::parent1 + 0x50] = Memory::geom1;
    Require(RouletteNames::Target(memory.ActorName(), "m01_main") == "Fernando Delgado", "cycle must not erase a name already discovered");
    memory = Memory{};
    memory.words[Memory::actor1 + 4] = 0x100000;
    for (unsigned i = 0; i < 30; ++i) {
        const Address geom = 0x100000 + i * 0x100;
        memory.Name(geom, i == 29 ? "DonChilean" : "Ground");
        memory.words[geom + 0x50] = static_cast<std::uint32_t>(geom + 0x100);
    }
    memory.reads = 0;
    Require(memory.ActorName().empty() && memory.reads <= 49, "untrusted ancestry must have a strict traversal limit");
}

void ReferenceValidation() {
    using Mutator = std::function<void(Memory&)>;
    const std::vector<Mutator> invalid = {
        [](Memory& m) { m.words[Memory::database + 0x0C] = 0; },
        [](Memory& m) { m.words[Memory::allocator + 4] = 0; },
        [](Memory& m) { m.words[Memory::allocator + 4] = 0x1001; },
        [](Memory& m) { m.words[Memory::allocator + 8] = 0; },
        [](Memory& m) { m.words[Memory::allocator + 8] = 0x100001; },
        [](Memory& m) { m.words[Memory::allocator + 0x0C] = 0; },
        [](Memory& m) { m.words[Memory::allocator + 0x10] = 0; },
        [](Memory& m) { m.words[Memory::actor1 + 4] = Memory::pool - 0x70; },
        [](Memory& m) { m.words[Memory::actor1 + 4] = Memory::geom1 + 1; },
        [](Memory& m) { m.words[Memory::actor1 + 4] = Memory::pool + Memory::capacity * Memory::stride; },
        [](Memory& m) { m.halves[Memory::generations + (0x2E1 - 1) * 2] = 0xFFFF; },
        [](Memory& m) { m.words[Memory::geom1 + 0x60] = Memory::actor2; },
        [](Memory& m) { m.words.erase(Memory::geom1 + 0x60); }
    };
    for (const auto& corrupt : invalid) { Memory m; corrupt(m); Require(m.Reference() == 0, "malformed reference allocator must be rejected"); }
    Memory memory;
    memory.halves[Memory::generations + (0x2E1 - 1) * 2] = 2;
    Require(memory.Reference() == 0x22E1, "reference must include allocator generation");
    memory.words[Memory::allocator + 8] = 0x100000;
    memory.halves[Memory::generations + (0x2E1 - 1) * 2] = 0x7FFF;
    Require(!memory.Reference(), "overflowing or special-bit references must be rejected");
}

void KnownMissionAliases() {
    struct Case { const char* scene; const char* raw; const char* expected; };
    // Alias spellings come from the installed mission PRP actor paths, including
    // all named primary targets and the six numbered Mississippi gang members.
    const Case cases[] = {
        {"m00_main", "MrSwingKing_01", "Joseph Clarence"},
        {"m01_main", "DonChilean", "Fernando Delgado"}, {"m01_main", "DonChileanSon", "Manuel Delgado"},
        {"m01_main", "DON_CHILEAN_SON_01#02", "Manuel Delgado"},
        {"m02_main", "GovenorSon_01", "Chad Bingham Jr."}, {"m02_main", "PornBoss_01", "Lorne de Havilland"},
        {"m03_main", "OperaSinger", "Alvaro D'Alvade"}, {"m03_main", "Ambassador", "Richard Delahunt"},
        {"m04_main", "Target1", "Carmine DeSalvo"}, {"m04_main", "Target2", "Rudy Menzana"}, {"m04_main", "Target3", "Lorenzo Lombardo"},
        {"m04_main", "Target1_Fat#01", "Carmine DeSalvo"},
        {"m05_main", "Witness", "Vinnie Sinistra"},
        {"m06_main", "AssassinLeader_01", "Mark Purayah II"}, {"m06_main", "AssassinFemale_01", "Angelina Mason"}, {"m06_main", "AssassinMale_01", "Raymond Kulinsky"},
        {"m08_main", "BoatGangBoss_01", "Skip Muldoon"},
        {"m08_main", "BoatGangMember_01", "Gator Gang Member 1"}, {"m08_main", "BoatGangMember_02", "Gator Gang Member 2"},
        {"m08_main", "BoatGangMember_03", "Gator Gang Member 3"}, {"m08_main", "BoatGangMember_04", "Gator Gang Member 4"},
        {"m08_main", "BoatGangMember_05", "Gator Gang Member 5"}, {"m08_main", "BoatGangMember_06#01", "Gator Gang Member 6"},
        {"m09_main", "CrabGangGroom_01", "Buddy Muldoon"}, {"m09_main", "WeddingGangBoss_01", "Pappy LeBlanc"},
        {"m10_main", "Afrikaaner", "Hendrik Schmutz"}, {"m10_main", "Scientist", "Tariq Abdul Lateef"}, {"m10_main", "Sheik", "Sheikh Al-Khalifa"},
        {"m10_main", "Scientist_01#02", "Tariq Abdul Lateef"}, {"m10_main", "Sheik_01", "Sheikh Al-Khalifa"},
        {"m11_main", "BartenderAssassin", "Maynard John"}, {"m11_main", "CIAAgent", "Anthony Martinez"},
        {"m11_main", "PartyArranger_01", "Vaana Ketlyn"}, {"m11_main", "PartyGirlAssassin", "Eve"},
        {"m12_main", "AssassinAlbino_01", "Mark Parchezzi III"}, {"m12_main", "MrX_01", "Daniel Morris"},
        {"m13_main", "WheelchairGuy_01", "Alexander Leland Cayne"}, {"m13_main", "Journalist_01", "Rick Henderson"}, {"m13_main", "Priest_01", "Priest"}
    };
    for (const auto& c : cases) {
        if (RouletteNames::Target(c.raw, c.scene) != c.expected)
            throw std::runtime_error(std::string("target alias failed: ") + c.scene + " / " + c.raw);
    }
    Require(RouletteNames::Target("ScientistBodyguard", "m10_main") != "Tariq Abdul Lateef", "bodyguard must not match the scientist's numbered alias");
    Require(RouletteNames::Target("SheikBodyguard_2", "m10_main") != "Sheikh Al-Khalifa", "bodyguard must not match the sheik's numbered alias");
    Require(RouletteNames::Target("Ground", "m01_main", 1) == "Target 2", "unknown generic names must use numbered fallback");
}
}

int main() {
    try {
        VintageYearRegression(); MissingNamesRemainDistinct(); NearestNameAndNestedGround();
        UnreadableMemoryAndCycles(); ReferenceValidation(); KnownMissionAliases();
        std::cout << "Actor identity and mission alias regression tests passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Actor identity test failed: " << e.what() << '\n';
        return 1;
    }
}
