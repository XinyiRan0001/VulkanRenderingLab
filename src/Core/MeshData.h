#pragma once

#include "Vertex.h"
#include "InstanceData.h"
#include "TextureData.h"
#include <array>

#include <string>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

// =========================================================
// A contiguous index range rendered with one material.
// =========================================================

struct SubMesh
{
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;
    int materialId = -1;
    uint32_t instanceCount = 1;
    uint32_t firstInstance = 0;
    bool occluder = false;
    glm::vec4 localSphere{0.0f}; // prototype bounds, before instance/global transforms
    std::string instanceGroupName; // optional debug label; grouping uses the instance range
    bool transparent=false, doubleSided=false;
};

// =========================================================
// CPU-side material description.
//
// diffuseColor is retained because the OBJ loader currently
// imports the MTL diffuse colour into this field.
// =========================================================

struct MaterialData
{
    float diffuseColor[3] =
    {
        1.0f,
        1.0f,
        1.0f
    };

    float alpha=1.f;
    bool blend=false, doubleSided=false, mipmapped=false;
    bool rayMirror=false;
    int reflectionStyle=0; // 0: PBR, 1: Toon, 2: cool/warm.
    int reflectionProfile=-1; // Stable scene receiver slot; independent of selected shading style.
    float metallic = 0.0f;
    float roughness = 0.5f;
    float ambientOcclusion = 1.0f;

    bool hasDiffuseTexture = false;
    // base color, normal, metallic-roughness, occlusion, emissive; -1 = fallback.
    std::array<int, 5> textures{{-1, -1, -1, -1, -1}};
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
    glm::vec3 emissive = glm::vec3(0.0f);
};

// =========================================================
// Per-draw material data sent through Vulkan push constants.
//
// GLSL layout:
//
// layout(push_constant) uniform MaterialPushConstant
// {
//     ivec4 flags;
//     vec4 baseColor;
//     vec4 emissive;
//     vec4 textureSettings;
//     vec4 properties;
// };
//
// flags.x = use base color texture; flags.y bits = normal, MR, AO, emissive
// flags.z = main vertex shader uses compacted visible-instance IDs
// flags.w = base offset of this group in the compacted visible-ID buffer
// textureSettings.xy = normal scale, occlusion strength
// textureSettings.z = receiver profile slot + 1 (0 means unassigned)
//
// properties.x  = metallic
// properties.y  = roughness
// properties.z  = ambient occlusion
// properties.w  = 0 for ordinary surfaces; 1 + reflectionStyle for ray mirrors
// =========================================================

struct alignas(16) MaterialPushConstants
{
    alignas(16) glm::ivec4 flags =
        glm::ivec4(0);

    alignas(16) glm::vec4 baseColor =
        glm::vec4(1.0f);

    alignas(16) glm::vec4 emissive = glm::vec4(0.0f);
    alignas(16) glm::vec4 textureSettings = glm::vec4(1.0f);

    alignas(16) glm::vec4 properties =
        glm::vec4(
            0.0f,
            0.5f,
            1.0f,
            0.0f
        );
};

static_assert(
    sizeof(MaterialPushConstants) == 80,
    "MaterialPushConstants must be exactly 80 bytes."
    );

struct MeshData
{
    std::vector<InstanceData> instances{InstanceData{}};
    std::vector<TextureData> images;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    std::vector<SubMesh> subMeshes;
    std::vector<MaterialData> materials;
};
