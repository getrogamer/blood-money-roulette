#pragma once
#include "native_damage.hpp"
#include <cstring>

namespace roulette_native {
// M03_M03_Operasinger damage callback, supported mission DLL. cdecl, three
// stack arguments. This script commits fatal shots before its animation ends.
inline constexpr std::uintptr_t OperaDamageRva = 0x55EBEu;
using OperaDamageMethod = void (__cdecl*)(void*, std::uint32_t, void*);
inline constexpr std::uint8_t OperaDamageSignature[]{
    0x53,0x56,0x57,0x8B,0x7C,0x24,0x10,0x8B,0x37,0x6A,0x24
};
inline constexpr std::uint8_t OperaFatalWrite[]{0x0C,0x02,0x88,0x86,0x90,0x02,0x00,0x00};
inline constexpr std::uint8_t OperaFatalAnimationCheck[]{
    0xF6,0x87,0x90,0x02,0x00,0x00,0x02,0x8B,0x46,0x04,0x74,0x10
};

template<std::size_t N>
inline bool OperaBytes(std::uintptr_t address, const std::uint8_t (&expected)[N]) {
    std::uint8_t actual[N]{}; SIZE_T copied=0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
        actual,N,&copied) && copied==N && std::memcmp(actual,expected,N)==0;
}
inline bool OperaBuildSupported(std::uintptr_t module) {
    std::uint32_t name=0, size=0;
    return module && OperaBytes(module+OperaDamageRva,OperaDamageSignature) &&
        OperaBytes(module+0x55F79u,OperaFatalWrite) &&
        OperaBytes(module+0x55FA5u,OperaFatalWrite) &&
        OperaBytes(module+0x5570Au,OperaFatalAnimationCheck) &&
        DamageRead(module+0x723A0u,name) && name==module+0x72758u &&
        DamageRead(module+0x723A4u,size) && size==0x2ECu;
}
struct OperaSnapshot {
    bool known=false;
    std::uintptr_t context=0;
    std::uint32_t data=0, actorRef=0;
    std::uint8_t flags=0;
    bool Fatal() const { return known && (flags&2u)!=0; }
};
inline OperaSnapshot ReadOperaSnapshot(std::uintptr_t context) {
    OperaSnapshot s;s.context=context;
    s.known=context && DamageRead(context,s.data) && s.data &&
        DamageRead(context+8u,s.actorRef) && s.actorRef &&
        DamageRead(s.data+0x290u,s.flags);
    return s;
}
inline bool OperaFatalTransition(const OperaSnapshot& before,const OperaSnapshot& after) {
    return before.known && after.known && before.context==after.context &&
        before.data==after.data && before.actorRef==after.actorRef &&
        !before.Fatal() && after.Fatal();
}
struct OperaCommit {
    OperaSnapshot script;
    std::uintptr_t actor=0,level=0;
    std::uint64_t epoch=0;
    int weapon=-1;
    std::uint32_t weaponRef=0;
    bool deathObserved=false;
    bool SameDeath(std::uintptr_t victim,std::uintptr_t currentLevel,
                   std::uint64_t currentEpoch,const OperaSnapshot& current) const {
        return actor==victim && level==currentLevel && epoch==currentEpoch &&
            weapon>=0 && weaponRef && script.Fatal() && current.Fatal() &&
            script.context==current.context && script.data==current.data &&
            script.actorRef==current.actorRef;
    }
    bool Usable(std::uintptr_t victim,std::uintptr_t currentLevel,
                std::uint64_t currentEpoch,bool dead,bool accidentKnown,bool accident) const {
        return actor==victim && level==currentLevel && epoch==currentEpoch &&
            deathObserved && dead && accidentKnown && !accident && weapon>=0 && weaponRef;
    }
};
} // namespace roulette_native
