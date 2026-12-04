#pragma once
#include "StairCourse.h"
#include <glm/glm.hpp>

namespace StairNavigation {
// Reserve the animated shoe's forward reach and lateral stance around the
// solid staircase. Only a validated bottom approach may cross this boundary.
constexpr float Left=StairCourse::Start-.7f,Right=StairCourse::TopEnd+.7f,HalfWidth=StairCourse::HalfWidth+.65f;
// Eight keyboard directions can be 22.5 degrees from the course at arbitrary
// camera yaw. Keep a small margin without accepting sideways approaches.
constexpr float EntryAlignment=.9063078f; // cos(25 degrees)
inline float Outside(glm::vec3 p){return std::max({Left-p.x,p.x-Right,std::abs(p.z)-HalfWidth});}
inline glm::vec3 Slide(glm::vec3 from,glm::vec3 to){
    for(int pass=0;pass<2;++pass){
        const auto delta=to-from;
        if(Outside(from)<=0){return Outside(to)>Outside(from)?to:from;}
        float enter=0,leave=1;int normal=-1;
        for(int axis:{0,2}){const float lo=axis==0?Left:-HalfWidth,hi=axis==0?Right:HalfWidth;
            if(std::abs(delta[axis])<1e-7f){if(from[axis]<lo || from[axis]>hi)return to;continue;}
            float a=(lo-from[axis])/delta[axis],b=(hi-from[axis])/delta[axis];if(a>b)std::swap(a,b);
            if(a>enter){enter=a;normal=axis;}leave=std::min(leave,b);
        }
        if(normal<0 || enter>leave || enter>1 || leave<0)return to;
        auto hit=from+delta*std::max(0.f,enter-.0001f);
        to[normal]=hit[normal];from=hit;
    }
    return to;
}
inline bool BottomApproach(glm::vec3 position,glm::vec3 direction,float yaw){
    const float length=glm::length(direction);
    return length>.2f && direction.x/length>EntryAlignment && std::cos(yaw)>EntryAlignment && position.x<-.3f && std::abs(position.z)<.55f;
}
inline glm::vec3 PlatformClamp(glm::vec3 point){
    point.x=glm::clamp(point.x,StairCourse::TopStart+.3f,StairCourse::TopEnd-.7f);
    point.z=glm::clamp(point.z,-StairCourse::HalfWidth+.7f,StairCourse::HalfWidth-.7f);return point;
}
inline bool TopApproach(glm::vec3 position,glm::vec3 direction,float yaw){
    const float length=glm::length(direction);
    return length>.2f && direction.x/length<-EntryAlignment && std::cos(yaw)<-EntryAlignment && std::abs(position.z)<.55f;
}
}
