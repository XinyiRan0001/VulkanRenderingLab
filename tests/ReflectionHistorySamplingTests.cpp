#include "Core/ReflectionHistorySampling.h"
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>
void Require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
void Near(float a,float b,const char* text){Require(std::abs(a-b)<2e-6f,text);}
int main(){try{
    ReflectionHistoryQuery q{{.5f,.5f},{2,2},{0,0,1},{1,1,0},{0,1,0},.27f,3,.1f,.1f};
    std::array<ReflectionHistoryTap,4> taps;
    const glm::vec3 colors[]={{1,0,0},{0,1,0},{0,0,1},{1,1,1}};
    for(int i=0;i<4;++i)taps[i]={glm::vec4(colors[i],-.27f),{0,0,1,4},{0,1,0,2},{1,1,0,3}};
    auto fetch=[&](glm::ivec2 p){Require(p.x>=0 && p.y>=0 && p.x<2 && p.y<2,"Out-of-bounds taps must never be fetched");return taps[p.y*2+p.x];};
    auto result=GatherReflectionHistory(q,fetch);
    Require(result.taps==4 && result.reason==8,"Four valid taps must be accepted");
    Near(result.support,1,"Full support");Near(result.age,5,"Full support age");
    Require(result.margin>.01f,"Clearly valid taps must not be marked as numerical boundaries");
    Require(glm::length(result.color-glm::vec3(.5f))<1e-6f,"Bilinear color must interpolate texel centers");
    taps[3].surface.w=99;taps[3].color.r=std::numeric_limits<float>::infinity();
    result=GatherReflectionHistory(q,fetch);
    Require(result.taps==3 && result.reason==8,"A material mismatch must exclude only that tap");
    Near(result.support,.75f,"Partial valid support");Near(result.age,4,"Partial support must reduce effective age");
    Require(glm::length(result.color-glm::vec3(1.f/3))<1e-6f,"Rejected bright color must not enter normalized history");
    const auto normalized=GatherReflectionHistory(q,fetch,false);
    Near(normalized.age,5,"Interpolation-only must normalize previous age without support penalty");
    Require(normalized.color==result.color && normalized.support==result.support,"Confidence must not change gathered color or support");
    const float nearestConfidenceAge=1+taps[0].receiver.w*result.support;
    Near(nearestConfidenceAge,4,"Nearest-only confidence must penalize old nearest age by valid footprint");
    auto bad=taps[0];bad.receiver.w=0;Require(ValidateReflectionHistoryTap(q,bad)==5,"Missing receiver rejection");
    bad=taps[0];bad.receiver.x=2;Require(ValidateReflectionHistoryTap(q,bad)==5,"World receiver rejection");
    bad=taps[0];bad.color.w=.55;Require(ValidateReflectionHistoryTap(q,bad)==6,"Roughness rejection");
    bad=taps[0];bad.guide.y=.9;Require(ValidateReflectionHistoryTap(q,bad)==7,"Hit normal rejection");
    bad=taps[0];bad.surface.x=2;Require(ValidateReflectionHistoryTap(q,bad)==7,"Previous hit-position rejection");
    q.uv={0,.5};result=GatherReflectionHistory(q,fetch);
    Require(result.taps==2,"Border must retain distinct in-bounds taps");
    Near(result.support,.5,"Border support must not duplicate clamped taps");Near(result.age,3,"Border confidence");
    Require(glm::length(result.color-glm::vec3(.5f,0,.5f))<1e-6f,"Border color normalization");
    q.uv={.25f,.25f};result=GatherReflectionHistory(q,fetch);
    Require(result.taps==1 && result.color==colors[0],"Texel center must ignore zero-weight neighbors");
    taps[0].receiver.w=8;result=GatherReflectionHistory(q,fetch);Near(result.age,8,"Age cap");
    taps[0].receiver.x=.1f;result=GatherReflectionHistory(q,fetch);
    Require(result.margin<2e-6f,"A sample on a geometric cutoff must be reported as a numerical boundary");
    taps[0].receiver.x=0;
    for(auto& tap:taps)tap.receiver.w=0;
    q.uv={.5f,.5f};result=GatherReflectionHistory(q,fetch);
    Require(result.taps==0 && result.reason==5 && result.age==1 && result.support==0,"All-invalid history must reset");
    q.uv={1,.5f};Require(GatherReflectionHistory(q,fetch).reason==4,"Outside projection must reject");
    std::cout<<"Reflection bilinear history: material/geometry rejection, normalization, borders, confidence and reset OK\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
