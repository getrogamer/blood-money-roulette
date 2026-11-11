#include "rules.hpp"
#include "weapon_pool.hpp"
#include <iostream>
#include <set>
#include <string>

struct Case {
    const char* label;
    bool dead;
    bool hasEvent;
    int actualWeapon;
    int requiredWeapon;
    std::string actualDisguise;
    std::string requiredDisguise;
    roulette::Verdict expected;
};

int main() {
    const Case cases[] = {
        {"living target, no event", false, false, -1, 4, "", "Suit", roulette::Pending},
        {"living target, matching nonlethal event", false, true, 4, 4, "Suit", "Suit", roulette::Pending},
        {"living target, incorrect nonlethal event", false, true, 2, 4, "Guard", "Suit", roulette::Pending},
        {"dead target, no attributed event", true, false, -1, 4, "", "Suit", roulette::Unattributed},
        {"death without event cannot pass by matching current equipment", true, false, 4, 4, "Suit", "Suit", roulette::Unattributed},
        {"matching lethal weapon and disguise", true, true, 4, 4, "Suit", "Suit", roulette::Passed},
        {"matching alternate weapon and disguise", true, true, 9, 9, "Guard", "Guard", roulette::Passed},
        {"wrong lethal weapon", true, true, 2, 4, "Suit", "Suit", roulette::WrongWeapon},
        {"unknown lethal weapon", true, true, -1, 4, "Suit", "Suit", roulette::WrongWeapon},
        {"correct weapon, wrong disguise", true, true, 4, 4, "Guard", "Suit", roulette::WrongDisguise},
        {"correct weapon, unknown disguise", true, true, 4, 4, "", "Suit", roulette::WrongDisguise},
        {"weapon mismatch wins when both requirements fail", true, true, 2, 4, "Guard", "Suit", roulette::WrongWeapon},
    };
    int failures = 0;
    for (const auto& test : cases) {
        const auto actual = roulette::Evaluate(test.dead, test.hasEvent, test.actualWeapon, test.requiredWeapon,
                                                test.actualDisguise, test.requiredDisguise);
        if (actual != test.expected) {
            std::cerr << "FAIL: " << test.label << " (expected " << test.expected << ", got " << actual << ")\n";
            ++failures;
        }
    }
    unsigned extra=0;
    auto check=[&](bool ok,const char* label){++extra;if(!ok){std::cerr<<"FAIL: "<<label<<"\n";++failures;}};
    roulette::Evidence pappy;
    pappy.hasDeath=true;pappy.deathOutfit="Gang Member";
    check(roulette::EvaluateKill(true,pappy,54,false,"Priest")==roulette::WrongDisguise,"Pappy's wrong death outfit fails without weapon evidence");
    check(roulette::EvaluateKill(false,pappy,54,false,"Priest")==roulette::Pending,"living target with stale wrong outfit stays pending");
    check(roulette::EvaluateKill(true,pappy,54,false,"Gang Member")==roulette::Unattributed,"matching outfit still requires weapon attribution");
    pappy.hasWeapon=true;pappy.weapon=2;pappy.weaponOutfit="Priest";
    check(roulette::EvaluateKill(true,pappy,54,false,"Priest")==roulette::WrongWeapon,"known wrong method keeps precedence over wrong death outfit");
    roulette::Evidence accident;
    accident.hasDeath=true;accident.deathOutfit="Guard";
    accident.accidentKnown=true;accident.accident=true;
    check(roulette::EvaluateKill(true,accident,roulette_pool::AccidentId,true,"Guard")==roulette::Passed,"observed accident death passes");
    check(roulette::EvaluateKill(false,accident,roulette_pool::AccidentId,true,"Guard")==roulette::Pending,"accident marker before death remains pending");
    check(roulette::EvaluateKill(true,accident,roulette_pool::AccidentId,true,"Suit")==roulette::WrongDisguise,"accident uses death outfit");
    check(roulette::EvaluateKill(true,accident,2,false,"Guard")==roulette::Unattributed,"accident cannot substitute for a gun kill");
    accident.hasDeath=false;
    check(roulette::EvaluateKill(true,accident,roulette_pool::AccidentId,true,"Guard")==roulette::Unattributed,"marked loaded corpse has no observed death");
    accident.hasDeath=true;accident.accidentKnown=false;
    check(roulette::EvaluateKill(true,accident,roulette_pool::AccidentId,true,"Guard")==roulette::Unattributed,"unreadable flag is not accident proof");
    accident.accidentKnown=true;accident.accident=false;
    check(roulette::EvaluateKill(true,accident,roulette_pool::AccidentId,true,"Guard")==roulette::WrongWeapon,"missing weapon event does not imply accident");
    accident.hasWeapon=true;accident.weapon=2;accident.weaponOutfit="Suit";
    check(roulette::EvaluateKill(true,accident,2,false,"Guard")==roulette::Passed,"death outfit takes precedence over trigger outfit");
    check(roulette::EvaluateKill(true,accident,2,false,"Suit")==roulette::WrongDisguise,"changing disguise before delayed death fails");
    check(roulette::EvaluateKill(true,accident,roulette_pool::AccidentId,true,"Guard")==roulette::WrongWeapon,"ordinary gun kill fails accident condition");
    accident.accident=true;
    check(roulette::EvaluateKill(true,accident,roulette_pool::AccidentId,true,"Guard")==roulette::Passed,"native accident can carry an explosion weapon event");
    const int nativeVariants[][2]={{3,2},{186,18},{49,48},{285,48},{313,37},{314,39},{315,202},{316,201},{317,55},{318,46},{319,235}};
    for(const auto& pair:nativeVariants)check(roulette_pool::CanonicalType(pair[0])==pair[1],"native pickup/used weapon identity");
    check(roulette_pool::CanonicalType(200)==200,"meat cleaver is not hammer");
    check(roulette_pool::CanonicalType(312)==312,"antidote must not become baseball bat");
    const auto vintage=roulette_pool::ForScene("M01/M01_main");
    std::set<int> vintageIds;
    for(const auto& method:vintage)vintageIds.insert(method.id);
    check(vintageIds==std::set<int>{2,38,54,8,39,32,26,201,42,18,36,roulette_pool::AccidentId},"Vintage Year includes all mapped lethal weapons and accident");
    check(vintage.size()==vintageIds.size(),"Vintage Year pool has no duplicate weighting");
    for(int id:{1,2,3,4,5,6,8,9,10,11,12}){
        std::string scene="M"+std::string(id<10?"0":"")+std::to_string(id)+"_main";
        auto pool=roulette_pool::ForScene(scene);std::set<int> unique;
        for(const auto& method:pool){
            check(std::string(method.label)!="Unknown weapon","every pooled weapon has a label");
            check(unique.insert(method.id).second,"mission pool has unique methods");
        }
        check(unique.count(roulette_pool::AccidentId)==1,"every regular mission includes accidents");
    }
    auto wedding=roulette_pool::ForScene("M09/M09_main");
    check(std::none_of(wedding.begin(),wedding.end(),[](const auto& m){return m.id==42;}),"PC wedding excludes unavailable kitchen knife");
    auto cards=roulette_pool::ForScene("M10/M10_main");
    // Rogue setup removes unconfirmed standard equipment. A mapped pickup
    // must survive even when 47 starts without any standard gear.
    cards.erase(std::remove_if(cards.begin(),cards.end(),[](const auto& m){
        return m.source==roulette_pool::Source::StandardEquipment;
    }),cards.end());
    check(std::count_if(cards.begin(),cards.end(),[](const auto& m){
        return m.id==8 && m.source==roulette_pool::Source::PlacedWeapon && m.maxUses==1;
    })==1,"House of Cards placed mine survives unavailable starting equipment without duplicate weighting");
    const auto cardsMap=roulette_pool::MapWeapons("M10/M10_main");
    std::set<int> cardsMapIds;
    for(const auto& method:cardsMap)cardsMapIds.insert(method.id);
    check(cardsMapIds==std::set<int>{8,12,13,36},"House of Cards has all four mapped lethal methods");
    check(std::all_of(vintage.begin(),vintage.end(),[](const auto& m){
        return m.id!=8 || (m.source==roulette_pool::Source::StandardEquipment && m.maxUses==1);
    }),"other mission mines remain standard equipment with one-assignment cap");
    check(roulette_pool::Describe(8).maxUses==1 && roulette_pool::Describe(54).maxUses==2,"limited equipment assignment caps");
    if (failures) return 1;
    std::cout << "PASS: all " << (sizeof(cases) / sizeof(cases[0])) << " roulette verdict cases\n";
    std::cout << "PASS: "<<extra<<" accident and weapon-pool checks\n";
    return 0;
}
