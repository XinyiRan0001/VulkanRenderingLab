#pragma once

#include <glm/glm.hpp>

struct PointLight
{
    glm::vec4 position{ 0.0f };
    glm::vec4 color{ 1.0f };
};

struct UniformBufferObject
{
    glm::mat4 model{ 1.0f };
    glm::mat4 view{ 1.0f };
    glm::mat4 proj{ 1.0f };
    glm::mat4 lightViewProj{ 1.0f };

    alignas(16) glm::ivec4 shadowSettings{ 3, 0, 0, 0 };

    PointLight pointLight;
    glm::vec4 cameraPosition;
    glm::vec4 lightingSettings{0.f,0.f,0.f,18.f}; // environment rotation, component, AO enabled, PCSS softness (texels)
    glm::vec4 rayShadowSettings{0.f,1.f,0.f,0.f}; // radius (world units), samples, visibility preview, reserved
};
