#ifndef HITMAN_ROULETTE_WEAPON_POOL_HPP
#define HITMAN_ROULETTE_WEAPON_POOL_HPP

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <string>
#include <vector>

// World-weapon availability comes from the thirteen official HITMAPS node
// responses saved under work/hitmaps. See WEAPON-POOLS.txt for source URLs,
// node IDs, platform exclusions, and limitations of environmental attribution.
namespace roulette_pool {

inline constexpr int AccidentId = -1000; // Mod condition; never a native item ID.
enum class Kind { Weapon, Poison, Explosive, Accident };
enum class Source { StandardEquipment, OptionalLoadout, PlacedWeapon, NPCCarried, Environment };

struct Method {
    int id;
    const char* label;
    Kind kind;
    Source source;
    const char* holder;
    unsigned maxUses; // 0 = no assignment cap; ammunition is not modelled here.
};

// Native Steam item IDs. In particular, the public ReHitman enum starts NoType
// at 1, whereas this build's native NoType is 0. Used melee variants must count
// as the same weapon after the first kill changes the item's visual state.
inline int CanonicalType(int raw) {
    switch (raw) {
        case 3: return 2;       // Silverballer pickup variant.
        case 186: return 18;    // Duplicate snub-nosed template.
        case 49: case 285: return 48; // Cane sword forms.
        case 313: return 37;    // Used baseball bat.
        case 314: return 39;    // Used fire extinguisher.
        case 315: return 202;   // Used shovel.
        case 316: return 201;   // Used hammer.
        case 317: return 55;    // Used hedge cutter.
        case 318: return 46;    // Used pickaxe.
        case 319: return 235;   // Used screwdriver.
        default: return raw;
    }
}

inline const char* Label(int type) {
    switch (CanonicalType(type)) {
        case AccidentId: return "Accident";
        case 2: return "Silverballer";
        case 4: return "W2000 Sniper";
        case 5: return "SMG Tactical";
        case 6: return "M4";
        case 7: return "SP12 Shotgun";
        case 8: return "RU-AP Mine";
        case 11: return "Desert Eagle";
        case 12: return "SLP.40 Pistol";
        case 13: return "SLP.40 .S";
        case 14: return "Real WWI Pistol";
        case 16: return "Nailer";
        case 17: return "Six Shooter";
        case 18: return "Snub Nosed";
        case 19: return "Bull.480";
        case 20: return "Custom 1911";
        case 24: return "FN-2000";
        case 25: return "M14";
        case 26: return "Shotgun";
        case 27: return "SG552";
        case 29: return "Elephant Rifle";
        case 30: return "Dragunov";
        case 31: return "Kazo TRG";
        case 32: return "SAF SMG";
        case 33: return "MP5";
        case 34: return "MP7";
        case 35: return "MP9";
        case 36: return "TMP";
        case 37: return "Baseball Bat";
        case 38: return "Fiber Wire";
        case 39: return "Fire Extinguisher";
        case 42: return "Kitchen Knife";
        case 46: return "Pickaxe";
        case 48: return "Cane Sword";
        case 54: return "Poison Syringe";
        case 55: return "Hedge Cutter";
        case 188: return "Stiletto";
        case 200: return "Meat Cleaver";
        case 201: return "Hammer";
        case 202: return "Shovel";
        case 235: return "Screwdriver";
        default: return "Unknown weapon";
    }
}

inline Method Describe(int id, Source source = Source::PlacedWeapon, const char* holder = "") {
    id = CanonicalType(id);
    Kind kind = id == AccidentId ? Kind::Accident : id == 54 ? Kind::Poison :
                id == 8 ? Kind::Explosive : Kind::Weapon;
    return {id, Label(id), kind, source, holder, id == 8 ? 1u : id == 54 ? 2u : 0u};
}

inline void Add(std::vector<Method>& pool, int id, Source source = Source::PlacedWeapon,
                const char* holder = "") {
    id = CanonicalType(id);
    if (std::none_of(pool.begin(), pool.end(), [id](const Method& method) { return method.id == id; }))
        pool.push_back(Describe(id, source, holder));
}

inline void AddAll(std::vector<Method>& pool, std::initializer_list<int> ids,
                   Source source = Source::PlacedWeapon) {
    for (int id : ids) Add(pool, id, source);
}

inline int MissionIndex(std::string scene) {
    std::transform(scene.begin(), scene.end(), scene.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    for (int mission : {0,1,2,3,4,5,6,8,9,10,11,12,13}) {
        const std::string key = "m" + std::string(mission < 10 ? "0" : "") + std::to_string(mission);
        const auto pos = scene.find(key);
        if (pos != std::string::npos && (pos + key.size() == scene.size() ||
            !std::isdigit(static_cast<unsigned char>(scene[pos + key.size()])))) return mission;
    }
    return -1;
}

// Silverballer is included in standard equipment because this mod explicitly
// tells the player to bring it. Other custom guns must be enabled only when
// the caller has verified the selected/available loadout.
inline std::vector<Method> ForScene(const std::string& scene, bool includeOptionalLoadout = false) {
    std::vector<Method> pool;
    const int mission = MissionIndex(scene);
    if (mission < 0) return pool;
    if (mission == 13) {
        // Requiem is a forced combat sequence with a fixed loadout. Keep the
        // assignment pool conservative; map weapons remain in MapWeapons().
        Add(pool, 2, Source::StandardEquipment);
        return pool;
    }
    if (mission == 0) {
        // The tutorial gates inventory and weapon pickups behind instructions.
        Add(pool, 38, Source::StandardEquipment);
        return pool;
    }
    AddAll(pool, {2,38,54}, Source::StandardEquipment);
    // M10 has a mapped mine beside its room 701 ICA crate (HITMAPS 49253).
    // Add it as a world pickup below so starting-inventory filtering cannot
    // remove an available method. The conservative one-assignment cap remains.
    if (mission != 10) Add(pool, 8, Source::StandardEquipment);
    if (includeOptionalLoadout) AddAll(pool, {4,5,6,7}, Source::OptionalLoadout);
    switch (mission) {
        case 1:
            AddAll(pool, {39,32,26,201,42});
            Add(pool, 18, Source::NPCCarried, "Don Fernando Delgado");
            Add(pool, 36, Source::NPCCarried, "Manuel Delgado");
            break;
        case 2: AddAll(pool, {42,12,36}); break;
        case 3:
            AddAll(pool, {201,33,16,12});
            Add(pool, 14, Source::PlacedWeapon, "Collect from the receptionist");
            Add(pool, 235, Source::NPCCarried, "Worker");
            break;
        case 4: AddAll(pool, {12,36}); break;
        case 5:
            AddAll(pool, {37,42,34,16,12});
            Add(pool, 55, Source::NPCCarried, "Lady working on the hedge");
            break;
        case 6:
            AddAll(pool, {31,42,35,27,12});
            Add(pool, 11, Source::NPCCarried, "Raymond Kulinsky");
            break;
        case 8:
            AddAll(pool, {19,39,24,42,26,202,18});
            Add(pool, 11, Source::NPCCarried, "Skip Muldoon");
            break;
        case 9:
            // HITMAPS explicitly marks the kitchen knife unavailable on PC.
            AddAll(pool, {29,26,202});
            Add(pool, 17, Source::NPCCarried, "Armed guests and wedding gang");
            break;
        case 10:
            AddAll(pool, {12,36});
            Add(pool, 8, Source::PlacedWeapon, "Beside ICA crate in room 701");
            Add(pool, 13, Source::NPCCarried, "Hendrik Schmutz");
            break;
        case 11:
            AddAll(pool, {11,30,200,33,34,12,188});
            Add(pool, 48, Source::NPCCarried, "Vaana Ketlyn");
            Add(pool, 24, Source::NPCCarried, "Anthony Martinez's rifle suitcase");
            break;
        case 12:
            AddAll(pool, {42,25,33,16,12});
            Add(pool, 20, Source::NPCCarried, "Mark Parchezzi III");
            Add(pool, 11, Source::NPCCarried, "Daniel Morris");
            break;
    }
    // Generic native accident classification, not an unverifiable requirement
    // for a particular propane cylinder, winch, falling object, or fire.
    Add(pool, AccidentId, Source::Environment);
    return pool;
}

// Complete mapped lethal inventory for the two special missions, available to
// callers that explicitly support their scripted pickup/progression rules.
inline std::vector<Method> MapWeapons(const std::string& scene) {
    const int mission = MissionIndex(scene);
    if (mission != 0 && mission != 13) {
        auto pool = ForScene(scene);
        pool.erase(std::remove_if(pool.begin(), pool.end(), [](const Method& m) {
            return m.source == Source::StandardEquipment || m.source == Source::OptionalLoadout ||
                   m.source == Source::Environment;
        }), pool.end());
        return pool;
    }
    std::vector<Method> pool;
    if (mission == 0) {
        AddAll(pool, {37,30,39,201,42,8,26,12,54,36});
        Add(pool, 11, Source::NPCCarried, "Scoop");
    } else {
        AddAll(pool, {201,55,42,235,202});
        Add(pool, 20, Source::NPCCarried, "Alexander Leland Cayne");
    }
    return pool;
}

} // namespace roulette_pool
#endif
