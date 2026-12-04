#pragma once
#include "MeshData.h"
#include "StairCourse.h"
inline MeshData CreateStairCourseMesh(const glm::mat4& placement,float ground){
    MeshData mesh;
    for(auto color:{glm::vec3(.18f,.22f,.26f),glm::vec3(.24f,.48f,.55f),glm::vec3(.31f,.57f,.61f),glm::vec3(.25f,.65f,.42f)}){
        MaterialData m;for(int k=0;k<3;++k)m.diffuseColor[k]=color[k];m.roughness=.8f;mesh.materials.push_back(m);
    }
    auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,glm::vec3 normal,int material){
        const auto base=uint32_t(mesh.vertices.size()),index=uint32_t(mesh.indices.size());
        for(auto p:{a,b,c,d}){p.y+=ground;p=glm::vec3(placement*glm::vec4(p,1));const auto n=glm::mat3(placement)*normal;Vertex v{};for(int k=0;k<3;++k){v.position[k]=p[k];v.normal[k]=n[k];v.color[k]=1;}mesh.vertices.push_back(v);}
        for(uint32_t i:{0u,1u,2u,0u,2u,3u})mesh.indices.push_back(base+i);
        mesh.subMeshes.push_back({index,6,material});
    };
    quad({-9,0,-9},{-9,0,9},{9,0,9},{9,0,-9},{0,1,0},0);
    // Painted bottom entry corridor: no raised geometry or invisible route snap.
    for(float z:{-.55f,.55f})quad({-1.2f,.001f,z-.01f},{-1.2f,.001f,z+.01f},{-.3f,.001f,z+.01f},{-.3f,.001f,z-.01f},{0,1,0},3);
    quad({-1.21f,.001f,-.55f},{-1.21f,.001f,.55f},{-1.19f,.001f,.55f},{-1.19f,.001f,-.55f},{0,1,0},3);
    for(int i=0;i<StairCourse::Count;++i){
        const float x=StairCourse::Start+i*StairCourse::Run,end=i==StairCourse::Count-1?StairCourse::TopEnd:x+StairCourse::Run,y=(i+1)*StairCourse::Rise,z=StairCourse::HalfWidth;
        quad({x,y,-z},{x,y,z},{end,y,z},{end,y,-z},{0,1,0},1+i%2);
        quad({x,0,-z},{x,0,z},{x,y,z},{x,y,-z},{-1,0,0},1);
        quad({x,0,z},{end,0,z},{end,y,z},{x,y,z},{0,0,1},1);
        quad({end,0,-z},{x,0,-z},{x,y,-z},{end,y,-z},{0,0,-1},1);
        quad({end,0,z},{end,0,-z},{end,y,-z},{end,y,z},{1,0,0},1);
    }
    for(float z:{-.55f,.55f})quad({StairCourse::TopStart+.35f,StairCourse::PlatformHeight+.001f,z-.01f},{StairCourse::TopStart+.35f,StairCourse::PlatformHeight+.001f,z+.01f},{StairCourse::TopStart+1.2f,StairCourse::PlatformHeight+.001f,z+.01f},{StairCourse::TopStart+1.2f,StairCourse::PlatformHeight+.001f,z-.01f},{0,1,0},3);
    return mesh;
}
