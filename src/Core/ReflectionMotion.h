#pragma once
#include <glm/glm.hpp>
#include <cmath>

// One bounce on the static y=0 plane; translation only, no deformation/rotation.
// Project the previous virtual hit, then intersect its camera ray with the plane.
inline bool ProjectReflectionHistory(glm::vec3 hit,glm::vec3 delta,glm::vec3 previousCamera,
    const glm::mat4& previousViewProjection,glm::vec2& uv,glm::vec3& receiver){
    const auto previousHit=hit-delta;
    const glm::vec3 virtualHit(previousHit.x,-previousHit.y,previousHit.z);
    const auto clip=previousViewProjection*glm::vec4(virtualHit,1);
    const auto ray=virtualHit-previousCamera;
    if(!std::isfinite(clip.w) || clip.w<=0 || clip.z<0 || clip.z>clip.w ||
       previousHit.y<=0 || previousCamera.y<=0 || std::abs(ray.y)<1e-6f)return false;
    const float t=-previousCamera.y/ray.y;
    if(t<=0 || t>=1)return false;
    uv=glm::vec2(clip)/clip.w*.5f+.5f;
    receiver=previousCamera+t*ray;
    return glm::all(glm::greaterThanEqual(uv,glm::vec2(0))) && glm::all(glm::lessThan(uv,glm::vec2(1)));
}
