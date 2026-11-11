#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>

// Native ABI confirmed from a read-only dump of the user's Steam executable.
// The caller must first verify its executable/signatures and call on the game
// thread while scene objects are alive. No held-weapon inference is used here.
namespace roulette_native {

enum class WeaponRefKind { Unknown, Item, Weapon, WeaponTemplate };

struct WeaponTypeResult {
    bool known = false;
    int itemType = -1;
    WeaponRefKind kind = WeaponRefKind::Unknown;
    std::uintptr_t object = 0;
};

struct WeaponTypeAbi {
    std::uintptr_t itemIdAddress;
    std::uintptr_t itemMaskAddress;
    std::uintptr_t weaponIdAddress;
    std::uintptr_t weaponMaskAddress;
    std::uintptr_t templateIdAddress;
    std::uintptr_t templateMaskAddress;
    std::uintptr_t codeBegin;
    std::uintptr_t codeEnd;
};

// Only for the signature-gated Steam build inspected in this session.
inline constexpr WeaponTypeAbi SteamWeaponTypeAbi {
    0x009AFF00u, 0x009AFF04u,
    0x009AFF08u, 0x009AFF0Cu,
    0x009AFEF8u, 0x009AFEFCu,
    0x00401000u, 0x00750000u
};

template <class T>
inline bool WeaponRead(std::uintptr_t address, T& value) noexcept {
    SIZE_T copied = 0;
    return address != 0 &&
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                          &value, sizeof(value), &copied) && copied == sizeof(value);
}

inline bool WeaponExecutable(std::uintptr_t address, const WeaponTypeAbi& abi) noexcept {
    if (address < abi.codeBegin || address >= abi.codeEnd) return false;
    MEMORY_BASIC_INFORMATION region {};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) != sizeof(region))
        return false;
    if (region.State != MEM_COMMIT || (region.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const DWORD protection = region.Protect & 0xffu;
    return protection == PAGE_EXECUTE || protection == PAGE_EXECUTE_READ ||
           protection == PAGE_EXECUTE_READWRITE || protection == PAGE_EXECUTE_WRITECOPY;
}

inline bool WeaponCallInt(std::uintptr_t object, std::size_t slot,
                          const WeaponTypeAbi& abi, int& value) noexcept {
    std::uint32_t vtable = 0, function = 0;
    if (!WeaponRead(object, vtable) || !WeaponRead(vtable + slot * 4, function) ||
        !WeaponExecutable(function, abi)) return false;
    using Method = int (__thiscall*)(void*);
    value = reinterpret_cast<Method>(static_cast<std::uintptr_t>(function))(
        reinterpret_cast<void*>(object));
    return true;
}

inline bool WeaponClassMatches(std::uint32_t classId, std::uintptr_t idAddress,
                               std::uintptr_t maskAddress) noexcept {
    std::uint32_t expected = 0, mask = 0;
    // Globals are zero before the type registry initializes; zero masks must not match.
    return WeaponRead(idAddress, expected) && WeaponRead(maskAddress, mask) && mask != 0 &&
           (classId & mask) == expected;
}

inline WeaponTypeResult ClassifyWeaponObject(std::uintptr_t object,
                                             const WeaponTypeAbi& abi = SteamWeaponTypeAbi) noexcept {
    WeaponTypeResult result;
    result.object = object;
    int classId = 0;
    if (!object || !WeaponCallInt(object, 13, abi, classId)) return result;

    std::size_t typeSlot = 0;
    if (WeaponClassMatches(static_cast<std::uint32_t>(classId), abi.itemIdAddress, abi.itemMaskAddress)) {
        typeSlot = 173;  // ZHM3Item::GetHM3ItemType, +0x2B4; native stats at 0x6AEE05.
        result.kind = WeaponRefKind::Item;
    } else if (WeaponClassMatches(static_cast<std::uint32_t>(classId), abi.weaponIdAddress, abi.weaponMaskAddress)) {
        typeSlot = 206;  // ZHM3ItemWeapon::GetHM3ItemType, +0x338; native stats at 0x6AEE2A.
        result.kind = WeaponRefKind::Weapon;
    } else if (WeaponClassMatches(static_cast<std::uint32_t>(classId), abi.templateIdAddress, abi.templateMaskAddress)) {
        typeSlot = 192;  // ZHM3ItemTemplateWeapon::GetHM3ItemType, +0x300; native 0x64CABA.
        result.kind = WeaponRefKind::WeaponTemplate;
    } else {
        return result;
    }
    result.known = WeaponCallInt(object, typeSlot, abi, result.itemType) && result.itemType >= 0;
    return result;
}

// Resolver is the verified ZGEOM::RefToPtr (cdecl), returning pointer or uintptr_t.
template <class Resolver>
inline WeaponTypeResult ClassifyWeaponRef(std::uint32_t reference, Resolver resolve,
                                         const WeaponTypeAbi& abi = SteamWeaponTypeAbi) noexcept {
    if (!reference || !resolve) return {};
    return ClassifyWeaponObject((std::uintptr_t)resolve(reference), abi);
}

// Observed native comparisons: fiberwire 0x26, lethal syringe 0x36. The public
// ReHitman EHM3ItemType list starts NoType at 1 and is off by one on this build.
inline constexpr int FiberWireType = 38;
inline constexpr int LethalSyringeType = 54;

// __thiscall void(levelControl, uint32 weaponRef, uint32 victimRef), ret 8.
// Stores methods for the first six native targets, but is invoked for other
// victims too. Cache the event and evaluate death in the next game frame:
// firearm record can precede the death command, melee can follow it.
inline constexpr std::uint8_t KillRecorderSignature[] {
    0x8B,0x54,0x24,0x08,0x56,0x57,0x8B,0xF9,0x33,0xC0,
    0x8D,0x8F,0xBC,0x01,0x00,0x00,0x39,0x11,0x74,0x0B
};
inline constexpr char MissionFailedLocalizationKey[] =
    "AllLevels/Interface/MissionFailed/HitmanDied";

} // namespace roulette_native
