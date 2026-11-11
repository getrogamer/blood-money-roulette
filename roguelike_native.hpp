#pragma once

#include <windows.h>
#include <cstdint>
#include <cstring>
#include "mission_loadout.hpp"

namespace roulette_native {

// Verified against runtime-24216.bin, mapped at 0x400000 (Steam x86).
inline constexpr std::uintptr_t SceneDispatcherAddress = 0x00677E80u;
inline constexpr std::uintptr_t SelectMissionAddress = 0x006B1030u;
inline constexpr std::uintptr_t EngineLoadSceneAddress = 0x0045A440u;
inline constexpr std::uintptr_t EngineUnloadSceneAddress = 0x0045A420u;
using SceneDispatcherMethod = void (__cdecl*)(const char*);
using SelectMissionMethod = int (__thiscall*)(void*, const char*);

inline constexpr std::uint8_t SceneDispatcherSignature[] {
    0x6A,0xFF,0x68,0xC0,0x66,0x73,0x00,0x64,0xA1,0x00,0x00,0x00,0x00,
    0x50,0x64,0x89,0x25,0x00,0x00,0x00,0x00,0x83,0xEC,0x1C,
    0xA1,0x3C,0xF8,0x81,0x00,0x8B,0x88,0x34,0x0A,0x00,0x00
};
inline constexpr std::uint8_t SelectMissionSignature[] {
    0x8B,0x44,0x24,0x04,0x56,0x50,0x8B,0xF1,0xE8,0x13,0xE6,0xFF,0xFF,
    0x50,0x8B,0xCE,0xE8,0x4B,0xEE,0xFF,0xFF,0x5E,0xC2,0x04,0x00
};
inline constexpr std::uint8_t EngineLoadSceneSignature[] {
    0x8B,0x49,0x24,0xE9,0x78,0xC4,0x00,0x00
};
inline constexpr std::uint8_t EngineUnloadSceneSignature[] {
    0xC7,0x81,0xB8,0x00,0x00,0x00,0x02,0x00,0x00,0x00,
    0x8B,0x49,0x24,0xE9,0xFE,0xC4,0x00,0x00
};

template<class T>
inline bool TransitionRead(std::uintptr_t address, T& value) noexcept {
    SIZE_T copied = 0;
    return address && ReadProcessMemory(GetCurrentProcess(),
        reinterpret_cast<const void*>(address), &value, sizeof(value), &copied)
        && copied == sizeof(value);
}
template<std::size_t N>
inline bool TransitionSignature(std::uintptr_t address,
                                const std::uint8_t (&expected)[N]) noexcept {
    std::uint8_t actual[N]{};
    return TransitionRead(address, actual) && std::memcmp(actual, expected, N) == 0;
}
inline bool TransitionBuildSupported() noexcept {
    return sizeof(void*) == 4 &&
        TransitionSignature(SceneDispatcherAddress, SceneDispatcherSignature) &&
        TransitionSignature(SelectMissionAddress, SelectMissionSignature) &&
        TransitionSignature(EngineLoadSceneAddress, EngineLoadSceneSignature) &&
        TransitionSignature(EngineUnloadSceneAddress, EngineUnloadSceneSignature);
}

struct NativeSceneState {
    bool known = false;
    bool pending = false;
    bool scenePresent = false;
    std::uintptr_t engineDb = 0;
    char loadedScene[160]{};
};

// This is the CURRENT scene string, not the pending request string. EngineDb's
// native GetSceneName (v17, 0x45A4D0) returns its +0xD4 string pointer.
inline NativeSceneState ReadNativeSceneState() noexcept {
    NativeSceneState out;
    std::uint32_t sys = 0, db = 0, request = 0, name = 0, table = 0;
    std::uint32_t load = 0, unload = 0;
    std::uint8_t flags[2]{};
    if (!TransitionRead(0x0081F820u, sys) || !sys ||
        !TransitionRead(sys + 0xB8u, db) || !db ||
        !TransitionRead(db, table) || !table ||
        !TransitionRead(table + 0xA0u, load) || load != EngineLoadSceneAddress ||
        !TransitionRead(table + 0x9Cu, unload) || unload != EngineUnloadSceneAddress ||
        !TransitionRead(db + 0x24u, request) || !request ||
        !TransitionRead(request, flags) ||
        !TransitionRead(db + 0xD4u, name)) return out;
    if (name) {
        bool ended = false;
        for (std::size_t i = 0; i < sizeof(out.loadedScene); ++i) {
            if (!TransitionRead(name + i, out.loadedScene[i])) return NativeSceneState{};
            if (!out.loadedScene[i]) { ended = true; break; }
        }
        if (!ended) return NativeSceneState{};
    }
    out.known = true;
    out.pending = flags[0] != 0;
    out.scenePresent = flags[1] != 0;
    out.engineDb = db;
    return out;
}

struct RegularMission {
    const char* id;
    const char* mainScene;
    const char* preparationScene;
};
inline constexpr RegularMission NativeRegularMissions[] {
    {"M01", "M01/M01_main.gms", "M01/M01_Premission"},
    {"M02", "M02/M02_main.gms", "M02/M02_Premission"},
    {"M03", "M03/M03_main.gms", "M03/M03_Premission"},
    {"M04", "M04/M04_main.gms", "M04/M04_Premission"},
    {"M05", "M05/M05_main.gms", "M05/M05_Premission"},
    {"M06", "M06/M06_main.gms", "M06/M06_Premission"},
    {"M08", "M08/M08_main.gms", "M08/M08_Premission"},
    {"M09", "M09/M09_main.gms", "M09/M09_Premission"},
    {"M10", "M10/M10_main.gms", "M10/M10_Premission"},
    {"M11", "M11/M11_main.gms", "M11/M11_Premission"},
    {"M12", "M12/M12_main.gms", "M12/M12_Premission"}
};

inline const RegularMission* FindRegularMission(const char* mainScene) noexcept {
    if (mainScene) for (const auto& candidate : NativeRegularMissions)
        if (_stricmp(mainScene, candidate.mainScene) == 0) return &candidate;
    return nullptr;
}

// Engine names use both slash styles, an optional SCENES root, and may omit
// .gms. Accept no other directory, extra suffix or mission-name substitution.
inline bool NativeScenePathMatches(const char* actual, const char* expected) noexcept {
    if (!actual || !expected) return false;
    const auto stripRoot = [](const char* value) {
        return _strnicmp(value, "SCENES", 6) == 0 && (value[6] == '/' || value[6] == '\\')
            ? value + 7 : value;
    };
    actual = stripRoot(actual);
    expected = stripRoot(expected);
    const auto length = [](const char* value) {
        auto size = std::strlen(value);
        if (size >= 4 && _stricmp(value + size - 4, ".gms") == 0) size -= 4;
        return size;
    };
    const auto size = length(actual);
    if (!size || size != length(expected)) return false;
    for (std::size_t i = 0; i < size; ++i) {
        auto a = actual[i], b = expected[i];
        if (a == '\\') a = '/';
        if (b == '\\') b = '/';
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return false;
    }
    return true;
}

enum class QueueMissionResult {
    Queued, InvalidMission, UnsupportedBuild, NotReady, Busy, ProfileNotReady
};

// Call on the game's render/main thread after original EndScene returns, never
// on the DLL worker thread. Selects the campaign record, preserving difficulty,
// then uses the same native dispatcher as the UI. That dispatcher clears UI
// pause state and calls deferred UnloadScene+LoadScene. Teardown happens later
// in engine ControlSceneChange (0x45E320), not inside this call.
//
// The first scene is the native premission resource scene. Call
// AdvanceQueuedMission on subsequent frames until MainQueued, then wait for the
// actual requested main scene. No user briefing/loadout interaction is needed.
// Skipping this stage loses weapon geometry when the engine purges resources.
inline QueueMissionResult QueueMission(const char* mainScene) noexcept {
    const auto* mission = FindRegularMission(mainScene);
    if (!mission) return QueueMissionResult::InvalidMission;
    if (!TransitionBuildSupported() || !LoadoutBuildSupported())
        return QueueMissionResult::UnsupportedBuild;
    const auto scene = ReadNativeSceneState();
    if (!scene.known) return QueueMissionResult::NotReady;
    if (scene.pending) return QueueMissionResult::Busy;

    std::uint32_t gd = 0, ui = 0, uiRoot = 0, sound = 0;
    if (!TransitionRead(0x0081F83Cu, gd) || !gd ||
        !TransitionRead(gd + 0xA1Cu, ui) || !ui ||
        !TransitionRead(ui + 4u, uiRoot) || !uiRoot ||
        !TransitionRead(gd + 0xA34u, sound) || !sound)
        return QueueMissionResult::NotReady;
    const auto manager = std::uintptr_t(gd) + 0xA58u;
    std::uint32_t difficulty = 0;
    std::int32_t selected = -1;
    char profile[64]{};
    if (!TransitionRead(manager + 0x5C0Cu, difficulty) || difficulty > 3 ||
        !TransitionRead(manager + difficulty * 0x16F0u + 0x6Cu, selected) ||
        selected < 0 || selected > 12 || !TransitionRead(manager + 8u, profile) ||
        !profile[0] || !std::memchr(profile, 0, sizeof(profile)) ||
        _stricmp(profile, "SingleSceneRun") == 0)
        return QueueMissionResult::ProfileNotReady;

    const auto select = reinterpret_cast<SelectMissionMethod>(SelectMissionAddress);
    if (select(reinterpret_cast<void*>(manager), mission->id) == -1)
        return QueueMissionResult::InvalidMission;
    reinterpret_cast<SceneDispatcherMethod>(SceneDispatcherAddress)(mission->preparationScene);
    return QueueMissionResult::Queued;
}

enum class AdvanceMissionResult {
    Waiting, MainQueued, InvalidMission, UnsupportedBuild, NotReady,
    ProfileNotReady, PreparationFailed
};

// Same thread/timing requirement as QueueMission. The second dispatch triggers
// the existing scene-request hook synchronously, so callers must mark it as an
// authorized internal request. Once MainQueued is returned, stop advancing.
inline AdvanceMissionResult AdvanceQueuedMission(const char* mainScene,
                                                 LoadoutDiagnostics* diagnostics = nullptr) noexcept {
    LoadoutDiagnostics local{};
    auto& out = diagnostics ? *diagnostics : local;
    out = {};
    const auto* mission = FindRegularMission(mainScene);
    if (!mission) return AdvanceMissionResult::InvalidMission;
    if (!TransitionBuildSupported() || !LoadoutBuildSupported())
        return AdvanceMissionResult::UnsupportedBuild;
    const auto scene = ReadNativeSceneState();
    if (!scene.known || scene.pending || !scene.scenePresent ||
        !NativeScenePathMatches(scene.loadedScene, mission->preparationScene))
        return AdvanceMissionResult::Waiting;

    std::uint32_t gd = 0, ui = 0, root = 0, sound = 0, difficulty = 0;
    std::int32_t selected = -1;
    char profile[64]{};
    if (!TransitionRead(0x0081F83Cu, gd) || !gd ||
        !TransitionRead(gd + 0xA1Cu, ui) || !ui ||
        !TransitionRead(ui + 4u, root) || !root ||
        !TransitionRead(gd + 0xA34u, sound) || !sound)
        return AdvanceMissionResult::NotReady;
    const auto manager = std::uintptr_t(gd) + 0xA58u;
    if (!TransitionRead(manager + 0x5C0Cu, difficulty) || difficulty > 3 ||
        !TransitionRead(manager + difficulty * 0x16F0u + 0x6Cu, selected) ||
        selected < 0 || selected > 12 || !TransitionRead(manager + 8u, profile) ||
        !profile[0] || !std::memchr(profile, 0, sizeof(profile)) ||
        _stricmp(profile, "SingleSceneRun") == 0)
        return AdvanceMissionResult::ProfileNotReady;

    if (!PrepareMissionLoadout(gd, out)) return AdvanceMissionResult::PreparationFailed;
    reinterpret_cast<SceneDispatcherMethod>(SceneDispatcherAddress)(mission->mainScene);
    return AdvanceMissionResult::MainQueued;
}

} // namespace roulette_native
