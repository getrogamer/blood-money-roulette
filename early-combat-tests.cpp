#include "early_combat.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

using namespace roulette_native;
static_assert(sizeof(void*) == 4, "Test with the game's x86 compiler");

static void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

static void Write32(std::uint8_t* bytes, std::size_t offset, std::uint32_t value) {
    std::memcpy(bytes + offset, &value, sizeof(value));
}

static void Populate(std::uint8_t* bytes) {
    Write32(bytes, 0x4DC, 0x12345678);
    Write32(bytes, 0x4E0, 0x23456789);
    Write32(bytes, 0x5EC, 0x000002E1);
    bytes[0x4D5] = 0;
    bytes[0x503] = 1;
    bytes[0x504] = 0;
}

static void CheckMemoryReader() {
    std::array<std::uint8_t, 0x600> movement {};
    const auto address = reinterpret_cast<std::uintptr_t>(movement.data());
    Require(!ReadEarlyCombatSnapshot(0).known, "null movement is unknown");
    Require(!ReadEarlyCombatSnapshot(1).known, "unreadable movement is unknown");
    auto empty = ReadEarlyCombatSnapshot(address);
    Require(empty.known && !empty.eligibleLethalRequest,
            "readable zero-filled movement is not a lethal request");

    Populate(movement.data());
    const auto untouched = movement;
    const auto valid = ReadEarlyCombatSnapshot(address);
    Require(valid.known && valid.eligibleLethalRequest,
            "native lethal request layout is recognized");
    Require(valid.movement == address && valid.attacker == 0x12345678 &&
            valid.victim == 0x23456789 && valid.weaponRef == 0x2E1,
            "attacker, victim and cached reference retain exact x86 values");
    Require(movement == untouched, "snapshot must not alter native memory");

    movement[0x4D5] = 1;
    Require(!ReadEarlyCombatSnapshot(address).eligibleLethalRequest,
            "already-applied native attack cannot be reused");
    Populate(movement.data());
    movement[0x504] = 1;
    Require(!ReadEarlyCombatSnapshot(address).eligibleLethalRequest,
            "unconsciousness branch cannot become lethal evidence");
    Populate(movement.data());
    movement[0x503] = 0;
    Require(!ReadEarlyCombatSnapshot(address).eligibleLethalRequest,
            "disabled action cannot become lethal evidence");
    for (const auto offset : {0x4DCu, 0x4E0u, 0x5ECu}) {
        Populate(movement.data());
        Write32(movement.data(), offset, 0);
        Require(!ReadEarlyCombatSnapshot(address).eligibleLethalRequest,
                "missing attacker, victim or attack weapon is rejected");
    }

    // A native object may be unreadable during teardown. Place weaponRef across
    // a readable/no-access page boundary: partial reads must never be accepted.
    SYSTEM_INFO system {};
    GetSystemInfo(&system);
    const auto page = static_cast<std::size_t>(system.dwPageSize);
    auto allocation = static_cast<std::uint8_t*>(VirtualAlloc(
        nullptr, page * 2, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    Require(allocation != nullptr, "allocate isolated reader test pages");
    auto truncated = allocation + page - 0x5EE;
    Populate(truncated);
    DWORD previous = 0;
    Require(VirtualProtect(allocation + page, page, PAGE_NOACCESS, &previous) != 0,
            "protect second page for truncated object test");
    const auto partial = ReadEarlyCombatSnapshot(
        reinterpret_cast<std::uintptr_t>(truncated));
    Require(!partial.known && !partial.eligibleLethalRequest,
            "partial object read remains unknown and cannot provide evidence");
    Require(VirtualFree(allocation, 0, MEM_RELEASE) != 0, "release test pages");
}

static void CheckSavedRuntime(const char* path) {
    std::ifstream file(path, std::ios::binary);
    Require(file.good(), "open saved runtime dump");
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
    const auto begin = std::begin(EarlyCombatDeathSignature);
    const auto end = std::end(EarlyCombatDeathSignature);
    auto cursor = bytes.begin();
    std::size_t matches = 0, offset = 0;
    while ((cursor = std::search(cursor, bytes.end(), begin, end)) != bytes.end()) {
        ++matches;
        offset = static_cast<std::size_t>(cursor - bytes.begin());
        ++cursor;
    }
    Require(matches == 1, "early-combat signature uniquely matches saved runtime");
    Require(offset + 0x00400000u == EarlyCombatDeathAddress,
            "signature resolves to verified Steam native function address");
}

int main(int argc, char** argv) {
    Require(argc <= 2, "usage: early-combat-tests.exe [saved-runtime.bin]");
    CheckMemoryReader();
    if(argc == 2)CheckSavedRuntime(argv[1]);
    std::cout << "Early combat memory tests passed" << (argc == 2 ? "; saved-runtime signature passed.\n" : ".\n");
    return 0;
}
