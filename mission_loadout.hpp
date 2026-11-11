#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace roulette_native {

// Steam x86 native StartMission preparation, reconstructed from 0x6782E0.
// Call only after the requested premission scene has finished loading. That
// scene supplies the unpurged weapon geometry needed by GetWeaponHashes.
inline constexpr std::uintptr_t FindProfileItemAddress = 0x006AF9F0u;
inline constexpr std::uintptr_t SelectProfileItemAddress = 0x006B0650u;
inline constexpr std::uintptr_t DeselectProfileItemAddress = 0x006B06E0u;
inline constexpr std::uintptr_t UpsertProfileItemAddress = 0x006B07D0u;
inline constexpr std::uintptr_t PrepareEquipmentAddress = 0x0069D3D0u;
inline constexpr std::uintptr_t GetWeaponHashesAddress = 0x0069DBE0u;
inline constexpr std::uintptr_t PropertySetBlockAddress = 0x00427260u;
inline constexpr std::uintptr_t PropertySetIntAddress = 0x00427070u;
inline constexpr std::uintptr_t PropertyGetIntAddress = 0x00426BD0u;

inline constexpr std::uint8_t FindProfileItemSignature[] {
    0x8B,0x91,0x0C,0x5C,0x00,0x00,0x83,0xC1,0x08,0x69,0xD2,0xF0,0x16,0x00,0x00,
    0x53,0x56,0x8B,0x74,0x0A,0x70,0x33,0xC0,0x85,0xF6,0x57
};
inline constexpr std::uint8_t SelectProfileItemSignature[] {
    0x83,0xEC,0x20,0x57,0x8B,0xF9,0x8B,0x4C,0x24,0x28,0x8D,0x44,0x24,0x04,
    0x50,0x51,0x8B,0xCF,0xE8,0x89,0xF3,0xFF,0xFF
};
inline constexpr std::uint8_t DeselectProfileItemSignature[] {
    0x83,0xEC,0x20,0x57,0x8B,0xF9,0x8B,0x4C,0x24,0x28,0x8D,0x44,0x24,0x04,
    0x50,0x51,0x8B,0xCF,0xE8,0xF9,0xF2,0xFF,0xFF
};
inline constexpr std::uint8_t UpsertProfileItemSignature[] {
    0x53,0x55,0x8B,0xE9,0x8B,0x85,0x0C,0x5C,0x00,0x00,0x8D,0x5D,0x08,
    0x69,0xC0,0xF0,0x16,0x00,0x00,0x83,0x7C,0x18,0x70,0x40
};
inline constexpr std::uint8_t PrepareEquipmentSignature[] {
    0x83,0xEC,0x5C,0xA1,0x20,0xF8,0x81,0x00,0x8B,0x88,0xB8,0x00,0x00,0x00,
    0x8B,0x11,0x53,0x55,0x8B,0x2D,0x3C,0xF8,0x81,0x00,0x56,0x57
};
inline constexpr std::uint8_t GetWeaponHashesSignature[] {
    0x83,0xEC,0x24,0x53,0x55,0x8B,0x6C,0x24,0x30,0x56,0x33,0xDB,0x89,0x5D,0x00,
    0xA1,0x20,0xF8,0x81,0x00,0x57,0x8B,0xF9,0x8B,0x88,0xB8,0x00,0x00,0x00,
    0xE8,0x0E,0xD2,0xDB,0xFF
};
inline constexpr std::uint8_t PropertySetBlockSignature[] {
    0x8B,0x44,0x24,0x0C,0x8B,0x54,0x24,0x08,0x50,0x8B,0x44,0x24,0x14,0x52,
    0x8B,0x54,0x24,0x0C,0x50,0x6A,0x02,0x52,0xE8,0x95,0xFB,0xFF,0xFF
};
inline constexpr std::uint8_t PropertySetIntSignature[] {
    0x8B,0x54,0x24,0x0C,0x6A,0x00,0x8D,0x44,0x24,0x0C,0x50,0x8B,0x44,0x24,0x0C,
    0x52,0x6A,0x04,0x50,0xE8,0x88,0xFD,0xFF,0xFF,0xC2,0x0C,0x00
};

struct ProfileWeaponEntry {
    std::int32_t type = 0;
    std::int32_t ammunition = 0;
    std::uint32_t upgrades[4]{};
    std::uint8_t selected = 0;
    std::uint8_t reserved[7]{};
};
static_assert(sizeof(ProfileWeaponEntry) == 32);
static_assert(offsetof(ProfileWeaponEntry, selected) == 0x18);

struct LoadoutDiagnostics {
    unsigned hashDwordCount = 0;
    std::uint32_t upgrades[4]{};
    int selectedType = 0;
    const char* failure = nullptr;
};

template<class T>
inline bool LoadoutRead(std::uintptr_t address, T& value) noexcept {
    SIZE_T copied = 0;
    return address && ReadProcessMemory(GetCurrentProcess(),
        reinterpret_cast<const void*>(address), &value, sizeof(value), &copied)
        && copied == sizeof(value);
}
template<std::size_t N>
inline bool LoadoutSignature(std::uintptr_t address,
                             const std::uint8_t (&expected)[N]) noexcept {
    std::uint8_t actual[N]{};
    return LoadoutRead(address, actual) && std::memcmp(actual, expected, N) == 0;
}
inline bool LoadoutBuildSupported() noexcept {
    return sizeof(void*) == 4 &&
        LoadoutSignature(FindProfileItemAddress, FindProfileItemSignature) &&
        LoadoutSignature(SelectProfileItemAddress, SelectProfileItemSignature) &&
        LoadoutSignature(DeselectProfileItemAddress, DeselectProfileItemSignature) &&
        LoadoutSignature(UpsertProfileItemAddress, UpsertProfileItemSignature) &&
        LoadoutSignature(PrepareEquipmentAddress, PrepareEquipmentSignature) &&
        LoadoutSignature(GetWeaponHashesAddress, GetWeaponHashesSignature) &&
        LoadoutSignature(PropertySetBlockAddress, PropertySetBlockSignature) &&
        LoadoutSignature(PropertySetIntAddress, PropertySetIntSignature);
}

// Injectable operations let tests exercise native selection semantics without
// opening the game or invoking any fixed-address function. Upsert preserves all
// four upgrade words; the single-pistol record remains the profile authority.
template<class Operations>
inline bool PrepareSilverballer(Operations& native, LoadoutDiagnostics& out) {
    ProfileWeaponEntry single{};
    if (!native.find(2, single)) {
        out.failure = "Silverballer missing from profile";
        return false;
    }
    if (!native.select(2)) {
        out.failure = "Silverballer selection failed";
        return false;
    }
    native.prepareEquipment();
    if (!native.find(2, single) || !single.selected) {
        out.failure = "Silverballer selection was not retained";
        return false;
    }
    int selectedType = 2;
    ProfileWeaponEntry previousDual{};
    const bool hasDual = native.find(3, previousDual);
    if ((single.upgrades[0] & 0x1000u) != 0) {
        auto dual = single;
        dual.type = 3;
        dual.ammunition = 36; // Exactly the native StartMission conversion.
        // Existing-entry Upsert adjusts selected-count but leaves the selection
        // byte untouched. Match the old byte, then use Select to change it once.
        dual.selected = hasDual ? previousDual.selected : 1;
        if (!native.upsert(dual) || !native.select(3) || !native.deselect(2)) {
            out.failure = "Dual Silverballer preparation failed";
            return false;
        }
        selectedType = 3;
    } else if (hasDual && previousDual.selected && !native.deselect(3)) {
        out.failure = "Previous dual Silverballer selection could not be cleared";
        return false;
    }
    ProfileWeaponEntry selected{};
    if (!native.find(selectedType, selected) || !selected.selected ||
        std::memcmp(single.upgrades, selected.upgrades, sizeof(single.upgrades)) != 0) {
        out.failure = "Equipped Silverballer upgrades did not match the profile";
        return false;
    }
    out.selectedType = selectedType;
    std::memcpy(out.upgrades, selected.upgrades, sizeof(out.upgrades));
    return true;
}

struct NativeLoadoutOperations {
    void* gameData;
    void* manager;
    bool find(int type, ProfileWeaponEntry& item) const {
        using Fn = int (__thiscall*)(void*, int, ProfileWeaponEntry*);
        return reinterpret_cast<Fn>(FindProfileItemAddress)(manager, type, &item) >= 0;
    }
    bool select(int type) const {
        using Fn = bool (__thiscall*)(void*, int);
        return reinterpret_cast<Fn>(SelectProfileItemAddress)(manager, type);
    }
    bool deselect(int type) const {
        using Fn = bool (__thiscall*)(void*, int);
        return reinterpret_cast<Fn>(DeselectProfileItemAddress)(manager, type);
    }
    bool upsert(ProfileWeaponEntry item) const {
        using Fn = bool (__thiscall*)(void*, ProfileWeaponEntry, bool);
        return reinterpret_cast<Fn>(UpsertProfileItemAddress)(manager, item, true);
    }
    void prepareEquipment() const {
        using Fn = void (__thiscall*)(void*);
        reinterpret_cast<Fn>(PrepareEquipmentAddress)(gameData);
    }
};

inline bool PrepareMissionLoadout(std::uintptr_t gameData,
                                 LoadoutDiagnostics& out) noexcept {
    out = {};
    if (!LoadoutBuildSupported()) {
        out.failure = "Unsupported loadout functions";
        return false;
    }
    const auto manager = gameData + 0xA58u;
    std::uint32_t difficulty = 0, count = 0, properties = 0, table = 0;
    std::uint32_t setBlock = 0, setInt = 0, getInt = 0, dataTable = 0, getHashes = 0;
    if (!gameData || !LoadoutRead(manager + 0x5C0Cu, difficulty) || difficulty > 3 ||
        !LoadoutRead(manager + difficulty * 0x16F0u + 0x78u, count) || count > 64 ||
        !LoadoutRead(gameData, dataTable) ||
        !LoadoutRead(dataTable + 0x74u, getHashes) || getHashes != GetWeaponHashesAddress ||
        !LoadoutRead(0x0081F830u, properties) || !properties ||
        !LoadoutRead(properties, table) ||
        !LoadoutRead(table + 0x2Cu, setBlock) || setBlock != PropertySetBlockAddress ||
        !LoadoutRead(table + 0x50u, setInt) || setInt != PropertySetIntAddress ||
        !LoadoutRead(table + 0x7Cu, getInt) || getInt != PropertyGetIntAddress) {
        out.failure = "Native loadout state is not ready";
        return false;
    }
    NativeLoadoutOperations native{reinterpret_cast<void*>(gameData),
                                   reinterpret_cast<void*>(manager)};
    if (!PrepareSilverballer(native, out)) return false;

    // Native StartMission has 256 DWORDs on its stack; each resource hash is a
    // pair. Keep its capacity and reject a missing/invalid list before loading.
    std::uint32_t hashes[256]{};
    int hashCount = 0;
    using GetHashes = void (__thiscall*)(void*, int*, std::uint32_t*);
    reinterpret_cast<GetHashes>(getHashes)(native.gameData, &hashCount, hashes);
    if (hashCount <= 0 || hashCount > 128 || (hashCount & 1)) {
        out.failure = "Premission weapon resources are unavailable";
        return false;
    }
    out.hashDwordCount = static_cast<unsigned>(hashCount);
    using SetBlock = void (__thiscall*)(void*, const char*, const void*, unsigned, bool);
    using SetInt = void (__thiscall*)(void*, const char*, int, int);
    using GetInt = void (__thiscall*)(void*, const char*, int*);
    auto* props = reinterpret_cast<void*>(properties);
    // Copy=true is essential: the engine owns its own copy after this returns.
    reinterpret_cast<SetBlock>(setBlock)(props, "WeaponHashes", hashes, hashCount * 4u, true);
    reinterpret_cast<SetInt>(setInt)(props, "WeaponHashesCount", hashCount, 2);
    int published = 0;
    reinterpret_cast<GetInt>(getInt)(props, "WeaponHashesCount", &published);
    if (published != hashCount) {
        out.failure = "Weapon resource list publication failed";
        return false;
    }
    return true;
}

} // namespace roulette_native
