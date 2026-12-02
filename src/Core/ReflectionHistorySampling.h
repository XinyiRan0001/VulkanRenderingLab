#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

struct ReflectionHistoryTap {
    glm::vec4 color{},receiver{},guide{},surface{};
};
struct ReflectionHistoryQuery {
    glm::vec2 uv{};glm::ivec2 size{};
    glm::vec3 receiver{},hit{},normal{};
    float roughness=0,identity=0,receiverTolerance=0,hitTolerance=0;
};
struct ReflectionHistoryGather {
    glm::vec3 color{};float age=1,support=0,margin=1;int reason=4,taps=0;
};
inline int ValidateReflectionHistoryTap(const ReflectionHistoryQuery& q,const ReflectionHistoryTap& t){
    if(t.receiver.w<=0 || glm::distance(q.receiver,glm::vec3(t.receiver))>=q.receiverTolerance)return 5;
    if(std::abs(std::abs(t.color.w)-q.roughness)>=.001f)return 6;
    if(t.surface.w!=q.identity || glm::dot(q.normal,glm::vec3(t.guide))<=.95f ||
       glm::distance(q.hit,glm::vec3(t.surface))>=q.hitTolerance)return 7;
    return 8;
}
// Independent CPU reference: no clamped/duplicated border taps, and rejected
// colors never enter the sum. Effective age retains only valid kernel support.
template<class Fetch>
ReflectionHistoryGather GatherReflectionHistory(const ReflectionHistoryQuery& q,Fetch fetch,bool supportAware=true){
    ReflectionHistoryGather result;
    if(q.size.x<=0 || q.size.y<=0 || !glm::all(glm::greaterThanEqual(q.uv,glm::vec2(0))) ||
       !glm::all(glm::lessThan(q.uv,glm::vec2(1))))return result;
    const auto position=q.uv*glm::vec2(q.size)-.5f;
    const auto base=glm::ivec2(glm::floor(position));
    const auto fraction=glm::fract(position);
    const auto nearest=glm::ivec2(q.uv*glm::vec2(q.size));
    glm::vec3 sum(0);float ageSum=0;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        const auto p=base+glm::ivec2(x,y);
        const float weight=(x?fraction.x:1-fraction.x)*(y?fraction.y:1-fraction.y);
        if(weight<=0 || p.x<0 || p.y<0 || p.x>=q.size.x || p.y>=q.size.y)continue;
        const auto tap=fetch(p);
        if(tap.receiver.w>0 && std::abs(std::abs(tap.color.w)-q.roughness)<.001f && tap.surface.w==q.identity){
            result.margin=std::min({result.margin,
                std::abs(glm::distance(q.receiver,glm::vec3(tap.receiver))-q.receiverTolerance),
                std::abs(glm::distance(q.hit,glm::vec3(tap.surface))-q.hitTolerance),
                std::abs(glm::dot(q.normal,glm::vec3(tap.guide))-.95f)});
        }
        const int reason=ValidateReflectionHistoryTap(q,tap);
        if(p==nearest)result.reason=reason;
        if(reason!=8)continue;
        sum+=weight*glm::vec3(tap.color);ageSum+=weight*tap.receiver.w;
        result.support+=weight;++result.taps;
    }
    if(result.support>1e-6f){
        result.color=sum/result.support;
        result.age=std::min(1+(supportAware?ageSum:ageSum/result.support),8.f);result.reason=8;
    }
    return result;
}
