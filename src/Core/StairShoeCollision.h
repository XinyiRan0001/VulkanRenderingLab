#pragma once
#include "StairCourse.h"
#include <glm/glm.hpp>
#include <vector>

struct StairShoeOverlap {float depth=0,height=0;glm::vec3 point{};};
// Clip the rendered triangle against tread prisms. Vertex-only height tests
// miss a sloping edge passing through a riser between otherwise valid vertices.
inline StairShoeOverlap StairTriangleOverlap(glm::vec3 a,glm::vec3 b,glm::vec3 c,float ground){
    using namespace StairCourse;StairShoeOverlap result;
    const float minX=std::min({a.x,b.x,c.x}),maxX=std::max({a.x,b.x,c.x}),minY=std::min({a.y,b.y,c.y});
    for(int level=1;level<=Count;++level){
        const float left=Start+(level-1)*Run+.00001f,right=(level==Count?TopEnd:Start+level*Run)-.00001f,height=level*Rise;
        if(maxX<left || minX>right || minY>=ground+height)continue;
        std::vector<glm::vec3> polygon{a,b,c};
        auto clip=[&](int axis,float boundary,bool greater){
            if(polygon.empty())return;std::vector<glm::vec3> output;auto previous=polygon.back();
            float old=greater?previous[axis]-boundary:boundary-previous[axis];
            for(auto current:polygon){const float value=greater?current[axis]-boundary:boundary-current[axis];
                if((value>=0)!=(old>=0))output.push_back(glm::mix(previous,current,old/(old-value)));
                if(value>=0)output.push_back(current);previous=current;old=value;}
            polygon=std::move(output);
        };
        clip(0,left,true);clip(0,right,false);clip(2,-HalfWidth,true);clip(2,HalfWidth,false);
        for(auto p:polygon)if(ground+height-p.y>result.depth)result={ground+height-p.y,height,p};
    }
    return result;
}
