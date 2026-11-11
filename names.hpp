#pragma once
#include <algorithm>
#include <cctype>
#include <string>

// Internal names verified against the installed missions' PRP/LOC resources.
// This file supplies presentation/canonical disguise labels, not actor IDs.
namespace RouletteNames {
inline std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
inline bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
inline std::string Leaf(std::string text) {
    while (!text.empty() && (text.back() == '/' || text.back() == '\\' || text.back() == '!')) text.pop_back();
    auto cut = text.find_last_of("/\\!");
    auto leaf = cut == std::string::npos ? text : text.substr(cut + 1);
    if (Lower(leaf) == "ground" && cut != std::string::npos) return Leaf(text.substr(0, cut));
    return leaf;
}
inline std::string Readable(std::string raw) {
    raw = Leaf(raw);
    for (const char* prefix : {"HM3AS_", "HMAS_", "HMAS", "TEMPL_", "TMPL_", "Modifiable_"}) {
        const std::string p(prefix);
        if (raw.compare(0, p.size(), p) == 0) { raw.erase(0, p.size()); break; }
    }
    std::string out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == '_' || c == '#') { if (!out.empty() && out.back() != ' ') out += ' '; continue; }
        if (std::isupper(c) && i && std::islower(static_cast<unsigned char>(raw[i - 1])) && !out.empty() && out.back() != ' ') out += ' ';
        if (c >= 32 && c < 127) out += static_cast<char>(c);
    }
    return out;
}

inline std::string Mission(const std::string& scene) {
    const auto s = Lower(scene);
    struct Entry { const char* key; const char* label; };
    static const Entry entries[] = {
        {"m00", "Death of a Showman"}, {"m01", "A Vintage Year"},
        {"m02", "You Better Watch Out..."}, {"m03", "Curtains Down"},
        {"m04", "Flatline"}, {"m05", "A New Life"}, {"m06", "The Murder of Crows"},
        {"m08", "Death on the Mississippi"}, {"m09", "Till Death Do Us Part"},
        {"m10", "A House of Cards"}, {"m11", "A Dance with the Devil"},
        {"m12", "Amendment XXV"}, {"m13", "Requiem"}
    };
    for (const auto& entry : entries) if (Has(s, entry.key)) return entry.label;
    return "Hitman Roulette";
}

// Equal labels represent interchangeable variants of the same known disguise.
// Unknown names retain their variant suffix so unrelated disguises are not merged.
inline std::string Disguise(const std::string& raw) {
    const auto n = Lower(Leaf(raw));
    if (n.empty()) return "Unknown disguise";
    if (Has(n, "hitman") || n == "suit" || n == "originalsuit") return "Suit";
    struct Entry { const char* key; const char* label; };
    static const Entry entries[] = {
        {"soldierchileanmilitia", "VIP Guard"}, {"chileanguard", "Guard"},
        {"druglabworker", "Worker"}, {"tvcrewmale", "TV Crew"}, {"tvcrew", "TV Crew"},
        {"chemist", "Chemist"},
        {"bodyguardxmas", "Christmas Guard"}, {"xmasguard", "Christmas Guard"},
        {"photographer", "Photographer"}, {"santa", "Santa"}, {"vipguest", "VIP Guest"},
        {"guestmale_04_vip", "VIP Guest"}, {"guestmale_05_vip", "VIP Guest"}, {"guestmale_06_vip", "VIP Guest"},
        {"operaactor_02", "Executioner"}, {"executioner", "Executioner"},
        {"operaactor", "Actor"}, {"guardopera", "Guard"}, {"operaguard", "Guard"}, {"operaworker", "Worker"},
        {"bodyguardpatient", "Patient's bodyguard"}, {"patientbodyguard", "Patient's bodyguard"},
        {"guardhospital", "Clinic Security"}, {"civilianpatient", "Patient's robes"},
        {"civlianpatient", "Patient's robes"}, {"therapist", "Therapist"}, {"warden", "Orderly"},
        {"bodyguardfbi", "FBI agent"}, {"fbi", "FBI agent"}, {"clown", "Clown"},
        {"garbageman", "Garbageman"}, {"poolcleaner", "Poolcleaner"}, {"caterer", "Caterer"},
        {"purple", "Raymond's bird costume"}, {"birdpurple", "Raymond's bird costume"},
        {"red_delivery", "Delivery bird costume"}, {"birdred", "Delivery bird costume"},
        {"yellow_guards", "Yellow bird guard"}, {"birdyellow", "Yellow bird guard"},
        {"blues", "Blues Costume"}, {"salsa", "Salsa Costume"}, {"rock", "Rock Costume"},
        {"crewengine", "Engineer"}, {"engineroomcrew", "Engineer"},
        {"crewsailor", "Sailor"}, {"sailor", "Sailor"},
        {"waitervip", "1st Class Purser"}, {"vipwaiter", "1st Class Purser"}, {"waitergator", "Purser"},
        {"civilianpartyguest", "Tuxedo"}, {"tuxedo", "Tuxedo"},
        {"eliteweddinggangmember", "Gang Member"}, {"weddinggangmember", "Gang Member"},
        {"civilianredneckguest", "Guest"}, {"priestredneck", "Priest"},
        {"afrikaaner", "Hendrik Schmutz"}, {"afrikaner", "Hendrik Schmutz"}, {"africaaner", "Hendrik Schmutz"},
        {"bodyguardsheik", "Sheik's Bodyguard"}, {"guardcasinomale", "Casino Security"},
        {"guardcasino", "Casino Security"}, {"casinostaff", "Casino Staff"}, {"waitercasino", "Senior Casino Staff"},
        {"guestmale_01_cia", "CIA Agent"}, {"guestmale_cia", "CIA Agent"},
        {"guestmale_01_heaven", "Guest Heaven"}, {"guestmaleheaven", "Guest Heaven"},
        {"guestmale_01_hell", "Guest Hell"}, {"guestmalehell", "Guest Hell"},
        {"partyguard_01_01", "Guard Hell"}, {"partyguard_01_02", "Guard Hell"},
        {"partyguard_01_03", "Guard Heaven"}, {"partyguard_01_04", "Guard Office"},
        {"partyguardheaven", "Guard Heaven"}, {"partyguardhell", "Guard Hell"},
        {"officesecurity", "Guard Office"}, {"staff_01_chef", "Staff"}, {"staff_01_waiter", "Staff"},
        {"staffchef", "Staff"}, {"staffwaiter", "Staff"},
        {"bodyguardsecretservice", "Secret Service"}, {"secretservice", "Secret Service"},
        {"soldierusmarine", "US Marine"}, {"usmarine", "US Marine"},
        {"museumstaffmale", "Museum Staff"}, {"officestaffseniormale", "Office Staff"},
        {"janitor", "Janitor"}, {"carpenter", "Carpenter"}, {"gardener", "Gardener"},
        {"limodriver", "Limo Driver"}, {"priest", "Priest"},
        {"bodyguard", "Bodyguard"}, {"police", "Policeman"}, {"chef", "Chef"},
        {"waiter", "Waiter"}, {"guestmale", "Guest"}
    };
    for (const auto& entry : entries) if (Has(n, entry.key)) return entry.label;
    return Readable(raw);
}

// Actor parent names may use spaces/underscores and add clone suffixes (#01).
// Retain digits belonging to the original actor, such as Target1 and GangMember_06.
inline std::string TargetToken(const std::string& raw) {
    auto leaf = Leaf(raw);
    const auto clone = leaf.find('#');
    if (clone != std::string::npos) leaf.resize(clone);
    std::string token;
    for (unsigned char c : leaf) if (std::isalnum(c)) token += static_cast<char>(std::tolower(c));
    return token;
}
inline bool NumberedTarget(const std::string& token, const char* stem) {
    const std::string base(stem);
    if (token.compare(0, base.size(), base) != 0) return false;
    return std::all_of(token.begin() + base.size(), token.end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; });
}

inline std::string Target(const std::string& raw, const std::string& scene, int fallbackIndex = 0) {
    const auto n = TargetToken(raw);
    const auto s = Lower(scene);
    if (Has(s, "m00") && (Has(n, "swing") || Has(n, "clarence"))) return "Joseph Clarence";
    if (Has(s, "m01")) {
        if (Has(n, "donchileanson") || Has(n, "manuel")) return "Manuel Delgado";
        if (Has(n, "donchilean") || Has(n, "fernando") || n == "don") return "Fernando Delgado";
    }
    if (Has(s, "m02")) {
        if (Has(n, "govenor") || Has(n, "governor") || Has(n, "chad")) return "Chad Bingham Jr.";
        if (Has(n, "pornboss") || Has(n, "dehavilland")) return "Lorne de Havilland";
    }
    if (Has(s, "m03")) {
        if (Has(n, "operasinger") || Has(n, "alvaro")) return "Alvaro D'Alvade";
        if (Has(n, "ambassador") || Has(n, "delahunt")) return "Richard Delahunt";
    }
    if (Has(s, "m04")) {
        if (n == "target1" || NumberedTarget(n, "target1fat") || Has(n, "carmine")) return "Carmine DeSalvo";
        if (n == "target2" || NumberedTarget(n, "target2small") || Has(n, "rudy")) return "Rudy Menzana";
        if (n == "target3" || NumberedTarget(n, "target3tall") || Has(n, "lorenzo")) return "Lorenzo Lombardo";
    }
    if (Has(s, "m05") && (Has(n, "witness") || Has(n, "vinnie"))) return "Vinnie Sinistra";
    if (Has(s, "m06")) {
        if (Has(n, "assassinleader") || Has(n, "assassinalbino") || Has(n, "purayah")) return "Mark Purayah II";
        if (Has(n, "assassinfemale") || Has(n, "angelina")) return "Angelina Mason";
        if (Has(n, "assassinmale") || Has(n, "raymond")) return "Raymond Kulinsky";
    }
    if (Has(s, "m08")) {
        if (Has(n, "boatgangboss") || Has(n, "skip")) return "Skip Muldoon";
        if (Has(n, "boatgangmember")) {
            const auto number = n.find_first_of("0123456789", n.find("boatgangmember") + 14);
            if (number == std::string::npos) return "Gator Gang Member";
            const auto end = n.find_first_not_of("0123456789", number);
            auto digits = n.substr(number, end == std::string::npos ? end : end - number);
            const auto nonzero = digits.find_first_not_of('0');
            return "Gator Gang Member " + (nonzero == std::string::npos ? "0" : digits.substr(nonzero));
        }
    }
    if (Has(s, "m09")) {
        if (Has(n, "groom") || Has(n, "buddy")) return "Buddy Muldoon";
        if (Has(n, "weddinggangboss") || Has(n, "pappy")) return "Pappy LeBlanc";
    }
    if (Has(s, "m10")) {
        if (Has(n, "afrik") || Has(n, "afric") || Has(n, "schmutz")) return "Hendrik Schmutz";
        if (NumberedTarget(n, "sheik") || Has(n, "alkhalifa")) return "Sheikh Al-Khalifa";
        if (NumberedTarget(n, "scientist") || Has(n, "lateef")) return "Tariq Abdul Lateef";
    }
    if (Has(s, "m11")) {
        if (Has(n, "bartenderassassin") || Has(n, "maynard")) return "Maynard John";
        if (Has(n, "ciaagent") || Has(n, "agentcia") || Has(n, "martinez")) return "Anthony Martinez";
        if (Has(n, "partyarranger") || Has(n, "vaana")) return "Vaana Ketlyn";
        if (Has(n, "partygirlassassin") || NumberedTarget(n, "eve")) return "Eve";
    }
    if (Has(s, "m12")) {
        if (Has(n, "assassinalbino") || Has(n, "parchezzi")) return "Mark Parchezzi III";
        if (Has(n, "mrx") || Has(n, "morris")) return "Daniel Morris";
    }
    if (Has(s, "m13")) {
        if (Has(n, "wheelchairguy") || Has(n, "cayne")) return "Alexander Leland Cayne";
        if (Has(n, "journalist")) return "Rick Henderson";
        if (Has(n, "priest")) return "Priest";
    }
    if (!n.empty() && n != "actor" && n != "geom" && n != "ground") return Readable(raw);
    return "Target " + std::to_string(fallbackIndex + 1);
}
}
