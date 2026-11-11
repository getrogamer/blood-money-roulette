#include "opera_damage.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>
using namespace roulette_native;
static unsigned checks=0;
static void Check(bool okay,const char* reason){
    ++checks;if(!okay){std::fprintf(stderr,"FAILED: %s\n",reason);std::exit(1);}
}
template<class T,std::size_t N>
static void Put(std::array<std::uint8_t,N>& data,std::size_t offset,T value){
    std::memcpy(data.data()+offset,&value,sizeof(value));
}
int main(int argc,char** argv){
    std::array<std::uint8_t,0x2EC> data{};
    std::array<std::uint8_t,0x3C> context{};
    const auto address=(std::uintptr_t)context.data();
    Check(!ReadOperaSnapshot(0).known,"null context rejected");
    Check(!ReadOperaSnapshot(1).known,"unreadable context rejected");
    Check(!ReadOperaSnapshot(address).known,"empty script rejected");
    Put<std::uint32_t>(context,0,(std::uintptr_t)data.data());
    Put<std::uint32_t>(context,8,0x24DC);
    auto before=ReadOperaSnapshot(address);
    Check(before.known && !before.Fatal(),"living theatrical state is not fatal");
    data[0x290]=0x80;
    Check(!OperaFatalTransition(before,ReadOperaSnapshot(address)),"stage presence does not prove a fatal shot");
    data[0x290]=0xA0;
    Check(!OperaFatalTransition(before,ReadOperaSnapshot(address)),"dummy shot bit does not prove a fatal shot");
    data[0x290]=0x82;
    auto after=ReadOperaSnapshot(address);
    Check(OperaFatalTransition(before,after),"real shot commits fatal animation");
    Check(!OperaFatalTransition(after,after),"subsequent shot cannot steal an already committed death");
    Check(!OperaFatalTransition(after,before),"cleared fatal flag is not fresh lethal evidence");
    for(int field=0;field<4;++field){
        auto bad=after;
        if(field==0)bad.known=false;
        if(field==1)bad.context++;
        if(field==2)bad.data++;
        if(field==3)bad.actorRef++;
        Check(!OperaFatalTransition(before,bad),"transition must belong to the same script and victim");
    }
    OperaCommit commit;commit.script=after;commit.actor=0x1234;commit.level=0x5678;
    commit.epoch=42;commit.weapon=2;commit.weaponRef=0x2E2B;
    Check(commit.SameDeath(0x1234,0x5678,42,after),"matching current fatal script identity accepted");
    Check(!commit.SameDeath(0x1234,0x5678,42,before),"cleared flag invalidates pending attribution");
    Check(!commit.SameDeath(0x1234,0x5678,43,after),"load epoch invalidates pending attribution");
    Check(!commit.SameDeath(0x1235,0x5678,42,after),"other victim cannot consume pending attribution");
    Check(!commit.SameDeath(0x1234,0x5679,42,after),"other level cannot consume pending attribution");
    Check(!commit.Usable(0x1234,0x5678,42,true,true,false),"fatal animation alone never passes a kill");
    commit.deathObserved=true;
    Check(commit.Usable(0x1234,0x5678,42,true,true,false),"actual nonaccident death completes committed projectile proof");
    Check(!commit.Usable(0x1234,0x5678,42,false,true,false),"still living target never passes");
    Check(!commit.Usable(0x1234,0x5678,42,true,true,true),"later accident cannot borrow projectile attribution");
    Check(!commit.Usable(0x1234,0x5678,42,true,false,false),"unknown accident flag does not assume shooting");
    Check(!commit.Usable(0x1234,0x5678,43,true,true,false),"old scene death cannot pass");
    commit.weapon=-1;
    Check(!commit.Usable(0x1234,0x5678,42,true,true,false),"unknown weapon does not pass");
    if(argc>1){
        std::ifstream file(argv[1],std::ios::binary);Check(bool(file),"M03 fixture opens");
        const std::vector<std::uint8_t> image{std::istreambuf_iterator<char>(file),{}};
        auto fixture=[&](std::size_t rva,const auto& bytes){
            Check(rva+sizeof(bytes)<=image.size() && !std::memcmp(image.data()+rva,bytes,sizeof(bytes)),
                  "mission callback instruction bytes match fixture");
        };
        fixture(OperaDamageRva,OperaDamageSignature);
        fixture(0x55F79,OperaFatalWrite);fixture(0x55FA5,OperaFatalWrite);
        fixture(0x5570A,OperaFatalAnimationCheck);
        const std::uint8_t route[]{0xE8,0x7A,0xFD,0xFF,0xFF};fixture(0x5613F,route);
        const std::uint8_t flagCheck[]{0x84,0x8B,0x90,0x02,0x00,0x00,0x74,0x39};fixture(0x55617,flagCheck);
        // Same-section raw offsets equal RVAs in this supported DLL. Rebase
        // the descriptor pointer in a private copy to exercise runtime guards.
        auto mapped=image;
        const std::uint32_t name=(std::uintptr_t)mapped.data()+0x72758;
        std::memcpy(mapped.data()+0x723A0,&name,4);
        Check(OperaBuildSupported((std::uintptr_t)mapped.data()),"relocated module validation succeeds");
        mapped[0x55F79]^=1;
        Check(!OperaBuildSupported((std::uintptr_t)mapped.data()),"changed lethal branch rejected");
    }
    std::printf("Opera damage: %u checks passed. No live game calls.\n",checks);
}
