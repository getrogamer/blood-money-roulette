#include "native_damage.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

using namespace roulette_native;
namespace {
unsigned checks = 0;
void Check(bool okay, const char* reason) {
    ++checks;
    if (!okay) { std::fprintf(stderr, "FAILED: %s\n", reason); std::exit(1); }
}
template<class T, std::size_t N>
void Write(std::array<std::uint8_t, N>& bytes, std::size_t offset, T value) {
    Check(offset + sizeof(value) <= bytes.size(), "fake native field lies within buffer");
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}
template<std::size_t N>
void FixtureBytes(const std::vector<std::uint8_t>& image, std::uintptr_t address,
                  const std::uint8_t (&bytes)[N]) {
    const auto offset = address - 0x400000u;
    Check(offset + N <= image.size() &&
          std::memcmp(image.data() + offset, bytes, N) == 0,
          "checked native instruction bytes match fixture");
}
}

int main(int argc, char** argv) {
    std::array<std::uint8_t, 0xB50> actor{};
    std::array<std::uint8_t, 0x20> impact{};
    const auto actorAddress = reinterpret_cast<std::uintptr_t>(actor.data());
    const auto impactAddress = reinterpret_cast<std::uintptr_t>(impact.data());
    Check(!ReadBulletDamageSnapshot(0, impactAddress).known, "null victim rejected");
    Check(!ReadBulletDamageSnapshot(actorAddress, 0).known, "null impact rejected");
    Check(!ReadBulletDamageSnapshot(1, impactAddress).known, "unreadable victim rejected safely");
    Check(!ReadBulletDamageSnapshot(actorAddress, 1).known, "unreadable impact rejected safely");
    Check(!ReadBulletDamageSnapshot(actorAddress, impactAddress).eligible, "empty hit is not evidence");

    Write<std::uint32_t>(impact, 0, 0x12345000);
    Write<std::uint32_t>(impact, 4, 0x12346000);
    Write<std::uint32_t>(impact, 8, 0x2E2B);
    Write<std::uint32_t>(impact, 0xC, 0x109);
    Write<std::uint32_t>(impact, 0x10, 0x555);
    Write<std::uint8_t>(actor, 0x5E2, 1);
    Write<float>(actor, 0x928, 75.0f);
    const auto hit = ReadBulletDamageSnapshot(actorAddress, impactAddress);
    Check(hit.known && hit.eligible, "valid native projectile hit is eligible for scoped observation");
    Check(hit.victim == actorAddress && hit.impact == impactAddress, "transaction object identities retained");
    Check(hit.weaponRef == 0x2E2B && hit.attackerRef == 0x109 && hit.templateRef == 0x555,
          "attack-owned weapon, attacker and template fields are distinct");
    Check(hit.hitpoints == 75.0f && hit.lifeState == 1, "pre-hit life and HP available for diagnosis");
    Check(hit.collision == 0x12345000 && hit.projectileInfo == 0x12346000,
          "projectile discriminator and collision fields captured");
    for (const unsigned offset : {0u, 4u, 8u, 0xCu, 0x10u}) {
        auto broken = impact;
        Write<std::uint32_t>(broken, offset, 0);
        const auto missing = ReadBulletDamageSnapshot(actorAddress,
            reinterpret_cast<std::uintptr_t>(broken.data()));
        Check(missing.known && !missing.eligible, "missing causal hit field rejects fallback candidate");
    }
    Write<std::uint8_t>(actor, 0xB49, 0x40);
    Check(!ReadBulletDamageSnapshot(actorAddress, impactAddress).eligible,
          "native damage-disabled flag rejects candidate");
    Write<std::uint8_t>(actor, 0xB49, 0x20);
    Check(ReadBulletDamageSnapshot(actorAddress, impactAddress).eligible,
          "unrelated actor flag does not reject actual damage");
    Write<std::uint8_t>(actor, 0x5E2, 0);
    Check(!ReadBulletDamageSnapshot(actorAddress, impactAddress).eligible,
          "postmortem shot cannot create fresh kill evidence");
    Write<std::uint8_t>(actor, 0x5E2, 2);
    Check(ReadBulletDamageSnapshot(actorAddress, impactAddress).eligible,
          "unconscious but living victim may receive a lethal shot");
    Check(hit.lifeState == 1 && hit.weaponRef == 0x2E2B,
          "entry snapshot remains fixed after live buffers change");

    std::array<std::uint8_t,0x90> melee{};
    const auto meleeAddress=reinterpret_cast<std::uintptr_t>(melee.data());
    Write<std::uint32_t>(melee,0,0x12345000);
    Write<std::uint32_t>(melee,8,0x678);
    Write<std::uint32_t>(melee,0xC,0x109);
    Write<std::uint32_t>(melee,0x80,8);
    const auto swing=ReadWeaponImpactSnapshot(actorAddress,meleeAddress);
    Check(swing.known && swing.eligible,"melee impact needs no projectile/template fields");
    Check(!ReadBulletDamageSnapshot(actorAddress,meleeAddress).eligible,"old gun-only reader rejects this melee descriptor");
    Check(swing.weaponRef==0x678 && swing.attackerRef==0x109 && swing.damageKind==8,
          "actual melee weapon, attacker and damage kind retained");
    Check(!ReadWeaponImpactSnapshot(0,meleeAddress).known,"null melee victim rejected");
    Check(!ReadWeaponImpactSnapshot(actorAddress,1).known,"unreadable melee descriptor rejected");
    for(unsigned offset:{0u,8u,0xCu}){
        auto missing=melee;Write<std::uint32_t>(missing,offset,0);
        Check(!ReadWeaponImpactSnapshot(actorAddress,reinterpret_cast<std::uintptr_t>(missing.data())).eligible,
              "missing melee causal field rejects candidate");
    }
    Write<std::uint8_t>(actor,0x5E2,0);
    Check(!ReadWeaponImpactSnapshot(actorAddress,meleeAddress).eligible,"corpse melee cannot claim a new kill");
    Write<std::uint8_t>(actor,0x5E2,2);

    if (argc > 1) {
        std::ifstream file(argv[1], std::ios::binary);
        Check(bool(file), "runtime fixture opens");
        const std::vector<std::uint8_t> image{std::istreambuf_iterator<char>(file), {}};
        FixtureBytes(image, BulletDamageAddress, BulletDamageSignature);
        FixtureBytes(image, OtherDamageAddress, OtherDamageSignature);
        FixtureBytes(image, WeaponImpactAddress, WeaponImpactSignature);
        auto impactCursor=image.begin();unsigned impactMatches=0;
        while((impactCursor=std::search(impactCursor,image.end(),std::begin(WeaponImpactSignature),
                                       std::end(WeaponImpactSignature)))!=image.end()){
            ++impactMatches;++impactCursor;
        }
        Check(impactMatches==1,"weapon impact signature uniquely identifies actual native routine");
        auto cursor = image.begin();
        unsigned matches = 0;
        while ((cursor = std::search(cursor, image.end(), std::begin(BulletDamageSignature),
                                     std::end(BulletDamageSignature))) != image.end()) {
            ++matches; ++cursor;
        }
        Check(matches == 1, "bullet handler signature uniquely identifies verified function");
        constexpr std::uint8_t returnInstruction[]{0xC2,0x04,0x00};
        FixtureBytes(image, 0x63D2F0u, returnInstruction);
        FixtureBytes(image, 0x63E668u, returnInstruction);
        FixtureBytes(image, 0x63CE59u, returnInstruction);
        constexpr std::uint8_t meleeRefs[]{0x8B,0x5E,0x0C,0x8B,0x6E,0x08};
        FixtureBytes(image,0x63CD6Eu,meleeRefs);
        constexpr std::uint8_t meleeSourceWrite[]{0x89,0x87,0x14,0x09,0x00,0x00};
        FixtureBytes(image,0x63CE4Du,meleeSourceWrite);
        constexpr std::uint8_t attackerRead[]{0x8B,0x47,0x0C,0x50};
        FixtureBytes(image, 0x63CE6Au, attackerRead);
        constexpr std::uint8_t weaponRead[]{0x8B,0x4F,0x08,0x55,0x51};
        FixtureBytes(image, 0x63CE93u, weaponRead);
        constexpr std::uint8_t templateRead[]{0x8B,0x57,0x10,0x52};
        FixtureBytes(image, 0x63CE9Du, templateRead);
        constexpr std::uint8_t hpGetter[]{0xD9,0x81,0x28,0x09,0x00,0x00,0xC3};
        FixtureBytes(image, 0x631B30u, hpGetter);
        constexpr std::uint8_t damageDispatch[]{0xE8,0x1E,0x97,0xF8,0xFF};
        FixtureBytes(image, 0x63D1CDu, damageDispatch);
    }
    std::printf("Native damage: %u checks passed%s. No live game calls.\n", checks,
                argc > 1 ? " with runtime fixture" : "");
}
