#pragma once

#include "weapon_type.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace roulette_native {

struct InventoryAvailability {
    bool known = false;
    std::vector<int> itemTypes;
    std::size_t inspected = 0;

    // Raw native types: callers may apply CanonicalType, or test both 2 and 3
    // for the Silverballer. A partial/invalid inventory never asserts presence.
    bool Has(int itemType) const {
        return known && std::find(itemTypes.begin(), itemTypes.end(), itemType) != itemTypes.end();
    }
};

inline constexpr std::size_t InventoryEntryLimit = 512;
enum class InventoryStepKind { Item, End, Invalid };
struct InventoryStep {
    InventoryStepKind kind = InventoryStepKind::Invalid;
    // -1 represents a valid entry which is not a classified weapon/item.
    int itemType = -1;
};

// A bounded collector kept independent of the native iterator for testing.
// A valid empty inventory is known. Incomplete enumeration is unknown even if
// some usable items were found, preventing stale/partial data from a new roll.
template<class Next>
inline InventoryAvailability CollectInventory(Next next) {
    InventoryAvailability out;
    for (std::size_t i = 0; i <= InventoryEntryLimit; ++i) {
        const auto step = next();
        if (step.kind == InventoryStepKind::End) {
            out.known = true;
            return out;
        }
        if (step.kind != InventoryStepKind::Item || i == InventoryEntryLimit) return out;
        ++out.inspected;
        if (step.itemType >= 0 &&
            std::find(out.itemTypes.begin(), out.itemTypes.end(), step.itemType) == out.itemTypes.end())
            out.itemTypes.push_back(step.itemType);
    }
    return out;
}

// The user's mapped Steam executable at 0x6AE000 counts the player's custom
// weapons using player+0xB44, REFTAB const-initialize slot20 and next slot24.
// Its stack-local RefRun is three 32-bit words. The current-entry word is tested
// AFTER each next call, whose EAX return value is passed to RefToPtr (0x4E5110).
inline constexpr std::uintptr_t InventoryCountAddress = 0x006AE000u;
inline constexpr std::uint8_t InventoryCountSignature[] {
    0xA1,0x3C,0xF8,0x81,0x00,0x8B,0x88,0x40,0x0A,0x00,0x00,
    0x83,0xEC,0x18,0x53,0x8B,0x99,0x44,0x0B,0x00,0x00,
    0x55,0x33,0xED,0x85,0xDB,0x0F,0x84,0x51,0x01,0x00,0x00,
    0x8B,0x13,0x8D,0x44,0x24,0x14,0x50,0x8B,0xCB,0xFF,0x52,0x50,
    0x8B,0x13,0x8D,0x44,0x24,0x14,0x50,0x8B,0xCB,0xFF,0x52,0x60,
    0x8B,0x4C,0x24,0x14,0x85,0xC9
};

inline bool InventoryBuildSupported() noexcept {
    std::uint8_t bytes[sizeof(InventoryCountSignature)]{};
    return sizeof(void*) == 4 && WeaponRead(InventoryCountAddress, bytes) &&
        std::memcmp(bytes, InventoryCountSignature, sizeof(bytes)) == 0;
}

// Call ONLY during Setup on the game thread, after the new player's native
// equipment builder has finished and while its scene is stable. This does not
// change the inventory or share the engine's iterator. No inventory/UI calls
// are permitted from a DLL worker, another thread, or an unloading scene.
// The resolver must be the host's already-verified native RefToPtr function.
// Direct items suffice for standard gear (2/3 Silverballer, 38 fiber wire,
// 54 poison, 8 mine); this intentionally does not open nested weapon cases.
template<class Resolver>
inline InventoryAvailability ReadPlayerInventory(std::uintptr_t player, Resolver resolve) {
    if (!player || !resolve || !InventoryBuildSupported()) return {};
    std::uint32_t table = 0, vtable = 0, initializeAddress = 0, nextAddress = 0;
    if (!WeaponRead(player + 0xB44u, table) || !table ||
        !WeaponRead(table, vtable) || !vtable ||
        !WeaponRead(vtable + 0x50u, initializeAddress) ||
        !WeaponRead(vtable + 0x60u, nextAddress) ||
        !WeaponExecutable(initializeAddress, SteamWeaponTypeAbi) ||
        !WeaponExecutable(nextAddress, SteamWeaponTypeAbi)) return {};

    struct RefRun { std::uint32_t current, offset, remaining; } iterator{};
    static_assert(sizeof(RefRun) == 12, "Native REFTAB iterator ABI");
    using Initialize = void (__thiscall*)(void*, RefRun*);
    using Next = std::uint32_t (__thiscall*)(void*, RefRun*);
    const auto initialize = reinterpret_cast<Initialize>(std::uintptr_t(initializeAddress));
    const auto next = reinterpret_cast<Next>(std::uintptr_t(nextAddress));
    initialize(reinterpret_cast<void*>(std::uintptr_t(table)), &iterator);
    return CollectInventory([&]() -> InventoryStep {
        // Recheck the owner to fail closed if setup ordering is ever changed.
        std::uint32_t currentTable = 0, currentVtable = 0;
        if (!WeaponRead(player + 0xB44u, currentTable) || currentTable != table ||
            !WeaponRead(table, currentVtable) || currentVtable != vtable)
            return {InventoryStepKind::Invalid, -1};
        const auto ref = next(reinterpret_cast<void*>(std::uintptr_t(table)), &iterator);
        if (!iterator.current) return {InventoryStepKind::End, -1};
        // Native inventory counting similarly skips null/unresolved references.
        const auto item = ClassifyWeaponRef(ref, resolve);
        return {InventoryStepKind::Item, item.known ? item.itemType : -1};
    });
}

} // namespace roulette_native
