#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <istream>
#include <limits>
#include <locale>
#include <ostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

// Portable configuration boundary: no Vulkan, GLM or engine object handles.
namespace MirrorStyles {
constexpr std::size_t Capacity=8;
struct Preset {
    std::string id;
    int style=0; // PBR, Toon, cool/warm
    float strength=1;
    std::array<float,3> cool{{.035f,.12f,.42f}},warm{{1.35f,.55f,.10f}};
    std::array<float,3> shadow{{.65f,.57f,.88f}},lit{{1.04f,1.f,.90f}};
};
using Library=std::vector<Preset>;
inline Library Defaults(){Preset floor;floor.id="floor";floor.style=1;Preset wall;wall.id="wall";wall.style=2;return {floor,wall};}
inline void Validate(const Library& presets){
    if(presets.empty() || presets.size()>Capacity)throw std::runtime_error("Mirror preset count must be 1..8");
    std::set<std::string> ids;
    for(const auto& p:presets){
        if(p.id.empty() || p.id.size()>64 || p.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")!=std::string::npos || !ids.insert(p.id).second)
            throw std::runtime_error("Invalid or duplicate mirror ID");
        if(p.style<0 || p.style>2 || !std::isfinite(p.strength) || p.strength<0 || p.strength>1)throw std::runtime_error("Invalid mirror style or strength");
        for(const auto* color:{&p.cool,&p.warm,&p.shadow,&p.lit})for(float c:*color)
            if(!std::isfinite(c) || c<0 || c>4)throw std::runtime_error("Mirror palette RGB must be finite and between 0 and 4");
    }
}
inline void Write(std::ostream& out,const Library& presets){
    Validate(presets);out.imbue(std::locale::classic());out<<"VRL_MIRROR_STYLES 1\n"<<presets.size()<<'\n'<<std::setprecision(std::numeric_limits<float>::max_digits10);
    for(const auto& p:presets){out<<std::quoted(p.id)<<' '<<p.style<<' '<<p.strength;
        for(const auto* color:{&p.cool,&p.warm,&p.shadow,&p.lit})for(float c:*color)out<<' '<<c;
        out<<'\n';}
    if(!out)throw std::runtime_error("Cannot write mirror presets");
}
inline Library Read(std::istream& in){
    in.imbue(std::locale::classic());std::string header;int version=0,count=0;
    if(!(in>>header>>version>>count) || header!="VRL_MIRROR_STYLES" || version!=1 || count<1 || count>int(Capacity))
        throw std::runtime_error("Unsupported or invalid mirror preset header");
    Library result;
    for(int i=0;i<count;++i){Preset p;if(!(in>>std::quoted(p.id)>>p.style>>p.strength))throw std::runtime_error("Incomplete mirror preset");
        for(auto* color:{&p.cool,&p.warm,&p.shadow,&p.lit})for(float& c:*color)if(!(in>>c))throw std::runtime_error("Incomplete mirror palette");
        result.push_back(p);}
    in>>std::ws;if(!in.eof())throw std::runtime_error("Unexpected trailing mirror preset data");
    Validate(result);return result;
}
}
