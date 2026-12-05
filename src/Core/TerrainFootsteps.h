#pragma once
#include "StairCourse.h"
#include <glm/glm.hpp>
#include <array>
#include <limits>

// Surface patches in the same model-space coordinates as the rendered course.
// Ground is four patches around the solid stairs, not a plane through them.
namespace TerrainFootsteps {
constexpr float Margin=.025f,MaxRise=StairCourse::Rise+.001f;
struct Bounds {glm::vec2 low,high;int level;};
inline std::array<Bounds,8> Patches(){
    using namespace StairCourse;
    return {{{{-GroundBound,-GroundBound},{Start,GroundBound},0},
             {{TopEnd,-GroundBound},{GroundBound,GroundBound},0},
             {{Start,-GroundBound},{TopEnd,-HalfWidth},0},
             {{Start,HalfWidth},{TopEnd,GroundBound},0},
             {{Start,-HalfWidth},{Start+Run,HalfWidth},1},
             {{Start+Run,-HalfWidth},{Start+2*Run,HalfWidth},2},
             {{Start+2*Run,-HalfWidth},{TopStart,HalfWidth},3},
             {{TopStart,-HalfWidth},{TopEnd,HalfWidth},4}}};
}
struct Landing {glm::vec3 point{};int level=0;bool valid=false;};
inline glm::vec2 ContactInterval(glm::vec3 from,glm::vec3 to,glm::vec2 low,glm::vec2 high,const Bounds& patch){
    const auto a=glm::vec2(from.x,from.z),delta=glm::vec2(to.x-from.x,to.z-from.z);
    const auto lo=patch.low-high-glm::vec2(.015f),hi=patch.high-low+glm::vec2(.015f);
    float enter=0,leave=1;
    for(int axis=0;axis<2;++axis){
        if(std::abs(delta[axis])<1e-7f){if(a[axis]<lo[axis] || a[axis]>hi[axis])return {-1,-1};continue;}
        float first=(lo[axis]-a[axis])/delta[axis],last=(hi[axis]-a[axis])/delta[axis];if(first>last)std::swap(first,last);
        enter=std::max(enter,first);leave=std::min(leave,last);
    }
    return enter<=leave?glm::vec2(enter,leave):glm::vec2(-1);
}
inline Landing Find(glm::vec3 desired,glm::vec2 low,glm::vec2 high,
                    glm::vec3 from,glm::vec3 support,float ground,float radius,int requiredLevel=-1){
    Landing result;float best=std::numeric_limits<float>::max();
    for(const auto patch:Patches()){
        if(requiredLevel>=0 && patch.level!=requiredLevel)continue;
        const auto lo=patch.low-low+glm::vec2(Margin),hi=patch.high-high-glm::vec2(Margin);
        if(lo.x>hi.x || lo.y>hi.y)continue;
        const auto p=glm::clamp(glm::vec2(desired.x,desired.z),lo,hi);
        const glm::vec3 goal(p.x,ground+patch.level*StairCourse::Rise,p.y);
        // A normal alternating step may move the trailing foot two risers,
        // but its landing stays within one riser of the supporting foot.
        if(std::abs(goal.y-support.y)>MaxRise || std::abs(goal.y-from.y)>2*MaxRise ||
           glm::length(glm::vec2(goal.x-from.x,goal.z-from.z))>radius)continue;
        const float cost=glm::length(glm::vec2(goal.x-desired.x,goal.z-desired.z));
        if(cost<best){best=cost;result={goal,patch.level,true};}
    }
    return result;
}
}
