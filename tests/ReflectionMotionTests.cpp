#include "Core/ReflectionMotion.h"
#include "Core/RayQueryScene.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <iostream>
#include <stdexcept>
void Require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
int main(){try{
    const glm::vec3 camera(0,3,7),hit(0,1.2f,0);
    auto projection=glm::perspectiveRH_ZO(glm::radians(55.f),16.f/9,.1f,100.f);
    projection[1][1]*=-1;
    const auto vp=projection*glm::lookAtRH(camera,glm::vec3(0,0,0),glm::vec3(0,1,0));
    glm::vec2 uv;glm::vec3 receiver;
    Require(ProjectReflectionHistory(hit,glm::vec3(0),camera,vp,uv,receiver),"Stationary hit must project");
    Require(glm::distance(receiver,glm::vec3(0,0,2))<1e-5f,"Mirror construction must recover analytic receiver");
    const auto clip=vp*glm::vec4(0,0,2,1);
    Require(glm::distance(uv,glm::vec2(clip)/clip.w*.5f+.5f)<1e-6f,"Virtual hit and floor receiver must share a pixel");
    Require(ProjectReflectionHistory(hit,glm::vec3(.3f,0,0),camera,vp,uv,receiver),"Translated hit must project");
    Require(glm::distance(receiver,glm::vec3(-.3f*3/4.2f,0,2))<1e-5f,"Previous receiver must follow translated virtual hit, not current receiver");
    const auto previousHit=hit-glm::vec3(.3f,0,0);
    Require(glm::dot(glm::normalize(previousHit-receiver),glm::reflect(glm::normalize(receiver-camera),glm::vec3(0,1,0)))>.999999f,"Reprojection must obey reflection law");
    Require(!ProjectReflectionHistory(glm::vec3(0,-1,0),glm::vec3(0),camera,vp,uv,receiver),"Reject hits below the plane");
    Require(!ProjectReflectionHistory(glm::vec3(0,1,20),glm::vec3(0),camera,vp,uv,receiver),"Reject previous hits behind camera");
    Require(!ProjectReflectionHistory(glm::vec3(100,1,0),glm::vec3(0),camera,vp,uv,receiver),"Reject outside viewport");
    auto mesh=CreateRayQueryScene(false,true,true);
    const auto moving=ReflectionMotionVertexCount(mesh);
    Require(moving==6*6*6*4 && moving<mesh.vertices.size(),"Checkerboard must occupy contiguous moving prefix");
    for(uint32_t i=0;i<moving;++i){const auto& v=mesh.vertices[i];Require(v.position[1]>.29f && v.position[1]<1.41f,"Moving box must remain above reflection plane");}
    bool receiverFound=false;
    for(const auto& sub:mesh.subMeshes){
        const bool receiverMaterial=mesh.materials[sub.materialId].rayMirror;
        for(uint32_t i=sub.firstIndex;i<sub.firstIndex+sub.indexCount;++i)
            Require(receiverMaterial?mesh.indices[i]>=moving:!receiverFound || mesh.indices[i]>=moving,"Static receiver indices must not alias moving vertices");
        receiverFound|=receiverMaterial;
    }
    std::cout<<"Reflection motion: mirror projection, translation, reflection law, rejection and scene partition OK\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
