#pragma once

#include <array>
#include <cstdint>
#include <string>
#include "names.hpp"

// Supported Steam x86 build. These identities are ZHM3HmAs objects, not the
// ZHM3ClothBundle pickup meshes or arbitrary objects resolved from actor+0x904.
namespace RouletteDisguise {
using Address = std::uintptr_t;
inline constexpr Address kHmAsVtable = 0x78A4D4;
inline constexpr Address kHmAsClassGetter = 0x5D0210;
inline constexpr std::array<unsigned char, 6> kHmAsClassGetterBytes = {
    0xA1, 0x00, 0xE0, 0x9A, 0x00, 0xC3
};
inline constexpr Address kIsWearingClothes = 0x631B60;
inline constexpr std::array<unsigned char, 12> kIsWearingClothesBytes = {
    0x8A, 0x81, 0x3C, 0x0A, 0x00, 0x00, 0xC0, 0xE8, 0x02, 0x24, 0x01, 0xC3
};

struct Identity {
    bool nativeType = false;
    bool known = false; // Only these identities may be offered as requirements.
    std::string key;
    std::string label = "Unknown disguise";
    std::string rawName;
    std::string ancestry;
};

inline bool Digits(const std::string& s, std::size_t start) {
    if (start == s.size()) return false;
    for (std::size_t i = start; i < s.size(); ++i)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

inline std::string Token(const std::string& raw) {
    auto n = RouletteNames::Lower(RouletteNames::Leaf(raw));
    // Clone suffixes describe instances, not a new costume. Do not remove any
    // other suffix: e.g. PartyGuard_01_03 and PartyGuard_01_04 differ.
    const auto clone = n.find('#');
    if (clone != std::string::npos && Digits(n, clone + 1)) n.resize(clone);
    for (const char* prefix : {"hm3as_", "hmas_", "hmas"}) {
        const std::string p(prefix);
        if (n.compare(0, p.size(), p) == 0) { n.erase(0, p.size()); break; }
    }
    return n;
}

inline bool NumberedFamily(const std::string& n, const char* stem) {
    const std::string s(stem);
    return n == s || (n.compare(0, s.size(), s) == 0 &&
        n.size() > s.size() && n[s.size()] == '_' && Digits(n, s.size() + 1));
}

// Exact family boundaries prevent an unknown name such as BodyguardCustom_01
// from silently becoming an ordinary Bodyguard. These aliases cover every HmAs
// resource referenced in the installed M01-M12 PRPs (M07 is not a mission).
inline std::string KnownLabel(const std::string& raw) {
    const auto n = Token(raw);
    struct Entry { const char* token; const char* label; };
    static const Entry exact[] = {
        {"guestmale_04_vip", "VIP Guest"}, {"guestmale_05_vip", "VIP Guest"},
        {"guestmale_06_vip", "VIP Guest"},
        {"operaactor_01", "Actor"}, {"operaactor_02-mauser", "Executioner"},
        {"assassincostumemale_01_purple_raymond", "Raymond's bird costume"},
        {"assassincostumemale_01_red_deliveryguy", "Delivery bird costume"},
        {"assassincostumemale_01_yellow_guards", "Yellow bird guard"},
        {"guestmale_01_cia", "CIA Agent"},
        {"partyguard_01_01", "Guard Hell"}, {"partyguard_01_02", "Guard Hell"},
        {"partyguard_01_03", "Guard Heaven"}, {"partyguard_01_04", "Guard Office"}
    };
    for (const auto& e : exact) if (n == e.token) return e.label;
    static const Entry families[] = {
        {"soldierchileanmilitia", "VIP Guard"}, {"chileanguard", "Guard"},
        {"druglabworker", "Worker"}, {"tvcrewmale", "TV Crew"}, {"chemist", "Chemist"},
        {"bodyguardxmas", "Christmas Guard"}, {"bodyguard", "Bodyguard"},
        {"photographermale", "Photographer"}, {"santa", "Santa"}, {"guestmale", "Guest"},
        {"guardopera", "Guard"}, {"operaworker", "Worker"},
        {"bodyguardpatient", "Patient's bodyguard"}, {"guardhospitalmale", "Clinic Security"},
        {"civilianpatientmale", "Patient's robes"}, {"therapist", "Therapist"}, {"warden", "Orderly"},
        {"bodyguardfbi_01", "FBI agent"}, {"clown", "Clown"}, {"garbageman", "Garbageman"},
        {"poolcleaner", "Poolcleaner"}, {"caterermale", "Caterer"},
        {"partyguestmale_blues", "Blues Costume"}, {"partyguestmale_salsa", "Salsa Costume"},
        {"partyguestmale_rock", "Rock Costume"}, {"policemale", "Policeman"},
        {"crewengine", "Engineer"}, {"crewsailor", "Sailor"},
        {"waitervip", "1st Class Purser"}, {"waitergator", "Purser"},
        {"civilianpartyguestmale", "Tuxedo"}, {"eliteweddinggangmember", "Gang Member"},
        {"weddinggangmember", "Gang Member"}, {"civilianredneckguestmale", "Guest"},
        {"priestredneck", "Priest"}, {"afrikaaner", "Hendrik Schmutz"},
        {"bodyguardsheik", "Sheik's Bodyguard"}, {"guardcasinomale", "Casino Security"},
        {"casinostaffmale", "Casino Staff"},
        {"guestmale_01_heaven", "Guest Heaven"}, {"guestmale_01_hell", "Guest Hell"},
        {"officesecurity", "Guard Office"}, {"staff_01_chef", "Staff"}, {"staff_01_waiter", "Staff"},
        {"bodyguardsecretservice", "Secret Service"}, {"soldierusmarine", "US Marine"},
        {"museumstaffmale", "Museum Staff"}, {"officestaffseniormale", "Office Staff"},
        {"janitor", "Janitor"}, {"carpenter", "Carpenter"}, {"chef", "Chef"}, {"waiter", "Waiter"}
    };
    for (const auto& e : families) if (NumberedFamily(n, e.token)) return e.label;
    return {};
}

inline bool GenericNode(const std::string& raw) {
    auto n = RouletteNames::Lower(RouletteNames::Leaf(raw));
    const auto clone = n.find('#');
    if (clone != std::string::npos && Digits(n, clone + 1)) n.resize(clone);
    if (n.empty() || n == "ground" || n == "geom" || n == "root" || n == "group" ||
        n == "characters" || n == "actor" || n == "actors" || n == "clothbundle" ||
        n == "clothbundles" || n == "partyclothbundles" || n == "hitmanas" ||
        n == "hmas") return true;
    // Only the final leaf is checked. A legitimate full HmAs path often contains
    // a .zip parent directory and must still be accepted.
    for (const char* extension : {".zip", ".gms", ".prp", ".oct", ".loc"}) {
        const std::string e(extension);
        if (n.size() >= e.size() && n.compare(n.size() - e.size(), e.size(), e) == 0) return true;
    }
    return false;
}

// Callbacks return zero/empty on unreadable memory. No game functions are called.
template<class Read32>
inline bool IsHmAs(Address object, Read32 read32) {
    return object >= 0x10000 && read32(object) == kHmAsVtable &&
           read32(kHmAsVtable + 13u * 4u) == kHmAsClassGetter;
}

// Native IsWearingClothes (actor vslot434). Bit8 is enabled for pickup on a
// downed actor; requiring it would wrongly exclude every currently awake NPC.
template<class Read8>
inline bool EligibleActor(Address actor, Read8 read8) {
    return actor >= 0x10000 && (read8(actor + 0xA3C) & 4u) != 0;
}

template<class Read32, class ReadText>
inline Identity Inspect(Address object, Read32 read32, ReadText text) {
    Identity result;
    // Unknown current outfits can never equal one another or an offered label.
    // Lifetime is one scene; a new scene always rebuilds the requirement pool.
    result.key = "#outfit-object:" + std::to_string(object);
    result.nativeType = IsHmAs(object, read32);
    if (!result.nativeType) return result;

    Address geom = static_cast<Address>(read32(object + 4));
    std::array<Address, 16> visited{};
    for (std::size_t depth = 0; depth < visited.size() && geom >= 0x10000; ++depth) {
        bool repeated = false;
        for (std::size_t i = 0; i < depth; ++i) if (visited[i] == geom) repeated = true;
        if (repeated) break;
        visited[depth] = geom;
        const auto raw = text(static_cast<Address>(read32(geom + 0x6C)));
        if (!raw.empty()) {
            if (!result.ancestry.empty()) result.ancestry += " <- ";
            result.ancestry += raw;
        }
        if (result.rawName.empty() && !GenericNode(raw)) result.rawName = raw;
        geom = static_cast<Address>(read32(geom + 0x50));
    }
    if (result.rawName.empty()) return result;
    const auto label = KnownLabel(result.rawName);
    if (label.empty()) return result;
    result.known = true;
    result.label = label;
    result.key = label;
    return result;
}
}
