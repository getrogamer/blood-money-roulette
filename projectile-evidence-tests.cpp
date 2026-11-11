#include "projectile_evidence.hpp"
#include "rules.hpp"
#include "evidence_settlement.hpp"
#include "weapon_pool.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace roulette_native;
static unsigned checks=0;
static void Check(bool result,const char* message) {
    ++checks;
    if(!result){std::fprintf(stderr,"FAILED: %s\n",message);std::exit(1);}
}
static ProjectileCommit Shot(int weapon,ProjectileCause cause) {
    ProjectileCommit proof;
    proof.actor=0x1000;proof.level=0x2000;proof.epoch=7;proof.weaponObject=0x3000;
    proof.weapon=weapon;proof.weaponRef=123;proof.cause=cause;
    return proof;
}
static roulette::Verdict Verdict(const ProjectileCommit& proof,bool dead,int required,
                                 const char* wearing,const char* outfit) {
    roulette::Evidence e;
    e.hasDeath=proof.deathObserved;e.deathOutfit=wearing;
    e.accidentKnown=true;
    e.hasWeapon=proof.Usable(0x1000,0x2000,7,dead,true,false);
    e.weapon=e.hasWeapon?roulette_pool::CanonicalType(proof.weapon):-1;
    e.weaponOutfit=wearing;
    return roulette::Settle(roulette::EvaluateKill(dead,e,required,false,outfit),0);
}
int main() {
    using C=ProjectileCause;
    Check(ProjectileResult(true,false,true,false,100,100)==C::DeathNotification,
          "death callback before life flag retains exact shot even without HP damage");
    Check(ProjectileResult(true,false,false,true,100,100)==C::DeadState,
          "life flag before callback retains exact shot");
    Check(ProjectileResult(true,false,false,false,100,-1)==C::ExhaustedHealth,
          "fatal HP transition is provisional evidence");
    Check(ProjectileResult(true,false,false,false,100,0)==C::QueuedHit,"zero HP is only a queued candidate");
    Check(ProjectileResult(true,false,false,false,100,25)==C::QueuedHit,"ordinary wound only retained as bounded candidate");
    Check(ProjectileResult(true,false,false,false,0,-10)==C::ExhaustedHealth,"living zero HP victim can take a fatal shot");
    Check(ProjectileResult(true,false,false,false,-1,-10)==C::QueuedHit,"already exhausted HP cannot claim new fatal crossing");
    Check(ProjectileResult(true,false,false,false,100,std::numeric_limits<float>::quiet_NaN())==C::QueuedHit,"invalid health creates no fatal proof; pending validation rejects it");
    Check(ProjectileResult(false,false,true,true,100,-10)==C::None,"NPC, unknown weapon and corpse entry rejected");
    Check(ProjectileResult(true,true,true,true,100,-10)==C::None,"nested hit cannot be borrowed by outer projectile");

    for(int weapon:{12,34}) {
        auto proof=Shot(weapon,C::DeathNotification);
        proof.deathObserved=true;
        Check(Verdict(proof,false,weapon,"correct","correct")==roulette::Pending,"callback alone cannot pass living target");
        Check(Verdict(proof,true,weapon,"correct","correct")==roulette::Passed,"Carmine pistol / Vinnie MP7 passes without timeout");
        Check(Verdict(proof,true,2,"correct","correct")==roulette::WrongWeapon,"wrong gun fails without timeout");
        Check(Verdict(proof,true,weapon,"wrong","correct")==roulette::WrongDisguise,"wrong death outfit fails without timeout");
        Check(!proof.Usable(0x1001,0x2000,7,true,true,false),"different target rejected");
        Check(!proof.Usable(0x1000,0x2001,7,true,true,false),"different level rejected");
        Check(!proof.Usable(0x1000,0x2000,8,true,true,false),"loaded scene or reroll rejected");
        Check(!proof.Usable(0x1000,0x2000,7,true,true,true),"accident does not use shot fallback");
        Check(!proof.Usable(0x1000,0x2000,7,true,false,false),"unknown accident status not inferred");
    }
    auto pending=Shot(34,C::ExhaustedHealth);
    Check(pending.PendingValid(false,true,-5,true,0x3000),"matching source permits pending fatal animation");
    Check(!pending.Usable(0x1000,0x2000,7,true,true,false),"HP depletion alone cannot pass even with dead flag");
    Check(!pending.PendingValid(false,false,-5,true,0x3000),"unreadable health rejects pending candidate");
    Check(!pending.PendingValid(false,true,1,true,0x3000),"healed victim invalidates pending shot");
    Check(!pending.PendingValid(false,true,-5,false,0x3000),"unreadable damage source rejects candidate");
    Check(!pending.PendingValid(false,true,-5,true,0x3001),"changed damage source invalidates pending shot");
    Check(!pending.PendingValid(false,true,std::numeric_limits<float>::infinity(),true,0x3000),"infinite HP rejected");
    pending.deathObserved=true;
    Check(Verdict(pending,true,34,"FBI agent","FBI agent")==roulette::Passed,"delayed real death settles immediately");
    Check(pending.PendingValid(true,true,0,true,0x9999),"postmortem weapon changes cannot rewrite observed death");
    auto dead=Shot(12,C::DeadState);
    Check(dead.PendingValid(true,false,0,false,0),"native dead transition waits for callback without guessed source");
    Check(!dead.PendingValid(false,true,0,true,0x3000),"revival invalidates native dead transition");
    Check(Verdict(dead,true,12,"Patient's robes","Patient's robes")==roulette::Pending,"dead state without new callback remains pending");
    dead.deathObserved=true;
    Check(Verdict(dead,true,12,"Patient's robes","Patient's robes")==roulette::Passed,"callback consumes native death proof");
    // Replay Manuel's 0.3.3 log: SAF hit, HP remains 40, alive on return;
    // CharacterKilled arrives 18 ms later. No native weapon-kill record.
    for(int weapon:{32,12,34}) {
        auto queued=Shot(weapon,ProjectileResult(true,false,false,false,40,40));
        queued.clockKnown=true;queued.hitTick=10000;queued.hitHp=40;
        Check(queued.cause==C::QueuedHit,"unchanged HP retains delayed damage candidate for any target");
        Check(queued.PendingValid(false,true,40,true,0x3000,true,10000),"queued hit survives returning before damage update");
        Check(!queued.Usable(0x1000,0x2000,7,true,true,false),"pending hit alone never completes target");
        Check(queued.PendingValid(true,true,-60,true,0x3000,true,10018),"18ms delayed death matches native damage weapon");
        Check(!queued.PendingValid(true,true,-60,true,0x3001,true,10018),"different native weapon rejects queued hit");
        Check(!queued.PendingValid(true,true,41,true,0x3000,true,10018),"healing rejects queued hit");
        Check(!queued.PendingValid(true,true,40,true,0x3000,true,11025),"old wound expires before later death");
        Check(!queued.PendingValid(true,true,40,true,0x3000,true,9999),"clock rewind rejects queued hit");
        Check(!queued.PendingValid(true,true,40,true,0x3000,false,10018),"missing clock rejects queued hit");
        Check(!queued.PendingValid(true,false,40,true,0x3000,true,10018),"unreadable health rejects queued hit");
        Check(!queued.PendingValid(true,true,40,false,0x3000,true,10018),"unreadable damage source rejects queued hit");
        queued.deathObserved=true;
        Check(Verdict(queued,true,weapon,"Guard","Guard")==roulette::Passed,"delayed correct SAF/pistol/MP7 confirms immediately");
        Check(Verdict(queued,true,2,"Guard","Guard")==roulette::WrongWeapon,"delayed wrong gun fails immediately");
        Check(Verdict(queued,true,weapon,"Guard","Worker")==roulette::WrongDisguise,"delayed wrong disguise fails immediately");
        Check(!queued.Usable(0x1000,0x2000,7,true,true,true),"later accident never becomes projectile kill");
    }
    // Shared melee impact path: seated Fernando's observed death has HP -960,
    // no native weapon-kill record, and the death-time suit requirement.
    // Exercise immediate callbacks and deferred script processing for every
    // melee family, including the engine's used/bloody weapon variants.
    for(int weapon:{39,314,201,316,42,37,313,55,317,46,318,202,315,235,319,188}){
        const int required=roulette_pool::CanonicalType(weapon);
        for(auto cause:{C::DeathNotification,C::ExhaustedHealth,C::QueuedHit}){
            auto impact=Shot(weapon,cause);impact.hitHp=40;impact.hitTick=5000;impact.clockKnown=true;
            Check(impact.PendingValid(true,true,-960,true,0x3000,true,5018),"instant or queued melee death retains attack weapon");
            Check(!impact.Usable(0x1000,0x2000,7,true,true,false),"melee hit cannot pass without new death callback");
            impact.deathObserved=true;
            Check(Verdict(impact,true,required,"#suit","#suit")==roulette::Passed,"right melee family/variant and death outfit passes immediately");
            Check(Verdict(impact,true,2,"#suit","#suit")==roulette::WrongWeapon,"wrong melee method fails immediately");
            Check(Verdict(impact,true,required,"Worker","#suit")==roulette::WrongDisguise,"wrong melee disguise fails immediately");
            Check(Verdict(impact,false,required,"#suit","#suit")==roulette::Pending,"unconscious victim is never counted dead");
            Check(!impact.Usable(0x1000,0x2000,7,true,true,true),"accident cannot borrow earlier melee impact");
        }
    }
    std::printf("Weapon damage evidence: %u checks passed. No live game calls.\n",checks);
}
