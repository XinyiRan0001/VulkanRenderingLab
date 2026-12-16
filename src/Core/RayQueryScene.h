#pragma once
#include "MeshData.h"
#include <cmath>
inline MeshData CreateRayQueryScene(bool character = false, bool roughReflection = false, bool translatingObject = false, bool locomotion = false)
{
    MeshData mesh;
    const auto material = [&](glm::vec3 color, float metal, float rough, bool mirror = false) {
        MaterialData m;
        for (int k = 0; k < 3; ++k)
            m.diffuseColor[k] = color[k];
        m.metallic = metal;
        m.roughness = rough;
        m.rayMirror = mirror;
        mesh.materials.push_back(m);
        return int(mesh.materials.size() - 1);
    };
    int wall = material({.22f, .25f, .3f}, 0, .85f),
        red = material({.65f, .035f, .02f}, 0, .32f), gold = material({.8f, .48f, .12f}, .75f, .18f),
        blue = material({.025f, .35f, .55f}, 0, .24f), pink = material({.7f, .025f, .3f}, 0, .4f);
    // Separate receiver materials select hit shading without changing the source objects.
    int toon = material({.88f, .9f, .95f}, 1, .03f, true);
    mesh.materials[toon].reflectionStyle = 1;
    mesh.materials[toon].reflectionProfile = 0;
    int duotone = material({.88f, .9f, .95f}, 1, .03f, true);
    mesh.materials[duotone].reflectionStyle = 2;
    mesh.materials[duotone].reflectionProfile = 1;
    const auto quad = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, glm::vec3 n, int mat) {
        uint32_t first = uint32_t(mesh.vertices.size()), index = uint32_t(mesh.indices.size());
        for (auto p : {a, b, c, d})
        {
            Vertex v{};
            for (int k = 0; k < 3; ++k)
            {
                v.position[k] = p[k];
                v.normal[k] = n[k];
                v.color[k] = 1;
            }
            mesh.vertices.push_back(v);
        }
        for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u})
            mesh.indices.push_back(first + k);
        mesh.subMeshes.push_back({index, 6, mat});
    };
    if(locomotion){
        // An unobstructed measured floor for judging stride against world travel.
        quad({-10,0,-10},{-10,0,10},{10,0,10},{10,0,-10},{0,1,0},toon);
        for(int i=-10;i<=10;++i){const float x=float(i),w=.012f;
            quad({x-w,.002f,-10},{x-w,.002f,10},{x+w,.002f,10},{x+w,.002f,-10},{0,1,0},wall);
            quad({-10,.002f,x-w},{-10,.002f,x+w},{10,.002f,x+w},{10,.002f,x-w},{0,1,0},wall);
        }
        quad({-8,.3f,-8},{8,.3f,-8},{8,3.5f,-8},{-8,3.5f,-8},{0,0,1},duotone);
        return mesh;
    }
    if(translatingObject){
        // A contiguous dynamic prefix. Checkerboard material boundaries make
        // reflected motion and stale-history smearing easier to inspect.
        const glm::vec3 center(0,.85f,-.6f);
        constexpr float half=.55f;constexpr int grid=6;
        const glm::vec3 normals[]={{0,0,1},{0,0,-1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}};
        for(auto n:normals){
            const auto u=std::abs(n.y)>.5f?glm::vec3(1,0,0):glm::normalize(glm::cross(glm::vec3(0,1,0),n));
            const auto v=glm::cross(n,u);
            for(int y=0;y<grid;++y)for(int x=0;x<grid;++x){
                const auto a=center+n*half+u*(-half+2*half*x/grid)+v*(-half+2*half*y/grid);
                const auto du=u*(2*half/grid),dv=v*(2*half/grid);
                quad(a,a+du,a+du+dv,a+dv,n,(x+y)%2?red:blue);
            }
        }
    }
    if (roughReflection)
    {
        constexpr float edges[] = {-4.f, -1.33f, 1.33f, 4.f};
        constexpr float roughness[] = {.04f, .27f, .55f};
        for (int i = 0; i < 3; ++i)
        {
            int panel = material({.75f, .77f, .8f}, 1, roughness[i], true);
            mesh.materials[panel].reflectionStyle = 3; // Single-bounce rough receiver.
            const float left = edges[i], right = edges[i + 1];
            quad({left, 0, -3}, {left, 0, 5}, {right, 0, 5}, {right, 0, -3}, {0, 1, 0}, panel);
        }
    }
    else
        quad({-4, 0, -3}, {-4, 0, 5}, {4, 0, 5}, {4, 0, -3}, {0, 1, 0}, toon);
    quad({-4, 0, -3.05f}, {4, 0, -3.05f}, {4, 4, -3.05f}, {-4, 4, -3.05f}, {0, 0, 1}, wall);
    quad({-4, 0, 5}, {-4, 0, -3.05f}, {-4, 4, -3.05f}, {-4, 4, 5}, {1, 0, 0}, wall);
    if (!roughReflection)
        quad({-2.7f, .3f, -3}, {2.7f, .3f, -3}, {2.7f, 3.5f, -3}, {-2.7f, 3.5f, -3}, {0, 0, 1}, duotone);
    const auto sphere = [&](glm::vec3 center, float radius, int mat) {
        uint32_t first = uint32_t(mesh.vertices.size()), index = uint32_t(mesh.indices.size());
        constexpr int rows = 24, cols = 48;
        for (int y = 0; y <= rows; ++y)
            for (int x = 0; x <= cols; ++x)
            {
                float theta = 3.14159265f * y / rows, phi = 6.2831853f * x / cols;
                glm::vec3 n(std::sin(theta) * std::cos(phi), std::cos(theta),
                            std::sin(theta) * std::sin(phi));
                auto p = center + radius * n;
                Vertex v{};
                for (int k = 0; k < 3; ++k)
                {
                    v.position[k] = p[k];
                    v.normal[k] = n[k];
                    v.color[k] = 1;
                }
                mesh.vertices.push_back(v);
            }
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < cols; ++x)
            {
                uint32_t a = first + y * (cols + 1) + x, b = a + cols + 1;
                for (uint32_t k : {a, a + 1, b, a + 1, b + 1, b})
                    mesh.indices.push_back(k);
            }
        mesh.subMeshes.push_back({index, uint32_t(mesh.indices.size()) - index, mat});
    };
    if (roughReflection)
    {
        if(translatingObject)return mesh;
        // Identical source objects make the lobe widths easier to compare.
        for (float x : {-2.55f, .88f, 2.55f})
            sphere({x, .48f, -1.45f}, .48f, red);
        return mesh;
    }
    sphere(character ? glm::vec3(-1.9f, .7f, .4f) : glm::vec3(-1.35f, .7f, .1f), .7f, red);
    sphere(character ? glm::vec3(1.9f, .85f, -.7f) : glm::vec3(1.15f, .85f, -.7f), .85f, gold);
    sphere(character ? glm::vec3(2.8f, .38f, 1.5f) : glm::vec3(.15f, .38f, 1.5f), .38f, blue);
    // Behind the default camera: absent from its raster image, still in the TLAS.
    sphere({0, 1.5f, 7}, .8f, pink);
    return mesh;
}

inline uint32_t ReflectionMotionVertexCount(const MeshData& mesh){
    for(const auto& sub:mesh.subMeshes)
        if(mesh.materials.at(sub.materialId).rayMirror)return mesh.indices.at(sub.firstIndex);
    return 0;
}
