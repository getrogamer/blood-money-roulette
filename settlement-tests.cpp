#include "rules.hpp"
#include "evidence_settlement.hpp"
#include <cstdint>
#include <iostream>

namespace {
int checked = 0;
int failures = 0;

void Expect(const char* label, roulette::Verdict actual, roulette::Verdict expected) {
    ++checked;
    if (actual != expected) {
        ++failures;
        std::cerr << "FAIL: " << label << " (expected " << expected << ", got " << actual << ")\n";
    }
}

roulette::Verdict Assess(bool dead, const roulette::Evidence& evidence, std::uint64_t age,
                        bool accident = false) {
    const auto immediate = roulette::EvaluateKill(dead, evidence, accident ? -1000 : 38,
                                                  accident, "Worker");
    return roulette::Settle(immediate, age);
}
}

int main() {
    using namespace roulette;
    Evidence garrote;
    garrote.hasDeath = true;
    garrote.deathOutfit = "Worker";

    // Reproduces the observed seated-Fernando call order: CharacterKilled is
    // emitted before the finishing animation calls the native weapon recorder.
    Expect("early native death waits for animation", Assess(true, garrote, 0), Pending);
    Expect("death still waits two seconds later", Assess(true, garrote, 2000), Pending);
    Expect("death still waits nine seconds later", Assess(true, garrote, 9000), Pending);
    garrote.hasWeapon = true;
    garrote.weapon = 38;
    garrote.weaponOutfit = "Worker";
    Expect("late native fiber-wire recorder passes", Assess(true, garrote, 9200), Passed);
    Expect("finished attribution remains passed after deadline", Assess(true, garrote, 11000), Passed);

    Evidence missing;
    missing.hasDeath = true;
    missing.deathOutfit = "Worker";
    Expect("missing attribution before grace boundary", Assess(true, missing, 9999), Pending);
    Expect("missing attribution fails at grace boundary", Assess(true, missing, 10000), Unattributed);
    Expect("missing attribution cannot wait forever", Assess(true, missing, 60000), Unattributed);

    // Pappy's observed death wore Gang Member while the roll required Priest.
    // The absent weapon recorder must not delay this already-certain failure.
    Evidence pappy;
    pappy.hasDeath = true;
    pappy.deathOutfit = "Gang Member";
    const auto pappyVerdict = EvaluateKill(true, pappy, 54, false, "Priest");
    Expect("Pappy wrong death outfit fails on first observation", Settle(pappyVerdict, 0), WrongDisguise);
    Expect("missing weapon cannot postpone known outfit failure", Settle(pappyVerdict, 9999), WrongDisguise);
    pappy.hasWeapon = true; pappy.weapon = 54; pappy.weaponOutfit = "Priest";
    Expect("late poison proof cannot repair wrong death outfit",
           Settle(EvaluateKill(true, pappy, 54, false, "Priest"), 500), WrongDisguise);
    pappy.weapon = 2;
    Expect("known wrong method retains precedence when both are wrong",
           Settle(EvaluateKill(true, pappy, 54, false, "Priest"), 0), WrongWeapon);

    Evidence unknownOutfit = missing;
    unknownOutfit.deathOutfit.clear();
    Expect("unknown death outfit is not a proved wrong disguise", Assess(true, unknownOutfit, 0), Pending);
    Expect("unknown death outfit and weapon still expire", Assess(true, unknownOutfit, 10000), Unattributed);
    Evidence unobservedOutfit = missing;
    unobservedOutfit.hasDeath = false; unobservedOutfit.deathOutfit = "Guard";
    Expect("stale outfit without observed death cannot fail early", Assess(true, unobservedOutfit, 0), Pending);

    // Grace applies only to missing attribution. Known mismatches must keep
    // their normal automatic-failure semantics.
    Evidence wrongWeapon = garrote;
    wrongWeapon.weapon = 2;
    Expect("known wrong weapon fails without grace", Assess(true, wrongWeapon, 0), WrongWeapon);
    Expect("known wrong weapon remains a failure", Assess(true, wrongWeapon, 9999), WrongWeapon);
    Evidence wrongOutfit = garrote;
    wrongOutfit.deathOutfit = "Guard";
    Expect("known wrong death disguise fails without grace", Assess(true, wrongOutfit, 0), WrongDisguise);
    Expect("late recorder cannot erase wrong death disguise", Assess(true, wrongOutfit, 9200), WrongDisguise);
    wrongOutfit.weaponOutfit = "Guard";
    wrongOutfit.deathOutfit = "Worker";
    Expect("observed death outfit outranks later equipment", Assess(true, wrongOutfit, 9200), Passed);

    // A completion request can arrive during the action. It must neither pass
    // an unverified kill nor trigger failure that interrupts the recorder.
    Expect("completion gate receives pending during animation", Assess(true, missing, 500), Pending);
    Expect("completion gate receives failure at deadline", Assess(true, missing, 10000), Unattributed);
    Expect("completion gate receives pass after late recorder", Assess(true, garrote, 9200), Passed);
    Expect("completion gate receives known wrong weapon", Assess(true, wrongWeapon, 500), WrongWeapon);

    Evidence oldSave;
    Expect("unobserved corpse never obtains free credit", Assess(true, oldSave, 10000), Unattributed);
    Expect("living target stays pending regardless of elapsed time", Assess(false, oldSave, 60000), Pending);
    Expect("living target with stale matching record stays pending", Assess(false, garrote, 60000), Pending);

    Evidence accident;
    accident.hasDeath = true;
    accident.deathOutfit = "Worker";
    Expect("unknown native accident status waits", Assess(true, accident, 0, true), Pending);
    accident.deathOutfit = "Guard";
    Expect("known wrong outfit fails while accident status is missing", Assess(true, accident, 0, true), WrongDisguise);
    Expect("living actor cannot fail from stale wrong outfit", Assess(false, accident, 10000, true), Pending);
    accident.deathOutfit = "Worker";
    accident.accidentKnown = true;
    accident.accident = true;
    Expect("observed native accident status completes", Assess(true, accident, 300, true), Passed);
    accident.accident = false;
    Expect("known nonaccident fails immediately", Assess(true, accident, 300, true), WrongWeapon);
    accident.accident = true;
    accident.hasDeath = false;
    Expect("accident flag without observed death cannot pass", Assess(true, accident, 10000, true), Unattributed);

    if (failures) return 1;
    std::cout << "PASS: all " << checked << " delayed-attribution regression cases\n";
    return 0;
}
