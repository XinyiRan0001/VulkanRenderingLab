#include "Rendering/MirrorStyleConfig.h"
#include <sstream>
#include <iostream>
#include <functional>
void Require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
void Reject(const std::function<void()>& f){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}Require(rejected,"Invalid preset was accepted");}
int main(){try{
    auto original=MirrorStyles::Defaults();original[0].strength=.375f;original[1].cool={{0,0,0}};original[1].warm={{4,.5f,0}};
    std::ostringstream out;MirrorStyles::Write(out,original);std::istringstream in(out.str());const auto loaded=MirrorStyles::Read(in);
    std::ostringstream again;MirrorStyles::Write(again,loaded);Require(out.str()==again.str(),"Preset roundtrip lost values or IDs");
    auto swapped=original;std::swap(swapped[0],swapped[1]);std::ostringstream reverse;MirrorStyles::Write(reverse,swapped);std::istringstream rev(reverse.str());Require(MirrorStyles::Read(rev)[0].id=="wall","File reordered stable IDs");
    Reject([&]{auto bad=original;bad[1].id=bad[0].id;MirrorStyles::Validate(bad);});
    Reject([&]{auto bad=original;bad[0].strength=std::numeric_limits<float>::infinity();MirrorStyles::Validate(bad);});
    Reject([&]{auto bad=original;bad[0].warm[0]=-1;MirrorStyles::Validate(bad);});
    Reject([&]{auto bad=original;bad[0].style=3;MirrorStyles::Validate(bad);});
    for(const auto& text:{std::string("VRL_MIRROR_STYLES 99 2"),std::string("VRL_MIRROR_STYLES 1 1000"),out.str().substr(0,40),out.str()+"junk"})
        Reject([&]{std::istringstream invalid(text);MirrorStyles::Read(invalid);});
    std::cout<<"Portable mirror presets: roundtrip, reordered IDs and invalid inputs passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
