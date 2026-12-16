#include "../Workbench/Workbench.h"
#include "CharacterLocomotion.h"
#include "StairCourseMesh.h"
#include "LegIK.h"
#include "RoughReflectionFilter.h"
#include "VulkanContext.h"

#include "Window.h"
#include "PhysicalDevice.h"
#include "LogicalDevice.h"
#include "Swapchain.h"
#include "RenderPass.h"
#include "Framebuffer.h"
#include "CommandManager.h"
#include "Renderer.h"
#include "GraphicsPipeline.h"
#include "Buffer.h"
#include "Vertex.h"
#include "Image.h"
#include "UniformBufferObject.h"
#include "DescriptorManager.h"
#include "GLTFLoader.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include "AoMotionScene.h"
#include "GpuSkinning.h"
#include "AnimationPanel.h"
#include "RayQueryReflections.h"
#include "RayQueryScene.h"
#include "DescriptorSetLayout.h"
#include "OBJLoader.h"
#include "MeshData.h"
#include "InstancedScene.h"
#include "GpuCulling.h"
#include "HiZ.h"
#include "ScenePrepass.h"
#include <tuple>
#include <cstring>
#include <map>
#include "HiZInspector.h"
#include "FrustumDebug.h"
#include "TextureData.h"
#include "TextureImage.h"
#include "ShadowRenderPass.h"
#include "ShadowFramebuffer.h"
#include "ShadowPipeline.h"
#include "SkyboxPipeline.h"
#include <algorithm>

#include <limits>
#include <array>
#include <iostream>
#include <stdexcept>
#include <cstdint>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace {
const char* MaterialViewName(int mode) {
    static const char* names[] = {"Shaded", "Base Color", "World Normal", "Roughness", "Metallic", "AO"};
    return names[mode];
}
const char* LightingViewName(int mode) {
    static const char* names[] = {"Combined", "Direct Only", "Diffuse IBL", "Specular IBL"};
    return names[mode];
}
}

VulkanContext::VulkanContext(Window& window, const std::string& scenePath, uint32_t stressCount, bool verifyCulling, bool occlusionScene, bool mixedScene, bool verifyPrepass, bool halfAo, bool aoMotionScene, const std::string& animatedPath, bool rayScene, bool verifyRay, bool roughRayScene, const std::string& legIkSide, bool splitRayBlas, bool deviceLocalRayTriangles, bool deviceLocalSkinningOutput, bool deviceLocalSkinningInput, bool deviceLocalSkinningDelta, bool reflectionMotionScene,bool stairsScene,bool verifySkinningOnly)
    : m_Window(window)
{
    // =========================================================
    // Vulkan base objects
    // =========================================================

    m_HalfAo=halfAo;
    if (stressCount > 10000 || (stressCount && !scenePath.empty()))
        throw std::runtime_error("--stress-count accepts 1..10000 and cannot be combined with --scene");
    if (occlusionScene && (!stressCount || !scenePath.empty())) throw std::runtime_error("Occlusion scene requires a stress grid");
    if(mixedScene && (!occlusionScene || stressCount<2)) throw std::runtime_error("Mixed scene requires a wall and at least two instances");
    m_MixedScene=mixedScene;
    m_StressCount = stressCount;
    m_VerifyCulling = verifyCulling;
    CreateInstance();
    CreateSurface();

    m_PhysicalDevice = std::make_unique<PhysicalDevice>(
        m_Instance,
        m_Surface
    );

    m_LogicalDevice = std::make_unique<LogicalDevice>(
        *m_PhysicalDevice,rayScene
    );

    m_Swapchain = std::make_unique<Swapchain>(
        m_Window,
        *m_PhysicalDevice,
        *m_LogicalDevice,
        m_Surface
    );

    m_RenderPass = std::make_unique<RenderPass>(
        *m_LogicalDevice,
        *m_Swapchain,verifyPrepass
    );

    // =========================================================
    // Main depth buffer
    // =========================================================

    m_DepthImage = std::make_unique<Image>(
        *m_PhysicalDevice,
        *m_LogicalDevice,
        m_Swapchain->GetExtent().width,
        m_Swapchain->GetExtent().height,
        VK_FORMAT_D32_SFLOAT,
        VK_IMAGE_TILING_OPTIMAL,
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        VK_IMAGE_ASPECT_DEPTH_BIT
    );

    // =========================================================
// Shadow map depth image
// =========================================================

    constexpr uint32_t SHADOW_MAP_WIDTH = 2048;
    constexpr uint32_t SHADOW_MAP_HEIGHT = 2048;

    std::cout
        << "[Shadow] Creating shadow depth image..."
        << std::endl;

    m_ShadowDepthImage = std::make_unique<Image>(
        *m_PhysicalDevice,
        *m_LogicalDevice,
        SHADOW_MAP_WIDTH,
        SHADOW_MAP_HEIGHT,
        VK_FORMAT_D32_SFLOAT,
        VK_IMAGE_TILING_OPTIMAL,
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        VK_IMAGE_ASPECT_DEPTH_BIT
    );

    std::cout
        << "[Shadow] Shadow depth image created successfully."
        << std::endl;

    std::cout
        << "[Shadow] Creating shadow render pass..."
        << std::endl;

    m_ShadowRenderPass =
        std::make_unique<ShadowRenderPass>(
            *m_LogicalDevice
        );

    std::cout
        << "[Shadow] Shadow render pass ready."
        << std::endl;

    std::cout
        << "[Shadow] Creating shadow framebuffer..."
        << std::endl;

    m_ShadowFramebuffer =
        std::make_unique<ShadowFramebuffer>(
            *m_LogicalDevice,
            *m_ShadowRenderPass,
            m_ShadowDepthImage->GetView(),
            SHADOW_MAP_WIDTH,
            SHADOW_MAP_HEIGHT
        );

    std::cout
        << "[Shadow] Shadow framebuffer ready."
        << std::endl;

    std::cout
    << "[Shadow] Creating shadow pipeline..."
    << std::endl;

    

    CreateShadowSampler();

    // =========================================================
    // Swapchain framebuffers
    // =========================================================

    m_Framebuffer = std::make_unique<Framebuffer>(
        *m_LogicalDevice,
        *m_Swapchain,
        *m_RenderPass,
        m_DepthImage->GetView()
    );

    // =========================================================
// Shared descriptor set layout
// =========================================================

m_DescriptorSetLayout =
    std::make_unique<DescriptorSetLayout>(
        *m_LogicalDevice
    );

// =========================================================
// Main graphics pipeline
// =========================================================

if(rayScene)m_Reflections=std::make_unique<RayQueryReflections>(*m_PhysicalDevice,*m_LogicalDevice);
m_GraphicsPipeline =
    std::make_unique<GraphicsPipeline>(
        *m_LogicalDevice,
        *m_RenderPass,
        *m_Swapchain,
        m_DescriptorSetLayout->GetHandle(),m_Reflections?m_Reflections->Layout():VK_NULL_HANDLE
    );

    m_ShadowPipeline =
    std::make_unique<ShadowPipeline>(
        *m_LogicalDevice,
        *m_ShadowRenderPass,
        m_DescriptorSetLayout->GetHandle()
    );

    // =========================================================
    // Skybox pipeline
    // =========================================================

    m_SkyboxPipeline =
        std::make_unique<SkyboxPipeline>(
            *m_LogicalDevice,
            *m_RenderPass,
            *m_Swapchain,
            m_DescriptorSetLayout->GetHandle()
        );

        std::cout
        << "[Shadow] Shadow pipeline ready."
        << std::endl;
    // =========================================================
    // Load Marry model
    // =========================================================

    MeshData combinedMesh;
    glm::mat4 characterPlacement=rayScene?glm::translate(glm::mat4(1),glm::vec3(0,.07f,.1f))*glm::rotate(glm::mat4(1),glm::radians(-90.f),glm::vec3(0,1,0)):glm::mat4(1);
    m_CharacterPlacement=characterPlacement;
    m_VerifyLegIk=verifyPrepass;
    m_IsGltfScene = !scenePath.empty() || aoMotionScene || !animatedPath.empty() || rayScene;
    if (m_IsGltfScene) {
        if(!animatedPath.empty()){
            m_AnimationRig=std::make_unique<AnimationRig>(AnimationRig::Load(animatedPath));
            if(!legIkSide.empty()){
                m_LegIk=std::make_unique<LegIK>(*m_AnimationRig,legIkSide=="control"?"both":legIkSide);
                if(legIkSide=="control")m_CharacterControl=std::make_unique<CharacterLocomotion>(*m_LegIk);
                characterPlacement[3].y=-m_LegIk->GroundHeight();
                m_CharacterPlacement=characterPlacement;
            }
            combinedMesh=GpuSkinning::BuildMesh(*m_AnimationRig,GLTFLoader::Load(animatedPath,true),!rayScene,characterPlacement);
            if(rayScene){auto room=stairsScene?CreateStairCourseMesh(characterPlacement,m_LegIk->GroundHeight()):CreateRayQueryScene(true, roughRayScene,false,legIkSide=="control");uint32_t vertexBase=uint32_t(combinedMesh.vertices.size()),indexBase=uint32_t(combinedMesh.indices.size());int materialBase=int(combinedMesh.materials.size());combinedMesh.vertices.insert(combinedMesh.vertices.end(),room.vertices.begin(),room.vertices.end());for(auto index:room.indices)combinedMesh.indices.push_back(index+vertexBase);for(auto sub:room.subMeshes){sub.firstIndex+=indexBase;sub.materialId+=materialBase;combinedMesh.subMeshes.push_back(sub);}combinedMesh.materials.insert(combinedMesh.materials.end(),room.materials.begin(),room.materials.end());}
        }
        else combinedMesh = rayScene?CreateRayQueryScene(false, roughRayScene, reflectionMotionScene):aoMotionScene ? CreateAoMotionScene() : GLTFLoader::Load(scenePath);
    } else {
    MeshData maryMesh = OBJLoader::Load(
        "assets/models/mary/Marry.obj"
    );

    // Character material defaults.
    for (MaterialData& material : maryMesh.materials)
    {
        material.metallic = 0.0f;
        material.roughness = 0.65f;
        material.ambientOcclusion = 1.0f;
    }

    // =========================================================
    // Load Floor model
    // =========================================================

    MeshData floorMesh = OBJLoader::Load(
        "assets/models/floor/floor.obj"
    );

    // =========================================================
// Load Material Lab sphere
// =========================================================

    MeshData materialBallMesh = stressCount ? CreateStressSphere() : OBJLoader::Load(
        "assets/models/materiallab/TestObj.obj");

    if (materialBallMesh.vertices.empty())
    {
        throw std::runtime_error(
            "Material Lab sphere contains no vertices."
        );
    }

    // =========================================================
    // Normalize the sphere model
    //
    // TestObj.obj may use a different source scale from Marry.
    // Normalize it into a predictable local-space size before
    // applying the renderer's shared model matrix.
    // =========================================================

    glm::vec3 boundsMin(
        std::numeric_limits<float>::max()
    );

    glm::vec3 boundsMax(
        std::numeric_limits<float>::lowest()
    );

    for (const Vertex& vertex : materialBallMesh.vertices)
    {
        const glm::vec3 position(
            vertex.position[0],
            vertex.position[1],
            vertex.position[2]
        );

        boundsMin = glm::min(
            boundsMin,
            position
        );

        boundsMax = glm::max(
            boundsMax,
            position
        );
    }

    const glm::vec3 boundsCenter =
        (boundsMin + boundsMax) * 0.5f;

    const glm::vec3 boundsSize =
        boundsMax - boundsMin;

    const float largestDimension =
        std::max(
            boundsSize.x,
            std::max(
                boundsSize.y,
                boundsSize.z
            )
        );

    if (largestDimension <= 0.000001f)
    {
        throw std::runtime_error(
            "Material Lab sphere has invalid bounds."
        );
    }

    // The normalized sphere will be approximately two local-space
    // units across. The shared 0.35 model scale then makes it about
    // 0.7 world-space units across.
    const float normalizationScale =
        2.0f / largestDimension;

    // Keep the normalized mesh centered; grid placement is applied once below.


    for (Vertex& vertex : materialBallMesh.vertices)
    {
        glm::vec3 position(
            vertex.position[0],
            vertex.position[1],
            vertex.position[2]
        );

        position =
            (position - boundsCenter) *
            normalizationScale;



        vertex.position[0] = position.x;
        vertex.position[1] = position.y;
        vertex.position[2] = position.z;
    }

    if (materialBallMesh.materials.empty())
    {
        MaterialData material{};

        material.diffuseColor[0] = 0.72f;
        material.diffuseColor[1] = 0.72f;
        material.diffuseColor[2] = 0.72f;

        material.hasDiffuseTexture = false;
        material.metallic = 0.0f;
        material.roughness = 0.18f;
        material.ambientOcclusion = 1.0f;

        materialBallMesh.materials.push_back(
            material
        );

        for (SubMesh& subMesh :
            materialBallMesh.subMeshes)
        {
            subMesh.materialId = 0;
        }
    }

    // Temporarily bake a transform into the floor vertices.
    // These values can be adjusted after seeing the result.
    for (Vertex& vertex : floorMesh.vertices)
    {
        vertex.position[0] *= 4.0f;
        vertex.position[1] *= 4.0f;
        vertex.position[2] *= 4.0f;

        // Move the floor slightly behind/below the character.
        vertex.position[2] -= 1.5f;
    }

    // The floor uses a constant material, not the character's color map.
    for (MaterialData& material : floorMesh.materials)
    {
        material.hasDiffuseTexture = false;

        material.metallic = 0.0f;
        material.roughness = 0.9f;
        material.ambientOcclusion = 1.0f;
    }

    // =========================================================
    // Combine Marry and Floor into one MeshData
    // =========================================================

    // ---------------------------------------------------------
    // Copy Marry vertices and indices
    // ---------------------------------------------------------

    combinedMesh.vertices.insert(
        combinedMesh.vertices.end(),
        maryMesh.vertices.begin(),
        maryMesh.vertices.end()
    );

    combinedMesh.indices.insert(
        combinedMesh.indices.end(),
        maryMesh.indices.begin(),
        maryMesh.indices.end()
    );

    combinedMesh.materials = maryMesh.materials;

    for (const SubMesh& sourceSubMesh : maryMesh.subMeshes)
    {
        combinedMesh.subMeshes.push_back(sourceSubMesh);
    }

    // ---------------------------------------------------------
    // Record offsets before appending Floor
    // ---------------------------------------------------------

    const uint32_t floorVertexOffset =
        static_cast<uint32_t>(
            combinedMesh.vertices.size()
            );

    const uint32_t floorIndexOffset =
        static_cast<uint32_t>(
            combinedMesh.indices.size()
            );

    const int floorMaterialOffset =
        static_cast<int>(
            combinedMesh.materials.size()
            );

    // ---------------------------------------------------------
    // Append Floor vertices
    // ---------------------------------------------------------

    combinedMesh.vertices.insert(
        combinedMesh.vertices.end(),
        floorMesh.vertices.begin(),
        floorMesh.vertices.end()
    );

    // ---------------------------------------------------------
    // Append Floor indices
    //
    // Floor indices originally begin at vertex 0.
    // They must be shifted because Marry's vertices come first.
    // ---------------------------------------------------------

    for (uint32_t index : floorMesh.indices)
    {
        combinedMesh.indices.push_back(
            index + floorVertexOffset
        );
    }

    // ---------------------------------------------------------
    // Append Floor materials
    // ---------------------------------------------------------

    combinedMesh.materials.insert(
        combinedMesh.materials.end(),
        floorMesh.materials.begin(),
        floorMesh.materials.end()
    );

    // ---------------------------------------------------------
    // Append Floor SubMeshes
    // ---------------------------------------------------------

    for (const SubMesh& sourceSubMesh : floorMesh.subMeshes)
    {
        SubMesh floorSubMesh = sourceSubMesh;

        // Floor indices begin after all Marry indices.
        floorSubMesh.firstIndex += floorIndexOffset;

        // Floor material IDs begin after all Marry materials.
        if (floorSubMesh.materialId >= 0)
        {
            floorSubMesh.materialId += floorMaterialOffset;
        }

        combinedMesh.subMeshes.push_back(
            floorSubMesh
        );
    }
    // Geometry is appended once. All placements and varying PBR parameters
    // live in the instance array, not in copied/modified vertices.
    for (auto& material : materialBallMesh.materials) material.hasDiffuseTexture = false;
    if(mixedScene) {
        AppendMixedInstances(combinedMesh,stressCount);
        std::cout << "[Instancing] Mixed objects: " << stressCount << " | prototypes: 2 | material draws per pass: 3" << std::endl;
    } else {
        const auto instances = CreateMaterialInstances(stressCount);
        AppendInstancedMesh(combinedMesh, materialBallMesh, instances);
        const uint64_t geometryBytes = materialBallMesh.vertices.size() * sizeof(Vertex) +
            materialBallMesh.indices.size() * sizeof(uint32_t);
        std::cout << "[Instancing] Objects: " << instances.size()
            << " | mesh copies: 1 | material-batch draws per pass: " << materialBallMesh.subMeshes.size()
            << " | shared mesh bytes: " << geometryBytes
            << " | instance bytes: " << instances.size() * sizeof(InstanceData)
            << " | duplicated-geometry baseline bytes: " << geometryBytes * instances.size() << std::endl;
    }
    if (occlusionScene) AppendOcclusionWall(combinedMesh);

    } // legacy OBJ demonstration
    if (!m_IsGltfScene) {
        m_CameraTarget = glm::vec3(1.0f, 0.65f, 0.0f);
        m_CameraDistance = 4.8f;
        std::cout << "[Material Lab] Left: character | Right: two material rows\n"
            << "  Top metallic=0; bottom metallic=1; roughness left to right: 0.02, 0.20, 0.45, 0.70, 1.00\n"
            << "  V: material views | E: IBL | H: background | F7: lighting components | [ / ]: environment rotation\n";
    }

    if (stressCount) {
        m_CameraTarget = glm::vec3(0.0f, 0.6f, 0.0f);
        m_CameraDistance = std::max(8.0f, std::ceil(std::sqrt(float(stressCount))) * 0.8f);
    }
    if (occlusionScene) m_CameraDistance=8.0f;
    if(aoMotionScene){m_CameraTarget={0,.35f,0};m_CameraDistance=4.f;}
    if(m_AnimationRig){m_CameraTarget={0,1.2f,0};m_CameraDistance=4.5f;}
    if(m_Reflections){m_CameraTarget={0,m_AnimationRig?.55f:1.1f,0};m_CameraDistance=m_AnimationRig?7.5f:6.f;}
    m_DefaultCameraDistance = m_CameraDistance;
    std::cout
        << "[Scene] Combined vertices: "
        << combinedMesh.vertices.size()
        << std::endl;

    std::cout
        << "[Scene] Combined indices: "
        << combinedMesh.indices.size()
        << std::endl;

    std::cout
        << "[Scene] Combined submeshes: "
        << combinedMesh.subMeshes.size()
        << std::endl;

    std::cout
        << "[Scene] Combined materials: "
        << combinedMesh.materials.size()
        << std::endl;

// =========================================================
// Test HDR loading
// =========================================================

    HDRTextureData hdrTextureData =
        TextureLoader::LoadHDR(
            "assets/textures/hdr/small_harbor_01_4k.hdr"
        );

    if (!hdrTextureData.IsValid())
    {
        throw std::runtime_error(
            "Loaded HDR texture is invalid."
        );
    }

    m_HDRTextureImage =
        std::make_unique<TextureImage>(
            *m_PhysicalDevice,
            *m_LogicalDevice,
            hdrTextureData
        );

    EmptyTextureImageCreateInfo cubemapCreateInfo{};

    constexpr uint32_t environmentCubemapSize =
        512;

    cubemapCreateInfo.width =
        environmentCubemapSize;

    cubemapCreateInfo.height =
        environmentCubemapSize;

    cubemapCreateInfo.format =
        VK_FORMAT_R16G16B16A16_SFLOAT;

    cubemapCreateInfo.usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT |
        VK_IMAGE_USAGE_TRANSFER_DST_BIT;

    cubemapCreateInfo.flags =
        VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;

    cubemapCreateInfo.viewType =
        VK_IMAGE_VIEW_TYPE_CUBE;

    cubemapCreateInfo.mipLevels =
        1;

    cubemapCreateInfo.arrayLayers =
        6;

    cubemapCreateInfo.addressMode =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

    m_EnvironmentCubemap =
        std::make_unique<TextureImage>(
            *m_PhysicalDevice,
            *m_LogicalDevice,
            cubemapCreateInfo
        );

    // =========================================================
    // Create irradiance cubemap
    // =========================================================

    constexpr uint32_t irradianceCubemapSize =
        128;

    constexpr uint32_t irradianceMipLevels =
        1;

    EmptyTextureImageCreateInfo
        irradianceCubemapCreateInfo{};

    irradianceCubemapCreateInfo.width =
        irradianceCubemapSize;

    irradianceCubemapCreateInfo.height =
        irradianceCubemapSize;

    irradianceCubemapCreateInfo.format =
        VK_FORMAT_R16G16B16A16_SFLOAT;

    irradianceCubemapCreateInfo.usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT;

    irradianceCubemapCreateInfo.flags =
        VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;

    irradianceCubemapCreateInfo.viewType =
        VK_IMAGE_VIEW_TYPE_CUBE;

    irradianceCubemapCreateInfo.mipLevels =
        irradianceMipLevels;

    irradianceCubemapCreateInfo.arrayLayers =
        6;

    irradianceCubemapCreateInfo.addressMode =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

    std::cout
        << "[IBL] About to create irradiance cubemap."
        << std::endl;

    m_IrradianceCubemap =
        std::make_unique<TextureImage>(
            *m_PhysicalDevice,
            *m_LogicalDevice,
            irradianceCubemapCreateInfo
        );

    std::cout
        << "[IBL] Irradiance cubemap created."
        << std::endl;

    // =========================================================
    // Create prefiltered environment cubemap
    //
    // Each mip level represents a different roughness:
    // mip 0            = sharp reflection
    // final mip level  = very rough reflection
    // =========================================================

    constexpr uint32_t prefilteredCubemapSize =
        128;

    const uint32_t prefilteredMipLevels =
        static_cast<uint32_t>(
            std::floor(
                std::log2(
                    static_cast<float>(
                        prefilteredCubemapSize
                    )
                )
            )
        ) + 1;

    EmptyTextureImageCreateInfo
        prefilteredCubemapCreateInfo{};

    prefilteredCubemapCreateInfo.width =
        prefilteredCubemapSize;

    prefilteredCubemapCreateInfo.height =
        prefilteredCubemapSize;

    prefilteredCubemapCreateInfo.format =
        VK_FORMAT_R16G16B16A16_SFLOAT;

    prefilteredCubemapCreateInfo.usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT;

    prefilteredCubemapCreateInfo.flags =
        VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;

    prefilteredCubemapCreateInfo.viewType =
        VK_IMAGE_VIEW_TYPE_CUBE;

    prefilteredCubemapCreateInfo.mipLevels =
        prefilteredMipLevels;

    prefilteredCubemapCreateInfo.arrayLayers =
        6;

    prefilteredCubemapCreateInfo.addressMode =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

    std::cout
        << "[IBL] About to create prefiltered cubemap."
        << std::endl;

    m_PrefilteredEnvironmentCubemap =
        std::make_unique<TextureImage>(
            *m_PhysicalDevice,
            *m_LogicalDevice,
            prefilteredCubemapCreateInfo
        );

    std::cout
        << "[IBL] Prefiltered environment cubemap created."
        << std::endl;

    std::cout
        << "[IBL] Prefiltered cubemap size: "
        << prefilteredCubemapSize
        << " x "
        << prefilteredCubemapSize
        << std::endl;

    std::cout
        << "[IBL] Prefiltered mip levels: "
        << prefilteredMipLevels
        << std::endl;

    // =========================================================
    // Create BRDF integration LUT texture
    // =========================================================

    constexpr uint32_t brdfLUTSize =
        512;

    EmptyTextureImageCreateInfo
        brdfLUTCreateInfo{};

    brdfLUTCreateInfo.width =
        brdfLUTSize;

    brdfLUTCreateInfo.height =
        brdfLUTSize;

    // RG contains the two split-sum BRDF integration terms.
    //
    // TextureImage currently supports arbitrary Vulkan formats,
    // but RGBA16F is used here for broad render-target support.
    // The fragment shader will only read the .rg channels.
    brdfLUTCreateInfo.format =
        VK_FORMAT_R16G16B16A16_SFLOAT;

    brdfLUTCreateInfo.usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT;

    brdfLUTCreateInfo.flags =
        0;

    brdfLUTCreateInfo.viewType =
        VK_IMAGE_VIEW_TYPE_2D;

    brdfLUTCreateInfo.mipLevels =
        1;

    brdfLUTCreateInfo.arrayLayers =
        1;

    brdfLUTCreateInfo.addressMode =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

    std::cout
        << "[IBL] About to create BRDF LUT texture."
        << std::endl;

    m_BRDFLUT =
        std::make_unique<TextureImage>(
            *m_PhysicalDevice,
            *m_LogicalDevice,
            brdfLUTCreateInfo
        );

    std::cout
        << "[IBL] BRDF LUT texture created."
        << std::endl;

    std::cout
        << "[IBL] BRDF LUT size: "
        << brdfLUTSize
        << " x "
        << brdfLUTSize
        << std::endl;

    std::cout
    << "[IBL] Creating BRDF LUT render pass..."
    << std::endl;

    m_BRDFLUTRenderPass =
        std::make_unique<BRDFLUTRenderPass>(
            *m_LogicalDevice,
            m_BRDFLUT->GetFormat()
        );

    std::cout
        << "[IBL] Creating BRDF LUT framebuffer..."
        << std::endl;

    m_BRDFLUTFramebuffer =
        std::make_unique<BRDFLUTFramebuffer>(
            *m_LogicalDevice,
            *m_BRDFLUTRenderPass,
            *m_BRDFLUT,
            brdfLUTSize,
            brdfLUTSize
        );

    std::cout
        << "[IBL] Creating BRDF LUT pipeline..."
        << std::endl;

    m_BRDFLUTPipeline =
        std::make_unique<BRDFLUTPipeline>(
            *m_LogicalDevice,
            *m_BRDFLUTRenderPass,
            brdfLUTSize
        );

    std::cout
        << "[IBL] BRDF LUT pipeline ready."
        << std::endl;

    std::cout
        << "[IBL] Creating environment render pass..."
        << std::endl;

    m_EnvironmentRenderPass =
        std::make_unique<EnvironmentRenderPass>(
            *m_LogicalDevice,
            m_EnvironmentCubemap->GetFormat()
        );

    std::cout
        << "[IBL] Creating irradiance render pass..."
        << std::endl;

    m_IrradianceRenderPass =
        std::make_unique<IrradianceRenderPass>(
            *m_LogicalDevice,
            m_IrradianceCubemap->GetFormat()
        );

    std::cout
        << "[IBL] Irradiance render pass ready."
        << std::endl;

    std::cout
        << "[IBL] Creating irradiance framebuffers..."
        << std::endl;

    m_IrradianceFramebuffer =
        std::make_unique<IrradianceFramebuffer>(
            *m_LogicalDevice,
            *m_IrradianceRenderPass,
            *m_IrradianceCubemap,
            irradianceCubemapSize,
            irradianceCubemapSize
        );

    std::cout
        << "[IBL] Irradiance framebuffers ready."
        << std::endl;

    std::cout
        << "[IBL] Creating irradiance pipeline..."
        << std::endl;

    m_IrradiancePipeline =
        std::make_unique<IrradiancePipeline>(
            *m_LogicalDevice,
            *m_IrradianceRenderPass,
            irradianceCubemapSize
        );

    std::cout
        << "[IBL] Irradiance pipeline ready."
        << std::endl;

    std::cout
        << "[IBL] Creating irradiance descriptor set..."
        << std::endl;

    m_IrradianceDescriptorManager =
        std::make_unique<IrradianceDescriptorManager>(
            *m_LogicalDevice,
            *m_IrradiancePipeline,
            *m_EnvironmentCubemap
        );

    std::cout
        << "[IBL] Irradiance descriptor set ready."
        << std::endl;

    std::cout
        << "[IBL] Creating prefilter framebuffers..."
        << std::endl;

    m_PrefilterFramebuffer =
        std::make_unique<PrefilterFramebuffer>(
            *m_LogicalDevice,
            *m_EnvironmentRenderPass,
            *m_PrefilteredEnvironmentCubemap,
            prefilteredCubemapSize,
            prefilteredCubemapSize,
            prefilteredMipLevels
        );

    std::cout
        << "[IBL] Prefilter framebuffers ready."
        << std::endl;

    std::cout
        << "[IBL] Creating prefilter pipeline..."
        << std::endl;

    m_PrefilterPipeline =
        std::make_unique<PrefilterPipeline>(
            *m_LogicalDevice,
            *m_EnvironmentRenderPass,
            prefilteredCubemapSize
        );

    std::cout
        << "[IBL] Prefilter pipeline ready."
        << std::endl;

    std::cout
        << "[IBL] Creating prefilter descriptor set..."
        << std::endl;

    m_PrefilterDescriptorManager =
        std::make_unique<PrefilterDescriptorManager>(
            *m_LogicalDevice,
            *m_PrefilterPipeline,
            *m_EnvironmentCubemap
        );

    std::cout
        << "[IBL] Prefilter descriptor set ready."
        << std::endl;

    std::cout
        << "[IBL] Creating environment framebuffers..."
        << std::endl;

    m_EnvironmentFramebuffer =
        std::make_unique<EnvironmentFramebuffer>(
            *m_LogicalDevice,
            *m_EnvironmentRenderPass,
            *m_EnvironmentCubemap,
            environmentCubemapSize,
            environmentCubemapSize
        );

    std::cout
        << "[IBL] Creating HDR-to-cubemap pipeline..."
        << std::endl;

    m_HDRToCubemapPipeline =
        std::make_unique<HDRToCubemapPipeline>(
            *m_LogicalDevice,
            *m_EnvironmentRenderPass,
            environmentCubemapSize
        );

    std::cout
        << "[IBL] Creating HDR-to-cubemap descriptor set..."
        << std::endl;

    m_HDRToCubemapDescriptorManager =
        std::make_unique<HDRToCubemapDescriptorManager>(
            *m_LogicalDevice,
            *m_HDRToCubemapPipeline,
            *m_HDRTextureImage
        );

    GenerateEnvironmentCubemap();
    GenerateIrradianceCubemap();
    GeneratePrefilteredEnvironmentCubemap();
    GenerateBRDFLUT();

    // =========================================================
    // Load Marry texture
    // =========================================================

    TextureData textureData = TextureLoader::LoadRGBA(
        "assets/models/mary/MC003_Kozakura_Mari.png"
    );

    m_TextureImage = std::make_unique<TextureImage>(
        *m_PhysicalDevice,
        *m_LogicalDevice,
        textureData
    );

    // =========================================================
    // Combined vertex buffer
    // =========================================================

    if(reflectionMotionScene){
        m_ReflectionMovingVertices=ReflectionMotionVertexCount(combinedMesh);
        if(!m_ReflectionMovingVertices)throw std::runtime_error("Missing reflection motion geometry");
        m_ReflectionBaseVertices=combinedMesh.vertices;m_ReflectionCurrentVertices=combinedMesh.vertices;
    }
    const VkDeviceSize vertexBufferSize =
        m_AnimationRig ? GpuSkinning::BufferBytes(combinedMesh.vertices.size()) : sizeof(Vertex) * combinedMesh.vertices.size();

    std::cout
        << "[Context] Creating vertex buffer..."
        << std::endl;

    const bool localSkinningOutput = m_AnimationRig && deviceLocalSkinningOutput;
    const auto hostMemory = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    m_VertexBuffer = std::make_unique<Buffer>(
        *m_PhysicalDevice, *m_LogicalDevice, vertexBufferSize,
        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
            (localSkinningOutput ? VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT : 0),
        localSkinningOutput ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT : hostMemory);
    const VkDeviceSize initialVertexBytes = sizeof(Vertex) * combinedMesh.vertices.size();
    if (localSkinningOutput) {
        Buffer staging(*m_PhysicalDevice, *m_LogicalDevice, initialVertexBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostMemory);
        staging.UploadData(combinedMesh.vertices.data(), initialVertexBytes);
        staging.CopyTo(*m_VertexBuffer, initialVertexBytes);
    } else {
        m_VertexBuffer->UploadData(combinedMesh.vertices.data(), initialVertexBytes);
    }
    if (m_AnimationRig) {
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(m_PhysicalDevice->GetHandle(), &memory);
        const auto& type = memory.memoryTypes[m_VertexBuffer->GetMemoryTypeIndex()];
        std::cout << "[Skinning Output Memory] policy=" << (localSkinningOutput ? "device" : "host")
            << " type=" << m_VertexBuffer->GetMemoryTypeIndex() << " heap=" << type.heapIndex
            << " flags=" << type.propertyFlags << " bytes=" << vertexBufferSize << '\n';
        m_Skinning = std::make_unique<GpuSkinning>(*m_PhysicalDevice, *m_LogicalDevice, *m_AnimationRig,
            combinedMesh, *m_VertexBuffer, verifyPrepass || verifySkinningOnly, characterPlacement, localSkinningOutput, deviceLocalSkinningInput, deviceLocalSkinningDelta);
    }
    if (m_Reflections) {
        uint32_t dynamicVertices = 0;
        if (m_AnimationRig)
            for (const auto& primitive : m_AnimationRig->primitives)
                dynamicVertices += uint32_t(primitive.vertices.size());
        if(reflectionMotionScene)dynamicVertices=m_ReflectionMovingVertices;
        m_Reflections->Build(combinedMesh, verifyRay, (m_Skinning || reflectionMotionScene) ? m_VertexBuffer.get() : nullptr, dynamicVertices, splitRayBlas, deviceLocalRayTriangles, m_Skinning ? m_Skinning->PreviousOffset() : 0);
    }
    std::cout
        << "[Context] Vertex buffer uploaded."
        << std::endl;

    // =========================================================
    // Combined index buffer
    // =========================================================

    const VkDeviceSize indexBufferSize =
        sizeof(uint32_t) *
        combinedMesh.indices.size();

    std::cout
        << "[Context] Creating index buffer..."
        << std::endl;

    m_IndexBuffer = std::make_unique<Buffer>(
        *m_PhysicalDevice,
        *m_LogicalDevice,
        indexBufferSize,
        VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
    );

    m_IndexBuffer->UploadData(
        combinedMesh.indices.data(),
        indexBufferSize
    );

    std::cout
        << "[Context] Index buffer uploaded."
        << std::endl;

    // =========================================================
    // Initial camera/MVP uniform data
    // =========================================================

    UniformBufferObject ubo{};

    ubo.model = glm::scale(
        glm::mat4(1.0f),
        glm::vec3(m_IsGltfScene ? 1.0f : 0.35f)
    );

    ubo.view = glm::lookAt(
        glm::vec3(0.0f, 0.8f, 3.5f),
        glm::vec3(0.0f, 0.8f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f)
    );

    const float aspect =
        m_Swapchain->GetExtent().width /
        static_cast<float>(
            m_Swapchain->GetExtent().height
            );

    ubo.proj = glm::perspective(
        glm::radians(45.0f),
        aspect,
        0.1f,
        m_StressCount ? 300.0f : 100.0f
    );

    ubo.proj[1][1] *= -1.0f;

    // =========================================================
    // Uniform buffer
    // =========================================================

    std::cout
        << "[Context] Creating uniform buffer..."
        << std::endl;

    m_UniformBuffer = std::make_unique<Buffer>(
        *m_PhysicalDevice,
        *m_LogicalDevice,
        sizeof(UniformBufferObject),
        VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
    );

    m_UniformBuffer->UploadData(
        &ubo,
        sizeof(ubo)
    );

    std::cout
        << "[Context] Uniform buffer uploaded."
        << std::endl;

    // =========================================================
    // Descriptor set
    // =========================================================

    std::cout
        << "[Context] Creating descriptor manager..."
        << std::endl;

    std::map<std::tuple<int,bool,bool>,const TextureImage*> imageCache;
    std::vector<std::array<const TextureImage*, 5>> materialTextures;
    for (const auto& material : combinedMesh.materials) {
        std::array<const TextureImage*, 5> bindings{};
        for (size_t slot = 0; slot < 5; ++slot) {
            if (material.textures[slot] >= 0) {
                auto key=std::make_tuple(material.textures[slot],slot==0||slot==4,material.mipmapped);
                if(auto found=imageCache.find(key);found!=imageCache.end()){bindings[slot]=found->second;continue;}
                auto texture = std::make_unique<TextureImage>(*m_PhysicalDevice, *m_LogicalDevice,
                    combinedMesh.images.at(material.textures[slot]), slot == 0 || slot == 4,material.mipmapped);
                bindings[slot] = texture.get();
                imageCache[key]=texture.get();
                m_MaterialImages.push_back(std::move(texture));
            } else bindings[slot] = m_TextureImage.get();
        }
        materialTextures.push_back(bindings);
    }
    const VkDeviceSize instanceBytes = combinedMesh.instances.size() * sizeof(InstanceData);
    VkPhysicalDeviceProperties instanceLimits{};
    vkGetPhysicalDeviceProperties(m_PhysicalDevice->GetHandle(), &instanceLimits);
    if (instanceBytes > instanceLimits.limits.maxStorageBufferRange)
        throw std::runtime_error("Instance data exceeds maxStorageBufferRange");
    m_InstanceBuffer = std::make_unique<Buffer>(*m_PhysicalDevice, *m_LogicalDevice,
        instanceBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    m_InstanceBuffer->UploadData(combinedMesh.instances.data(), instanceBytes);
    if (m_StressCount) m_FrustumDebug = std::make_unique<FrustumDebug>(*m_PhysicalDevice,*m_LogicalDevice,m_RenderPass->GetHandle(),m_Swapchain->GetExtent());
    if (occlusionScene) m_HiZ=std::make_unique<HiZ>(*m_PhysicalDevice,*m_LogicalDevice,m_Swapchain->GetExtent(),combinedMesh,m_VerifyCulling);
    if (combinedMesh.instances.size() > 1)
        m_GpuCulling = std::make_unique<GpuCulling>(*m_PhysicalDevice,*m_LogicalDevice,*m_InstanceBuffer,combinedMesh,m_VerifyCulling,m_HiZ.get(),
            VkDescriptorImageInfo{m_BRDFLUT->GetSampler(),m_BRDFLUT->GetImageView(),VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
    m_ScenePrepass=std::make_unique<ScenePrepass>(*m_PhysicalDevice,*m_LogicalDevice,m_RenderPass->GetHandle(),m_Swapchain->GetExtent(),*m_UniformBuffer,*m_InstanceBuffer,combinedMesh.subMeshes,verifyPrepass,halfAo,m_Skinning?m_VertexBuffer.get():nullptr,m_Skinning?m_Skinning->PreviousOffset():0,m_Skinning.get());
    m_ScenePrepass->SetReactiveMaterials(combinedMesh.materials);
    if(roughRayScene){
        m_RoughFilter=std::make_unique<RoughReflectionFilter>(*m_PhysicalDevice,*m_LogicalDevice,m_Swapchain->GetExtent(),
            m_DescriptorSetLayout->GetHandle(),m_Reflections->Layout(),m_ScenePrepass->NormalView(),
            m_ScenePrepass->DepthView(),m_ScenePrepass->Sampler(),verifyRay);
        m_RoughFilter->SetSkinnedHitMotion(bool(m_Skinning));
        m_Reflections->SetFilterImages(m_RoughFilter->RawView(),m_RoughFilter->PresentationView(),m_ScenePrepass->Sampler());
    }
    if (m_HiZ) m_HiZInspector=std::make_unique<HiZInspector>(*m_PhysicalDevice,*m_LogicalDevice,m_RenderPass->GetHandle(),m_Swapchain->GetExtent(),*m_HiZ,*m_GpuCulling,combinedMesh);
    if(m_GpuCulling) {
        const auto& layout=m_GpuCulling->Layout();
        for(size_t g=0;g<layout.batches.size();++g) {
            const auto& batch=layout.batches[g];
            std::cout << "[Culling Group] " << g << " " << layout.names[g] << " instances " << batch.instances.x << "+" << batch.instances.y
                << " visible base " << batch.instances.z << " commands " << batch.commands.x << "+" << batch.commands.y << std::endl;
        }
    }
    m_DescriptorManager =
    std::make_unique<DescriptorManager>(
        *m_LogicalDevice,
        *m_GraphicsPipeline,
        *m_UniformBuffer,
        *m_InstanceBuffer,
        m_GpuCulling ? m_GpuCulling->VisibleBuffer() : *m_InstanceBuffer,
        *m_TextureImage,
        *m_HDRTextureImage,

        // Original environment cubemap.
        *m_EnvironmentCubemap,

        *m_PrefilteredEnvironmentCubemap,
        *m_BRDFLUT,

        // Diffuse irradiance cubemap.
        *m_IrradianceCubemap,

        m_ShadowDepthImage->GetView(),
        m_ShadowSampler,
        materialTextures
    );

    std::cout
        << "[Context] Descriptor manager ready."
        << std::endl;

    // =========================================================
    // Command buffers
    // =========================================================

    std::cout
        << "[Context] Creating command manager..."
        << std::endl;

    if(m_AnimationRig){
        for(const auto& clip:m_AnimationRig->clips)m_AnimationControls.clips.push_back({clip.name,clip.end-clip.start});
        if(!legIkSide.empty()){
            m_AnimationControls.clips={{legIkSide=="control"?"ARROWS MOVE":legIkSide=="walk"?"WALK FORWARD":legIkSide=="both"?"MARCH IN PLACE":legIkSide=="left"?"LEG IK LEFT":"LEG IK RIGHT",legIkSide=="walk"?LegIK::WalkDuration:4.}};
            if(legIkSide=="walk")m_AnimationControls.loop=false;
            if(legIkSide=="control"){m_AnimationControls.clips={{"ARROWS MOVE",0.}};m_AnimationControls.visible=false;}
            m_LegIkOverlay=std::make_unique<FrustumDebug>(*m_PhysicalDevice,*m_LogicalDevice,m_RenderPass->GetHandle(),m_Swapchain->GetExtent(),uint32_t(48+2*m_AnimationRig->nodes.size()));
        }
        m_AnimationPanel=std::make_unique<AnimationPanel>(*m_PhysicalDevice,*m_LogicalDevice,m_RenderPass->GetHandle(),m_Swapchain->GetExtent());
    }
    m_CommandManager =
        std::make_unique<CommandManager>(
            *m_LogicalDevice,
            *m_PhysicalDevice,
            *m_Framebuffer,
            *m_RenderPass,
            *m_Swapchain,
            *m_GraphicsPipeline,
            *m_SkyboxPipeline,
            *m_ShadowRenderPass,
            *m_ShadowFramebuffer,
            *m_ShadowPipeline,
            *m_VertexBuffer,
            *m_IndexBuffer,
            *m_DescriptorManager,
            combinedMesh.subMeshes,
            combinedMesh.materials,
            m_GpuCulling.get(),m_HiZ.get(),m_FrustumDebug.get(),m_HiZInspector.get(),m_ScenePrepass.get(),m_DepthImage->GetHandle(),m_Skinning.get(),m_AnimationPanel.get(),m_Reflections.get(),m_RoughFilter.get(),m_LegIkOverlay.get()
        );

    std::cout
        << "[Context] Command manager ready."
        << std::endl;

    // =========================================================
    // Renderer
    // =========================================================

    std::cout
        << "[Context] Creating renderer..."
        << std::endl;

    m_Renderer = std::make_unique<Renderer>(
        *m_LogicalDevice,
        *m_Swapchain,
        *m_CommandManager
    );

    std::cout
        << "[Context] Renderer ready."
        << std::endl;
    SetupCameraControls();
    std::cout
        << "VulkanContext created successfully."
        << std::endl;
}

void VulkanContext::SetupCameraControls()
{
    GLFWwindow* glfwWindow = m_Window.GetHandle();

    glfwSetWindowUserPointer(
        glfwWindow,
        this
    );

    glfwSetMouseButtonCallback(
        glfwWindow,
        [](GLFWwindow* window, int button, int action, int mods)
        {
            auto* context =
                static_cast<VulkanContext*>(
                    glfwGetWindowUserPointer(window)
                    );

            if (context == nullptr || context->m_AoTimingActive)
            {
                return;
            }

            if(context->m_Workbench && context->m_Workbench->CapturesMouse()) { context->m_IsDragging=false; return; }

            if (button == GLFW_MOUSE_BUTTON_LEFT)
            {
                double x,y;glfwGetCursorPos(window,&x,&y);
                if(context->AnimationPointer(x,y,action)){context->m_IsDragging=false;return;}
                if (action == GLFW_PRESS)
                {
                    context->m_IsDragging = true;

                    glfwGetCursorPos(
                        window,
                        &context->m_LastMouseX,
                        &context->m_LastMouseY
                    );
                }
                else if (action == GLFW_RELEASE)
                {
                    context->m_IsDragging = false;
                }
            }
        }
    );

    glfwSetWindowFocusCallback(glfwWindow,[](GLFWwindow* window,int focused){
        if(!focused){auto* context=static_cast<VulkanContext*>(glfwGetWindowUserPointer(window));if(context){context->m_IsDragging=false;context->m_AnimationControls.scrubbing=false;context->m_PoseControls.dragging=-1;}}
    });

    glfwSetCursorPosCallback(
        glfwWindow,
        [](GLFWwindow* window, double mouseX, double mouseY)
        {
            auto* context =
                static_cast<VulkanContext*>(
                    glfwGetWindowUserPointer(window)
                    );

            if(context && context->m_Workbench && context->m_Workbench->CapturesMouse()) { context->m_IsDragging=false; return; }
            if(context && context->m_CharacterControl && context->m_PoseControls.dragging>=0){context->AnimationPointer(mouseX,mouseY,GLFW_REPEAT);return;}
            if(context && context->m_AnimationControls.scrubbing){context->AnimationPointer(mouseX,mouseY,GLFW_REPEAT);return;}
            if (context == nullptr || context->m_AoTimingActive ||
                !context->m_IsDragging)
            {
                return;
            }

            const double deltaX =
                mouseX - context->m_LastMouseX;

            const double deltaY =
                mouseY - context->m_LastMouseY;

            context->m_LastMouseX = mouseX;
            context->m_LastMouseY = mouseY;

            constexpr float rotationSpeed = 0.005f;

            context->m_CameraYaw +=
                static_cast<float>(deltaX) *
                rotationSpeed;

            context->m_CameraPitch -=
                static_cast<float>(deltaY) *
                rotationSpeed;

            context->m_CameraPitch =
                std::clamp(
                    context->m_CameraPitch,
                    -1.3f,
                    1.3f
                );
        }
    );

    glfwSetScrollCallback(
        glfwWindow,
        [](GLFWwindow* window, double xOffset, double yOffset)
        {
            auto* context =
                static_cast<VulkanContext*>(
                    glfwGetWindowUserPointer(window)
                    );

            if (context == nullptr || context->m_AoTimingActive)
            {
                return;
            }

            if(context->m_Workbench && context->m_Workbench->CapturesMouse()) return;
            if(context->m_CharacterControl){
                double x,y;glfwGetCursorPos(window,&x,&y);int w,h;glfwGetWindowSize(window,&w,&h);
                const float s=PoseControls::Scale(w,h);
                if(context->m_PoseControls.Contains(float((x-12)/s),float((y-12)/s)))return;
            }
            if(context->m_AnimationRig){double x,y;glfwGetCursorPos(window,&x,&y);int w,h;glfwGetWindowSize(window,&w,&h);float s=AnimationPanel::Scale(w,h);if(context->m_AnimationControls.Contains(float((x-12)/s),float((y-12)/s)))return;}
            context->m_CameraDistance -=
                static_cast<float>(yOffset) *
                0.25f;

            context->m_CameraDistance =
                std::clamp(
                    context->m_CameraDistance,
                    1.5f,
                    std::max(10.0f, context->m_DefaultCameraDistance * 2.0f)
                );
        }
    );
    glfwSetKeyCallback(
        glfwWindow,
        [](GLFWwindow* window,
            int key,
            int scancode,
            int action,
            int mods)
        {
            auto* context =
                static_cast<VulkanContext*>(
                    glfwGetWindowUserPointer(window)
                    );

            if (context == nullptr || context->m_AoTimingActive)
            {
                return;
            }

            if(context->m_Workbench && context->m_Workbench->CapturesKeyboard()) return;
            if(context->m_Workbench) {
                if(action==GLFW_PRESS) {
                    if(key==GLFW_KEY_R) context->ResetWorkbenchCamera();
                    if(key==GLFW_KEY_SPACE && context->Playback() && !context->m_WorkbenchState->roughPoseLocked)
                        context->Playback()->playing=!context->Playback()->playing;
                    if(key==GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window,GLFW_TRUE);
                }
                return;
            }
            if(context->m_CharacterControl){
                if(key==GLFW_KEY_LEFT || key==GLFW_KEY_RIGHT || key==GLFW_KEY_UP || key==GLFW_KEY_DOWN)return;
                if(action==GLFW_PRESS && key==GLFW_KEY_F8){context->m_PoseControls.visible=!context->m_PoseControls.visible;context->m_PoseControls.dragging=-1;return;}
                if(action==GLFW_PRESS && key==GLFW_KEY_F12){context->m_ControlDebug=!context->m_ControlDebug;return;}
                if(action==GLFW_PRESS && key==GLFW_KEY_HOME){context->m_CharacterControl->Reset();context->m_AnimationControls.discontinuity=true;return;}
            }
            if(context->m_AnimationRig && action==GLFW_PRESS){
                auto& c=context->m_AnimationControls;
                if(key==GLFW_KEY_F12){c.visible=!c.visible;c.scrubbing=false;return;}
                if(key==GLFW_KEY_ENTER){c.Activate(AnimationControls::Play);return;}
                if(key==GLFW_KEY_COMMA){c.Activate(AnimationControls::Previous);return;}
                if(key==GLFW_KEY_PERIOD){c.Activate(AnimationControls::Next);return;}
                if(key==GLFW_KEY_HOME){c.Activate(AnimationControls::Restart);return;}
                if(key==GLFW_KEY_LEFT || key==GLFW_KEY_RIGHT){c.Seek(c.time+(key==GLFW_KEY_LEFT?-1.:1.)/30.);return;}
                if(key==GLFW_KEY_MINUS){c.Activate(AnimationControls::Slower);return;}
                if(key==GLFW_KEY_EQUAL){c.Activate(AnimationControls::Faster);return;}
            }
            if (action == GLFW_PRESS) {
                if(context->m_ReflectionMovingVertices && key==GLFW_KEY_F5){context->SetReflectionHistoryBilinear(!context->m_RoughFilter->HistoryBilinear());return;}
                if(context->m_RoughFilter && (context->m_ReflectionMovingVertices || context->m_Skinning) && key==GLFW_KEY_Y){context->SetReflectionHitReprojection(!context->m_RoughFilter->HitReprojection());return;}
                if(context->m_LegIk && key==GLFW_KEY_Y){context->SetLegIkEnabled(!context->m_LegIkEnabled);return;}
                if(context->m_RoughFilter && key==GLFW_KEY_Q){if(context->m_WorkbenchState)context->SetReflectionReprojection(true);context->SetReflectionTemporal(!context->m_RoughFilter->TemporalEnabled());return;}
                if(context->m_RoughFilter && key==GLFW_KEY_N){context->SetReflectionHitGuidance(!context->m_RoughFilter->HitGuidance());return;}
                if(context->m_RoughFilter && key==GLFW_KEY_B){context->SetReflectionDenoise(!context->m_Reflections->Filtered());return;}
                if(context->m_Reflections && key==GLFW_KEY_F11){context->SetRayReflections(!context->m_Reflections->Enabled(),context->m_Reflections->Debug());return;}
                if(context->m_Reflections && key==GLFW_KEY_F9){context->m_Reflections->SetStylized(!context->m_Reflections->Stylized());std::cout<<"[Mirror Style] "<<(context->m_Reflections->Stylized()?"per-mirror":"PBR")<<'\n';return;}
                if(context->m_Reflections && key==GLFW_KEY_F10){context->m_Reflections->SetDebug((context->m_Reflections->Debug()+1)%3);return;}
                if(key==GLFW_KEY_G && context->m_ScenePrepass){context->SetAoHistoryView((context->m_ScenePrepass->TemporalDebug()+1)%3);context->ConfigurePrepass(6,context->m_ScenePrepass->DepthRange());}
                if(key==GLFW_KEY_J && context->m_ScenePrepass) context->SetVaryingAoSampling(!context->m_ScenePrepass->VaryingSampling());
                if(key==GLFW_KEY_T && context->m_ScenePrepass) context->SetTemporalAo(!context->m_ScenePrepass->TemporalEnabled());
                if(key==GLFW_KEY_F1) context->SetHalfAo(!context->HalfAo());
                if(key==GLFW_KEY_F2 && context->m_ScenePrepass) {
                    const auto ao=context->m_ScenePrepass->AoSettings();
                    context->ConfigureAo(ao.x,ao.y,int(ao.z),!context->m_ScenePrepass->PlaneAwareBlur());
                }
                if(key==GLFW_KEY_F3 && context->m_ScenePrepass) context->ConfigurePrepass(context->m_ScenePrepass->Mode()==7?0:7,context->m_ScenePrepass->DepthRange());
                if(key==GLFW_KEY_F4 && context->m_ScenePrepass) context->ConfigurePrepass(context->m_ScenePrepass->Mode()==3?5:context->m_ScenePrepass->Mode()==8?0:context->m_ScenePrepass->Mode()+1,context->m_ScenePrepass->DepthRange());
                if (context->m_HiZInspector) {
                    auto& inspector=*context->m_HiZInspector;
                    if(key==GLFW_KEY_F10) {
                        inspector.SetEnabled(!inspector.Enabled());
                        context->m_CommandManager->SetInspectorEnabled(inspector.Enabled());
                        std::cout << "[HiZ Inspector] " << (inspector.Enabled()?"ON: PgUp/PgDn mip, Tab instance, F11 group":"OFF") << std::endl;
                    }
                    if(inspector.Enabled()) {
                        if(key==GLFW_KEY_PAGE_DOWN) inspector.StepMip(1);
                        if(key==GLFW_KEY_PAGE_UP) inspector.StepMip(-1);
                        if(key==GLFW_KEY_TAB) inspector.StepSelection((mods&GLFW_MOD_SHIFT)?-1:1);
                        if(key==GLFW_KEY_F11) inspector.StepGroup((mods&GLFW_MOD_SHIFT)?-1:1);
                    }
                }
                if (key == GLFW_KEY_F9 && context->m_FrustumDebug) {
                    context->m_CullingFrozen = !context->m_CullingFrozen;
                    context->m_FrozenCameraValid = false;
                    std::cout << "[Observer] " << (context->m_CullingFrozen ? "FROZEN: orbit to inspect, C / F8 toggle rejection" : "LIVE: culling follows camera") << std::endl;
                }
                if (key == GLFW_KEY_F8 && context->m_HiZ) {
                    context->m_OcclusionEnabled=!context->m_OcclusionEnabled;
                    std::cout << "[Hi-Z] " << (context->m_OcclusionEnabled ? "ON" : "OFF") << std::endl;
                }
                if (key == GLFW_KEY_C) {
                    context->m_CullingEnabled = !context->m_CullingEnabled;
                    std::cout << "[GPU Culling] " << (context->m_CullingEnabled ? "ON" : "OFF") << std::endl;
                }
                if (key == GLFW_KEY_V) {
                    context->m_MaterialView = (context->m_MaterialView + 1) % 6;
                    std::cout << "[Material View] " << MaterialViewName(context->m_MaterialView) << std::endl;
                } else if (key == GLFW_KEY_E) {
                    context->m_EnableEnvironmentLighting = !context->m_EnableEnvironmentLighting;
                    std::cout << "[IBL] " << (context->m_EnableEnvironmentLighting ? "ON" : "OFF") << std::endl;
                } else if (key == GLFW_KEY_F7) {
                    context->m_LightingView = (context->m_LightingView + 1) % 4;
                    std::cout << "[Lighting View] " << LightingViewName(context->m_LightingView) << std::endl;
                }
            }
            if ((action == GLFW_PRESS || action == GLFW_REPEAT) &&
                (key == GLFW_KEY_LEFT_BRACKET || key == GLFW_KEY_RIGHT_BRACKET)) {
                context->m_EnvironmentRotation += glm::radians(key == GLFW_KEY_LEFT_BRACKET ? -15.0f : 15.0f);
                context->m_EnvironmentRotation = std::remainder(context->m_EnvironmentRotation, 6.28318530718f);
                std::cout << "[Environment] Rotation: " << glm::degrees(context->m_EnvironmentRotation) << " degrees" << std::endl;
            }
            if (key == GLFW_KEY_H &&
                action == GLFW_PRESS)
            {
                context->ToggleSkybox();
            }

            if (key == GLFW_KEY_F5 &&
                action == GLFW_PRESS)
            {
                context->m_Exposure -= 0.1f;

                context->m_Exposure =
                    std::clamp(
                        context->m_Exposure,
                        0.1f,
                        5.0f
                    );

                std::cout
                    << "[HDR] Exposure: "
                    << context->m_Exposure
                    << std::endl;
            }

            if (key == GLFW_KEY_F6 &&
                action == GLFW_PRESS)
            {
                context->m_Exposure += 0.1f;

                context->m_Exposure =
                    std::clamp(
                        context->m_Exposure,
                        0.1f,
                        5.0f
                    );

                std::cout
                    << "[HDR] Exposure: "
                    << context->m_Exposure
                    << std::endl;
            }

            if (action != GLFW_PRESS &&
                action != GLFW_REPEAT)
            {
                return;
            }

            constexpr float moveStep = 0.15f;

            if (context->m_ManualPointLightControl)
            {
                if (key == GLFW_KEY_J)
                {
                    context->m_ManualPointLightPosition.x -= moveStep;
                }
                else if (key == GLFW_KEY_L)
                {
                    context->m_ManualPointLightPosition.x += moveStep;
                }
                else if (key == GLFW_KEY_I)
                {
                    context->m_ManualPointLightPosition.z -= moveStep;
                }
                else if (key == GLFW_KEY_K)
                {
                    context->m_ManualPointLightPosition.z += moveStep;
                }
                else if (key == GLFW_KEY_U)
                {
                    context->m_ManualPointLightPosition.y += moveStep;
                }
                else if (key == GLFW_KEY_O)
                {
                    context->m_ManualPointLightPosition.y -= moveStep;
                }
            }

            if (key == GLFW_KEY_1)
            {
                context->m_ShadowMode = 1;

                std::cout
                    << "[Shadow] Mode: Hard Shadow"
                    << std::endl;
            }
            else if (key == GLFW_KEY_2)
            {
                context->m_ShadowMode = 2;

                std::cout
                    << "[Shadow] Mode: PCF"
                    << std::endl;
            }
            else if (key == GLFW_KEY_3)
            {
                context->m_ShadowMode = 3;

                std::cout
                    << "[Shadow] Mode: PCSS"
                    << std::endl;
            }
            else if (key == GLFW_KEY_4)
            {
                context->m_ShadowMode = 4;

                std::cout
                    << "[Shadow] Mode: Shadow Map Debug"
                    << std::endl;
            }

            else if (key == GLFW_KEY_R)
            {
                context->ResetMotionHistory();
                context->m_CameraYaw = 0.0f;
                context->m_CameraPitch = 0.15f;
                context->m_CameraDistance = context->m_DefaultCameraDistance;

                std::cout
                    << "[Camera] Reset"
                    << std::endl;
            }
            else if (key == GLFW_KEY_ESCAPE)
            {
                glfwSetWindowShouldClose(
                    window,
                    GLFW_TRUE
                );
            }
            else if (key == GLFW_KEY_P)
            {
                context->m_PointLightEnabled =
                    !context->m_PointLightEnabled;

                std::cout
                    << "[Point Light] "
                    << (
                        context->m_PointLightEnabled
                        ? "Enabled"
                        : "Disabled"
                        )
                    << std::endl;
            }
            else if (key == GLFW_KEY_SPACE)
            {
                context->m_PointLightAnimationEnabled =
                    !context->m_PointLightAnimationEnabled;

                std::cout
                    << "[Point Light Animation] "
                    << (
                        context->m_PointLightAnimationEnabled
                        ? "Running"
                        : "Paused"
                        )
                    << std::endl;
            }
            else if (key == GLFW_KEY_M)
            {
                context->m_ManualPointLightControl =
                    !context->m_ManualPointLightControl;

                std::cout
                    << "[Point Light] Control Mode: "
                    << (
                        context->m_ManualPointLightControl
                        ? "Manual"
                        : "Orbit"
                        )
                    << std::endl;
            }
            else if (
                key == GLFW_KEY_B &&
                action == GLFW_PRESS
                )
            {
                std::cout
                    << "[Input] B pressed."
                    << std::endl;

                if (context->m_Renderer != nullptr)
                {
                    context->m_Renderer->StartBenchmark(
                        context->m_ShadowMode
                    );
                }
            }
        }
    );
}

void VulkanContext::UpdateWindowTitle(double deltaTime)
{
    m_FrameTimeAccumulator += deltaTime;
    m_FrameCount++;

    const double currentTime = glfwGetTime();

    if (currentTime - m_LastTitleUpdateTime < 0.5)
    {
        return;
    }

    const double averageFrameTime =
        m_FrameTimeAccumulator /
        static_cast<double>(m_FrameCount);

    const double fps =
        averageFrameTime > 0.0
        ? 1.0 / averageFrameTime
        : 0.0;

    const double frameTimeMs =
        averageFrameTime * 1000.0;

    const char* shadowModeName = "Unknown";

    switch (m_ShadowMode)
    {
    case 0:
        shadowModeName = "Shadows Off";
        break;
    case 1:
        shadowModeName = "Hard Shadow";
        break;

    case 2:
        shadowModeName = "PCF";
        break;

    case 3:
        shadowModeName = "PCSS";
        break;

    case 4:
        shadowModeName = "Shadow Map Debug";
        break;
    }

    const char* pointLightMode =
        m_ManualPointLightControl
        ? "Manual Light"
        : "Orbit Light";

    std::ostringstream title;

    title << "Vulkan Rendering Lab";
    if(m_Skinning && m_RoughFilter)title<<" | Skinned hit history "<<(m_RoughFilter->HitReprojection()?"ON":"OFF")<<" [Y]";
    if(m_ReflectionMovingVertices)title<<" | Rigid hit motion "<<(m_RoughFilter->HitReprojection()?"ON":"OFF")<<" [Y] | History "<<(m_RoughFilter->HistoryBilinear()?"bilinear":"nearest")<<" [F5] | Sampling "<<(m_RoughFilter->Adaptive()?"adaptive mean budget":"fixed");

    if(m_Reflections)
        title << " | RQ " << (m_Reflections->Enabled()?"ON":"OFF")
              << " [F11] view=" << m_Reflections->Debug();
    else
        title << " | Raster";
    if(m_CharacterControl)title<<" | ARROWS MOVE | Enter pause | Home reset | F8 posture | F12 bones";
    if(m_LegIk && !m_CharacterControl){
        title<<" | IK "<<m_LegIk->Side()<<" "<<(m_LegIkEnabled?"ON":"OFF")<<" "<<(m_LegIk->Stance()?"STANCE":"SWING");
        if(m_LegIk->LegCount()==2)title<<" R:"<<(m_LegIk->Leg(1).Stance()?"STANCE":"SWING");
        title<<" [Y] error="<<m_LegIk->Error();
    }
    if(m_RoughFilter)title<<" | Accum "<<(m_RoughFilter->TemporalEnabled()?"ON":"OFF")<<" H="<<m_RoughFilter->HistoryFrames()<<" [Q] | Spatial "<<(m_Reflections->Filtered()?"ON":"OFF")<<" [B] Hit "<<(m_RoughFilter->HitGuidance()?"ON":"OFF")<<" [N] "<<m_RoughFilter->Samples()<<" spp";
    title
        << " | "
        << shadowModeName
        << " | "
        << pointLightMode
        << " | "
        << std::fixed
        << std::setprecision(1)
        << fps
        << " FPS"
        << " | "
        << std::setprecision(2)
        << frameTimeMs
        << " ms | " << MaterialViewName(m_MaterialView)
        << " | " << LightingViewName(m_LightingView)
        << " | IBL " << (m_EnableEnvironmentLighting ? "ON" : "OFF");

    if(m_AnimationRig)title<<" | Animation "<<m_AnimationControls.clips.at(m_AnimationControls.clip).name<<" "<<(m_AnimationControls.playing?"PLAY":"PAUSE")<<" "<<m_AnimationControls.time<<"s "<<m_AnimationControls.speed<<"x [Enter/F12]";
    if (m_GpuCulling) title << " | Cull " << (m_CullingEnabled ? "ON " : "OFF ")
        << m_GpuCulling->VisibleCount() << "/" << m_GpuCulling->TotalCount();
    if(m_ScenePrepass && m_ScenePrepass->Enabled()) title << " | Prepass " << m_ScenePrepass->Mode() << " [F4]";
    if(m_ScenePrepass && m_ScenePrepass->AoEnabled()) title << " | AO blur " << (m_ScenePrepass->PlaneAwareBlur()?"PLANE":"DEPTH") << " [F2]" << (m_HalfAo?" HALF":" FULL") << " [F1]" << " | Temporal " << (m_ScenePrepass->TemporalEnabled()?"ON":"OFF") << " [T]" << " | Sampling " << (m_ScenePrepass->VaryingSampling()?"VARYING":"FIXED") << " [J]" << " | History view " << m_ScenePrepass->TemporalDebug() << " [G]" << " | Response " << (m_ScenePrepass->AdaptiveAo()?"ADAPTIVE":"FIXED");
    if(m_GpuCulling && m_GpuCulling->Layout().batches.size()>1) {
        const auto& layout=m_GpuCulling->Layout();const auto& counts=m_GpuCulling->BatchStatistics();
        for(size_t g=0;g<counts.size();++g) title << " | " << layout.names[g] << ' ' << counts[g].visible << '/' << layout.batches[g].instances.y;
    }
    if (m_FrustumDebug) title << " | Camera " << (m_CullingFrozen ? "FROZEN [F9]" : "LIVE [F9]");
    if (m_HiZ) title << " | HiZ " << (m_OcclusionEnabled ? "ON" : "OFF") << " hidden " << m_GpuCulling->OccludedCount();
    if (m_HiZInspector && m_HiZInspector->Enabled()) {
        title.str(""); title.clear();
        title << "HiZ Inspector | " << m_HiZInspector->Status() << " | " << (m_CullingFrozen?"FROZEN":"LIVE");
        std::cout << "[HiZ Inspector] " << m_HiZInspector->Status() << std::endl;
    }
    if(m_Reflections)title<<" | Ray reflections "<<(m_Reflections->Enabled()?"ON":"OFF")<<" [F11] view="<<m_Reflections->Debug()<<" [F10]";
    glfwSetWindowTitle(
        m_Window.GetHandle(),
        title.str().c_str()
    );

    m_LastTitleUpdateTime = currentTime;
    m_FrameTimeAccumulator = 0.0;
    m_FrameCount = 0;
}

void VulkanContext::GenerateEnvironmentCubemap()
{

    constexpr uint32_t cubemapFaceCount =
        6;

    constexpr uint32_t cubemapSize =
        512;

    const std::array<glm::vec3, cubemapFaceCount>
        faceDirections =
    {
        glm::vec3( 1.0f,  0.0f,  0.0f),
        glm::vec3(-1.0f,  0.0f,  0.0f),
        glm::vec3( 0.0f,  1.0f,  0.0f),
        glm::vec3( 0.0f, -1.0f,  0.0f),
        glm::vec3( 0.0f,  0.0f,  1.0f),
        glm::vec3( 0.0f,  0.0f, -1.0f)
    };

    const std::array<glm::vec3, cubemapFaceCount>
        faceUpDirections =
    {
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f,  0.0f,  1.0f),
        glm::vec3(0.0f,  0.0f, -1.0f),
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f, -1.0f,  0.0f)
    };

    glm::mat4 captureProjection =
        glm::perspective(
            glm::radians(90.0f),
            1.0f,
            0.1f,
            10.0f
        );

    // Cube face up vectors already encode Vulkan's cube lookup orientation.
    // A screen-rendering Y flip would mirror each face independently.

    const glm::vec3 capturePosition =
        glm::vec3(0.0f);
    if (!m_PhysicalDevice ||
        !m_LogicalDevice ||
        !m_EnvironmentRenderPass ||
        !m_EnvironmentFramebuffer ||
        !m_HDRToCubemapPipeline ||
        !m_HDRToCubemapDescriptorManager ||
        !m_EnvironmentCubemap)
    {
        throw std::runtime_error(
            "Cannot generate environment cubemap because an IBL resource is missing."
        );
    }

    std::cout
        << "[IBL] Testing environment cubemap render pass clear..."
        << std::endl;

    /*constexpr uint32_t cubemapFaceCount =
        6;

    constexpr uint32_t cubemapSize =
        512;*/

    QueueFamilyIndices queueFamilyIndices =
        m_PhysicalDevice->FindQueueFamilies();

    if (!queueFamilyIndices.graphicsFamily.has_value())
    {
        throw std::runtime_error(
            "Cannot generate environment cubemap without a graphics queue family."
        );
    }

    VkCommandPoolCreateInfo commandPoolInfo{};

    commandPoolInfo.sType =
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;

    commandPoolInfo.queueFamilyIndex =
        queueFamilyIndices.graphicsFamily.value();

    commandPoolInfo.flags =
        VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;

    VkCommandPool commandPool =
        VK_NULL_HANDLE;

    if (vkCreateCommandPool(
        m_LogicalDevice->GetHandle(),
        &commandPoolInfo,
        nullptr,
        &commandPool
    ) != VK_SUCCESS)
    {
        throw std::runtime_error(
            "Failed to create environment cubemap command pool."
        );
    }

    VkCommandBuffer commandBuffer =
        VK_NULL_HANDLE;

    try
    {
        VkCommandBufferAllocateInfo allocationInfo{};

        allocationInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;

        allocationInfo.commandPool =
            commandPool;

        allocationInfo.level =
            VK_COMMAND_BUFFER_LEVEL_PRIMARY;

        allocationInfo.commandBufferCount =
            1;

        if (vkAllocateCommandBuffers(
            m_LogicalDevice->GetHandle(),
            &allocationInfo,
            &commandBuffer
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to allocate environment cubemap command buffer."
            );
        }

        VkCommandBufferBeginInfo beginInfo{};

        beginInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

        beginInfo.flags =
            VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

        if (vkBeginCommandBuffer(
            commandBuffer,
            &beginInfo
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to begin environment cubemap command buffer."
            );
        }

        /*
         * RenderPass diagnostic test:
         *
         * Each framebuffer points to one cubemap face.
         * Beginning the render pass clears that face to solid red.
         * No graphics pipeline or draw command is used.
         */
for (uint32_t faceIndex = 0;
    faceIndex < cubemapFaceCount;
    ++faceIndex)
{
    const glm::mat4 captureView =
        glm::lookAt(
            capturePosition,
            capturePosition +
                faceDirections[faceIndex],
            faceUpDirections[faceIndex]
        );

    const glm::mat4 viewProjection =
        captureProjection *
        captureView;

    /*
     * Clear to black.
     *
     * If the draw call works, the fixed-blue fragment shader
     * should overwrite the black framebuffer.
     */
    VkClearValue clearValue{};

    clearValue.color.float32[0] =
        0.0f;

    clearValue.color.float32[1] =
        0.0f;

    clearValue.color.float32[2] =
        0.0f;

    clearValue.color.float32[3] =
        1.0f;

    VkRenderPassBeginInfo renderPassBegin{};

    renderPassBegin.sType =
        VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;

    renderPassBegin.renderPass =
        m_EnvironmentRenderPass->GetHandle();

    renderPassBegin.framebuffer =
        m_EnvironmentFramebuffer->GetHandle(
            faceIndex
        );

    renderPassBegin.renderArea.offset =
    {
        0,
        0
    };

    renderPassBegin.renderArea.extent =
    {
        cubemapSize,
        cubemapSize
    };

    renderPassBegin.clearValueCount =
        1;

    renderPassBegin.pClearValues =
        &clearValue;

    vkCmdBeginRenderPass(
        commandBuffer,
        &renderPassBegin,
        VK_SUBPASS_CONTENTS_INLINE
    );

    /*
     * Bind the HDR-to-cubemap graphics pipeline.
     */
    vkCmdBindPipeline(
        commandBuffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        m_HDRToCubemapPipeline->GetPipeline()
    );

    const VkDescriptorSet descriptorSet =
        m_HDRToCubemapDescriptorManager
            ->GetDescriptorSet();

    vkCmdBindDescriptorSets(
        commandBuffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        m_HDRToCubemapPipeline->GetLayout(),
        0,
        1,
        &descriptorSet,
        0,
        nullptr
    );

    /*
     * Send this cubemap face's view-projection matrix
     * to the vertex shader.
     */
    vkCmdPushConstants(
        commandBuffer,
        m_HDRToCubemapPipeline->GetLayout(),
        VK_SHADER_STAGE_VERTEX_BIT,
        0,
        sizeof(glm::mat4),
        &viewProjection
    );

    /*
     * The cube vertices are generated with gl_VertexIndex,
     * so no vertex buffer is bound.
     */
    vkCmdDraw(
        commandBuffer,
        36,
        1,
        0,
        0
    );

    vkCmdEndRenderPass(
        commandBuffer
    );
}

        if (vkEndCommandBuffer(
            commandBuffer
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to finish environment cubemap command buffer."
            );
        }

        VkSubmitInfo submitInfo{};

        submitInfo.sType =
            VK_STRUCTURE_TYPE_SUBMIT_INFO;

        submitInfo.commandBufferCount =
            1;

        submitInfo.pCommandBuffers =
            &commandBuffer;

        if (vkQueueSubmit(
            m_LogicalDevice->GetGraphicsQueue(),
            1,
            &submitInfo,
            VK_NULL_HANDLE
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to submit environment cubemap commands."
            );
        }

        if (vkQueueWaitIdle(
            m_LogicalDevice->GetGraphicsQueue()
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed while waiting for environment cubemap test."
            );
        }

        std::cout
            << "[IBL] Environment cubemap render pass clear completed."
            << std::endl;
    }
    catch (...)
    {
        if (commandBuffer != VK_NULL_HANDLE)
        {
            vkFreeCommandBuffers(
                m_LogicalDevice->GetHandle(),
                commandPool,
                1,
                &commandBuffer
            );
        }

        vkDestroyCommandPool(
            m_LogicalDevice->GetHandle(),
            commandPool,
            nullptr
        );

        throw;
    }

    vkFreeCommandBuffers(
        m_LogicalDevice->GetHandle(),
        commandPool,
        1,
        &commandBuffer
    );

    vkDestroyCommandPool(
        m_LogicalDevice->GetHandle(),
        commandPool,
        nullptr
    );
}

void VulkanContext::GeneratePrefilteredEnvironmentCubemap()
{
    constexpr uint32_t cubemapFaceCount =
        6;

    constexpr uint32_t baseCubemapSize =
        128;

    constexpr uint32_t mipLevelCount =
        8;

    if (!m_PhysicalDevice ||
        !m_LogicalDevice ||
        !m_EnvironmentRenderPass ||
        !m_PrefilterFramebuffer ||
        !m_PrefilterPipeline ||
        !m_PrefilterDescriptorManager ||
        !m_EnvironmentCubemap ||
        !m_PrefilteredEnvironmentCubemap)
    {
        throw std::runtime_error(
            "Cannot generate prefiltered environment cubemap because an IBL resource is missing."
        );
    }

    std::cout
        << "[IBL] Generating prefiltered environment cubemap..."
        << std::endl;

    // =========================================================
    // Cubemap capture directions
    // =========================================================

    const std::array<glm::vec3, cubemapFaceCount>
        faceDirections =
    {
        glm::vec3( 1.0f,  0.0f,  0.0f),
        glm::vec3(-1.0f,  0.0f,  0.0f),
        glm::vec3( 0.0f,  1.0f,  0.0f),
        glm::vec3( 0.0f, -1.0f,  0.0f),
        glm::vec3( 0.0f,  0.0f,  1.0f),
        glm::vec3( 0.0f,  0.0f, -1.0f)
    };

    const std::array<glm::vec3, cubemapFaceCount>
        faceUpDirections =
    {
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f,  0.0f,  1.0f),
        glm::vec3(0.0f,  0.0f, -1.0f),
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f, -1.0f,  0.0f)
    };

    glm::mat4 captureProjection =
        glm::perspective(
            glm::radians(90.0f),
            1.0f,
            0.1f,
            10.0f
        );

    // Cube face up vectors already encode Vulkan's cube lookup orientation.
    // A screen-rendering Y flip would mirror each face independently.

    const glm::vec3 capturePosition =
        glm::vec3(0.0f);

    // =========================================================
    // Create one-time command pool
    // =========================================================

    QueueFamilyIndices queueFamilyIndices =
        m_PhysicalDevice->FindQueueFamilies();

    if (!queueFamilyIndices.graphicsFamily.has_value())
    {
        throw std::runtime_error(
            "Cannot generate prefiltered cubemap without a graphics queue family."
        );
    }

    VkCommandPoolCreateInfo commandPoolInfo{};

    commandPoolInfo.sType =
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;

    commandPoolInfo.queueFamilyIndex =
        queueFamilyIndices.graphicsFamily.value();

    commandPoolInfo.flags =
        VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;

    VkCommandPool commandPool =
        VK_NULL_HANDLE;

    if (vkCreateCommandPool(
        m_LogicalDevice->GetHandle(),
        &commandPoolInfo,
        nullptr,
        &commandPool
    ) != VK_SUCCESS)
    {
        throw std::runtime_error(
            "Failed to create prefilter command pool."
        );
    }

    VkCommandBuffer commandBuffer =
        VK_NULL_HANDLE;

    try
    {
        // =====================================================
        // Allocate command buffer
        // =====================================================

        VkCommandBufferAllocateInfo allocationInfo{};

        allocationInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;

        allocationInfo.commandPool =
            commandPool;

        allocationInfo.level =
            VK_COMMAND_BUFFER_LEVEL_PRIMARY;

        allocationInfo.commandBufferCount =
            1;

        if (vkAllocateCommandBuffers(
            m_LogicalDevice->GetHandle(),
            &allocationInfo,
            &commandBuffer
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to allocate prefilter command buffer."
            );
        }

        VkCommandBufferBeginInfo beginInfo{};

        beginInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

        beginInfo.flags =
            VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

        if (vkBeginCommandBuffer(
            commandBuffer,
            &beginInfo
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to begin prefilter command buffer."
            );
        }

        // =====================================================
        // Bind pipeline and source cubemap descriptor
        // =====================================================

        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            m_PrefilterPipeline->GetPipeline()
        );

        const VkDescriptorSet descriptorSet =
            m_PrefilterDescriptorManager
                ->GetDescriptorSet();

        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            m_PrefilterPipeline->GetLayout(),
            0,
            1,
            &descriptorSet,
            0,
            nullptr
        );

        // =====================================================
        // Render every mip and every face
        // =====================================================

        for (uint32_t mipLevel = 0;
            mipLevel < mipLevelCount;
            ++mipLevel)
        {
            const uint32_t mipSize =
                std::max(
                    1u,
                    baseCubemapSize >>
                    mipLevel
                );

            const float roughness =
                static_cast<float>(mipLevel) /
                static_cast<float>(
                    mipLevelCount - 1
                );

            VkViewport viewport{};

            viewport.x =
                0.0f;

            viewport.y =
                0.0f;

            viewport.width =
                static_cast<float>(mipSize);

            viewport.height =
                static_cast<float>(mipSize);

            viewport.minDepth =
                0.0f;

            viewport.maxDepth =
                1.0f;

            VkRect2D scissor{};

            scissor.offset =
            {
                0,
                0
            };

            scissor.extent =
            {
                mipSize,
                mipSize
            };

            vkCmdSetViewport(
                commandBuffer,
                0,
                1,
                &viewport
            );

            vkCmdSetScissor(
                commandBuffer,
                0,
                1,
                &scissor
            );

            for (uint32_t faceIndex = 0;
                faceIndex < cubemapFaceCount;
                ++faceIndex)
            {
                const glm::mat4 captureView =
                    glm::lookAt(
                        capturePosition,
                        capturePosition +
                            faceDirections[faceIndex],
                        faceUpDirections[faceIndex]
                    );

                PrefilterPushConstants pushConstants{};

                pushConstants.viewProjection =
                    captureProjection *
                    captureView;

                pushConstants.parameters =
                    glm::vec4(
                        roughness,
                        0.0f,
                        0.0f,
                        0.0f
                    );

                VkClearValue clearValue{};

                clearValue.color.float32[0] =
                    0.0f;

                clearValue.color.float32[1] =
                    0.0f;

                clearValue.color.float32[2] =
                    0.0f;

                clearValue.color.float32[3] =
                    1.0f;

                VkRenderPassBeginInfo renderPassBegin{};

                renderPassBegin.sType =
                    VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;

                renderPassBegin.renderPass =
                    m_EnvironmentRenderPass
                        ->GetHandle();

                renderPassBegin.framebuffer =
                    m_PrefilterFramebuffer
                        ->GetHandle(
                            faceIndex,
                            mipLevel
                        );

                renderPassBegin.renderArea.offset =
                {
                    0,
                    0
                };

                renderPassBegin.renderArea.extent =
                {
                    mipSize,
                    mipSize
                };

                renderPassBegin.clearValueCount =
                    1;

                renderPassBegin.pClearValues =
                    &clearValue;

                vkCmdBeginRenderPass(
                    commandBuffer,
                    &renderPassBegin,
                    VK_SUBPASS_CONTENTS_INLINE
                );

                vkCmdPushConstants(
                    commandBuffer,
                    m_PrefilterPipeline->GetLayout(),
                    VK_SHADER_STAGE_VERTEX_BIT |
                    VK_SHADER_STAGE_FRAGMENT_BIT,
                    0,
                    sizeof(PrefilterPushConstants),
                    &pushConstants
                );

                vkCmdDraw(
                    commandBuffer,
                    36,
                    1,
                    0,
                    0
                );

                vkCmdEndRenderPass(
                    commandBuffer
                );
            }

            std::cout
                << "[IBL] Prefilter mip "
                << mipLevel
                << " generated. Size: "
                << mipSize
                << " x "
                << mipSize
                << ", roughness: "
                << roughness
                << std::endl;
        }

        if (vkEndCommandBuffer(
            commandBuffer
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to finish prefilter command buffer."
            );
        }

        // =====================================================
        // Submit and wait
        // =====================================================

        VkSubmitInfo submitInfo{};

        submitInfo.sType =
            VK_STRUCTURE_TYPE_SUBMIT_INFO;

        submitInfo.commandBufferCount =
            1;

        submitInfo.pCommandBuffers =
            &commandBuffer;

        if (vkQueueSubmit(
            m_LogicalDevice->GetGraphicsQueue(),
            1,
            &submitInfo,
            VK_NULL_HANDLE
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to submit prefilter commands."
            );
        }

        if (vkQueueWaitIdle(
            m_LogicalDevice->GetGraphicsQueue()
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed while waiting for prefilter generation."
            );
        }

        std::cout
            << "[IBL] Prefiltered environment cubemap generated successfully."
            << std::endl;
    }
    catch (...)
    {
        if (commandBuffer != VK_NULL_HANDLE)
        {
            vkFreeCommandBuffers(
                m_LogicalDevice->GetHandle(),
                commandPool,
                1,
                &commandBuffer
            );
        }

        vkDestroyCommandPool(
            m_LogicalDevice->GetHandle(),
            commandPool,
            nullptr
        );

        throw;
    }

    vkFreeCommandBuffers(
        m_LogicalDevice->GetHandle(),
        commandPool,
        1,
        &commandBuffer
    );

    vkDestroyCommandPool(
        m_LogicalDevice->GetHandle(),
        commandPool,
        nullptr
    );
}

void VulkanContext::GenerateIrradianceCubemap()
{
    constexpr uint32_t cubemapFaceCount =
        6;

    constexpr uint32_t cubemapSize =
        128;

    if (!m_PhysicalDevice ||
        !m_LogicalDevice ||
        !m_IrradianceRenderPass ||
        !m_IrradianceFramebuffer ||
        !m_IrradiancePipeline ||
        !m_IrradianceDescriptorManager ||
        !m_EnvironmentCubemap ||
        !m_IrradianceCubemap)
    {
        throw std::runtime_error(
            "Cannot generate irradiance cubemap because an IBL resource is missing."
        );
    }

    std::cout
        << "[IBL] Generating irradiance cubemap..."
        << std::endl;

    // =========================================================
    // Cubemap capture directions
    // =========================================================

    const std::array<glm::vec3, cubemapFaceCount>
        faceDirections =
    {
        glm::vec3( 1.0f,  0.0f,  0.0f),
        glm::vec3(-1.0f,  0.0f,  0.0f),
        glm::vec3( 0.0f,  1.0f,  0.0f),
        glm::vec3( 0.0f, -1.0f,  0.0f),
        glm::vec3( 0.0f,  0.0f,  1.0f),
        glm::vec3( 0.0f,  0.0f, -1.0f)
    };

    const std::array<glm::vec3, cubemapFaceCount>
        faceUpDirections =
    {
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f,  0.0f,  1.0f),
        glm::vec3(0.0f,  0.0f, -1.0f),
        glm::vec3(0.0f, -1.0f,  0.0f),
        glm::vec3(0.0f, -1.0f,  0.0f)
    };

    glm::mat4 captureProjection =
        glm::perspective(
            glm::radians(90.0f),
            1.0f,
            0.1f,
            10.0f
        );

    // Cube face up vectors already encode Vulkan's cube lookup orientation.
    // A screen-rendering Y flip would mirror each face independently.

    const glm::vec3 capturePosition =
        glm::vec3(0.0f);

    // =========================================================
    // Create one-time command pool
    // =========================================================

    QueueFamilyIndices queueFamilyIndices =
        m_PhysicalDevice->FindQueueFamilies();

    if (!queueFamilyIndices.graphicsFamily.has_value())
    {
        throw std::runtime_error(
            "Cannot generate irradiance cubemap without a graphics queue family."
        );
    }

    VkCommandPoolCreateInfo commandPoolInfo{};

    commandPoolInfo.sType =
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;

    commandPoolInfo.queueFamilyIndex =
        queueFamilyIndices.graphicsFamily.value();

    commandPoolInfo.flags =
        VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;

    VkCommandPool commandPool =
        VK_NULL_HANDLE;

    if (vkCreateCommandPool(
        m_LogicalDevice->GetHandle(),
        &commandPoolInfo,
        nullptr,
        &commandPool
    ) != VK_SUCCESS)
    {
        throw std::runtime_error(
            "Failed to create irradiance command pool."
        );
    }

    VkCommandBuffer commandBuffer =
        VK_NULL_HANDLE;

    try
    {
        // =====================================================
        // Allocate command buffer
        // =====================================================

        VkCommandBufferAllocateInfo allocationInfo{};

        allocationInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;

        allocationInfo.commandPool =
            commandPool;

        allocationInfo.level =
            VK_COMMAND_BUFFER_LEVEL_PRIMARY;

        allocationInfo.commandBufferCount =
            1;

        if (vkAllocateCommandBuffers(
            m_LogicalDevice->GetHandle(),
            &allocationInfo,
            &commandBuffer
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to allocate irradiance command buffer."
            );
        }

        VkCommandBufferBeginInfo beginInfo{};

        beginInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

        beginInfo.flags =
            VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

        if (vkBeginCommandBuffer(
            commandBuffer,
            &beginInfo
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to begin irradiance command buffer."
            );
        }
                // =====================================================
        // Bind irradiance pipeline and source cubemap descriptor
        // =====================================================

        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            m_IrradiancePipeline->GetPipeline()
        );

        const VkDescriptorSet descriptorSet =
    m_IrradianceDescriptorManager
        ->GetDescriptorSet();

for (uint32_t faceIndex = 0;
     faceIndex < cubemapFaceCount;
     ++faceIndex)
{
    VkRenderPassBeginInfo renderPassBeginInfo{};

    renderPassBeginInfo.sType =
        VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;

    renderPassBeginInfo.renderPass =
        m_IrradianceRenderPass->GetHandle();

    renderPassBeginInfo.framebuffer =
        m_IrradianceFramebuffer
            ->GetHandle(faceIndex);

    renderPassBeginInfo.renderArea.offset =
    {
        0,
        0
    };

    renderPassBeginInfo.renderArea.extent =
    {
        cubemapSize,
        cubemapSize
    };

    VkClearValue clearValue{};

    clearValue.color =
    {
        {
            1.0f,
            0.0f,
            1.0f,
            1.0f
        }
    };

    renderPassBeginInfo.clearValueCount =
        1;

    renderPassBeginInfo.pClearValues =
        &clearValue;

    vkCmdBeginRenderPass(
        commandBuffer,
        &renderPassBeginInfo,
        VK_SUBPASS_CONTENTS_INLINE
    );

    vkCmdBindPipeline(
        commandBuffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        m_IrradiancePipeline->GetPipeline()
    );

    vkCmdBindDescriptorSets(
        commandBuffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        m_IrradiancePipeline->GetLayout(),
        0,
        1,
        &descriptorSet,
        0,
        nullptr
    );

    // Dynamic state and face transform must be set on this command buffer.
    // Neither is inherited from the previous cubemap generation submission.
    VkViewport viewport{};
    viewport.width = float(cubemapSize);
    viewport.height = float(cubemapSize);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, {cubemapSize, cubemapSize}};
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
    IrradiancePushConstants pushConstants{};
    pushConstants.viewProjection = captureProjection * glm::lookAt(
        capturePosition, capturePosition + faceDirections[faceIndex], faceUpDirections[faceIndex]);
    vkCmdPushConstants(commandBuffer, m_IrradiancePipeline->GetLayout(),
        VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pushConstants), &pushConstants);

    vkCmdDraw(
        commandBuffer,
        36,
        1,
        0,
        0
    );

    vkCmdEndRenderPass(
        commandBuffer
    );

            std::cout
                << "[IBL] Irradiance cubemap face "
                << faceIndex
                << " generated."
                << std::endl;
        }
                // =====================================================
        // Finish command buffer recording
        // =====================================================

        if (vkEndCommandBuffer(
            commandBuffer
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to finish irradiance command buffer."
            );
        }

        // =====================================================
        // Submit irradiance generation commands
        // =====================================================

        VkSubmitInfo submitInfo{};

        submitInfo.sType =
            VK_STRUCTURE_TYPE_SUBMIT_INFO;

        submitInfo.commandBufferCount =
            1;

        submitInfo.pCommandBuffers =
            &commandBuffer;

        if (vkQueueSubmit(
            m_LogicalDevice->GetGraphicsQueue(),
            1,
            &submitInfo,
            VK_NULL_HANDLE
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to submit irradiance generation commands."
            );
        }

        if (vkQueueWaitIdle(
            m_LogicalDevice->GetGraphicsQueue()
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed while waiting for irradiance cubemap generation."
            );
        }

        std::cout
            << "[IBL] Irradiance cubemap generated successfully. "
            << "Resolution: "
            << cubemapSize
            << " x "
            << cubemapSize
            << ", Faces: "
            << cubemapFaceCount
            << "."
            << std::endl;
    }
    catch (...)
    {
        if (commandBuffer != VK_NULL_HANDLE)
        {
            vkFreeCommandBuffers(
                m_LogicalDevice->GetHandle(),
                commandPool,
                1,
                &commandBuffer
            );

            commandBuffer =
                VK_NULL_HANDLE;
        }

        if (commandPool != VK_NULL_HANDLE)
        {
            vkDestroyCommandPool(
                m_LogicalDevice->GetHandle(),
                commandPool,
                nullptr
            );

            commandPool =
                VK_NULL_HANDLE;
        }

        std::cerr
            << "[IBL] Irradiance cubemap generation failed."
            << std::endl;

        throw;
    }

    // =========================================================
    // Release temporary command resources
    // =========================================================

    if (commandBuffer != VK_NULL_HANDLE)
    {
        vkFreeCommandBuffers(
            m_LogicalDevice->GetHandle(),
            commandPool,
            1,
            &commandBuffer
        );

        commandBuffer =
            VK_NULL_HANDLE;
    }

    if (commandPool != VK_NULL_HANDLE)
    {
        vkDestroyCommandPool(
            m_LogicalDevice->GetHandle(),
            commandPool,
            nullptr
        );

        commandPool =
            VK_NULL_HANDLE;
    }

    std::cout
        << "[IBL] Irradiance generation command resources released."
        << std::endl;
}

VulkanContext::~VulkanContext()
{
    // The last submitted frame may still reference every resource below.
    if (m_LogicalDevice) vkDeviceWaitIdle(m_LogicalDevice->GetHandle());
    m_Workbench.reset();
    m_Renderer.reset();
    m_CommandManager.reset();
    m_Taa.reset();
    m_LegIkOverlay.reset();
    m_AnimationPanel.reset();
    m_RoughFilter.reset();
    m_DescriptorManager.reset();
    m_MaterialImages.clear();

    m_ShadowPipeline.reset();
    m_SkyboxPipeline.reset();
    m_GraphicsPipeline.reset();
    m_Reflections.reset();

    m_DescriptorSetLayout.reset();

    m_TextureImage.reset();
    
    m_IrradianceDescriptorManager.reset();
    m_IrradiancePipeline.reset();
    m_IrradianceFramebuffer.reset();
    m_IrradianceRenderPass.reset();
    m_IrradianceCubemap.reset();
    m_HDRToCubemapDescriptorManager.reset();
    m_PrefilterDescriptorManager.reset();

    m_HDRToCubemapPipeline.reset();
    m_PrefilterPipeline.reset();
    
    m_EnvironmentFramebuffer.reset();
    m_PrefilterFramebuffer.reset();
    m_EnvironmentRenderPass.reset();

    m_BRDFLUTPipeline.reset();
    m_BRDFLUTFramebuffer.reset();
    m_BRDFLUTRenderPass.reset();
    m_BRDFLUT.reset();

    m_PrefilteredEnvironmentCubemap.reset();
    m_EnvironmentCubemap.reset();
    m_HDRTextureImage.reset();

    m_ScenePrepass.reset();
    m_HiZInspector.reset();
    m_GpuCulling.reset();
    m_HiZ.reset();
    m_FrustumDebug.reset();
    m_InstanceBuffer.reset();
    m_UniformBuffer.reset();
    m_IndexBuffer.reset();
    m_Skinning.reset();
    m_CharacterControl.reset();
    m_LegIk.reset();
    m_AnimationRig.reset();
    m_VertexBuffer.reset();

    m_Framebuffer.reset();
    m_DepthImage.reset();
    m_RenderPass.reset();

    m_ShadowFramebuffer.reset();
    m_ShadowRenderPass.reset();
    m_ShadowDepthImage.reset();

    m_Swapchain.reset();

    if (m_ShadowSampler != VK_NULL_HANDLE)
    {
        vkDestroySampler(
            m_LogicalDevice->GetHandle(),
            m_ShadowSampler,
            nullptr
        );

        m_ShadowSampler = VK_NULL_HANDLE;
    }

    m_LogicalDevice.reset();
    m_PhysicalDevice.reset();

    if (m_Surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(m_Instance, m_Surface, nullptr);
        m_Surface = VK_NULL_HANDLE;
    }
    if (m_Instance != VK_NULL_HANDLE)
    {
        vkDestroyInstance(m_Instance, nullptr);
        m_Instance = VK_NULL_HANDLE;
    }
}

void VulkanContext::CreateSurface()
{
    VkResult result = glfwCreateWindowSurface(
        m_Instance,
        m_Window.GetHandle(),
        nullptr,
        &m_Surface
    );

    if (result != VK_SUCCESS)
    {
        throw std::runtime_error("Failed to create window surface.");
    }

    std::cout << "Window surface created successfully." << std::endl;
}

void VulkanContext::CreateInstance()
{
    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Vulkan Rendering Lab";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "Mini Vulkan Renderer";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.apiVersion = VK_API_VERSION_1_3;

    uint32_t extensionCount = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&extensionCount);

    if (!extensions || extensionCount == 0)
    {
        throw std::runtime_error("Failed to get required GLFW Vulkan extensions.");
    }

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = extensionCount;
    createInfo.ppEnabledExtensionNames = extensions;

    VkResult result = vkCreateInstance(&createInfo, nullptr, &m_Instance);

    if (result != VK_SUCCESS)
    {
        throw std::runtime_error("Failed to create Vulkan instance.");
    }
}

void VulkanContext::GenerateBRDFLUT()
{
    constexpr uint32_t brdfLUTSize =
        512;

    std::cout
        << "[IBL] Generating BRDF integration LUT..."
        << std::endl;

    QueueFamilyIndices queueFamilyIndices =
        m_PhysicalDevice->FindQueueFamilies();

    if (!queueFamilyIndices.graphicsFamily.has_value())
    {
        throw std::runtime_error(
            "Cannot generate BRDF LUT without a graphics queue family."
        );
    }

    // =========================================================
    // Create temporary command pool
    // =========================================================

    VkCommandPoolCreateInfo commandPoolInfo{};

    commandPoolInfo.sType =
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;

    commandPoolInfo.flags =
        VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;

    commandPoolInfo.queueFamilyIndex =
        queueFamilyIndices.graphicsFamily.value();

    VkCommandPool commandPool =
        VK_NULL_HANDLE;

    if (vkCreateCommandPool(
        m_LogicalDevice->GetHandle(),
        &commandPoolInfo,
        nullptr,
        &commandPool
    ) != VK_SUCCESS)
    {
        throw std::runtime_error(
            "Failed to create BRDF LUT command pool."
        );
    }

    VkCommandBuffer commandBuffer =
        VK_NULL_HANDLE;

    try
    {
        // =====================================================
        // Allocate command buffer
        // =====================================================

        VkCommandBufferAllocateInfo
            commandBufferAllocateInfo{};

        commandBufferAllocateInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;

        commandBufferAllocateInfo.commandPool =
            commandPool;

        commandBufferAllocateInfo.level =
            VK_COMMAND_BUFFER_LEVEL_PRIMARY;

        commandBufferAllocateInfo.commandBufferCount =
            1;

        if (vkAllocateCommandBuffers(
            m_LogicalDevice->GetHandle(),
            &commandBufferAllocateInfo,
            &commandBuffer
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to allocate BRDF LUT command buffer."
            );
        }

        // =====================================================
        // Begin one-time command buffer
        // =====================================================

        VkCommandBufferBeginInfo
            commandBufferBeginInfo{};

        commandBufferBeginInfo.sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

        commandBufferBeginInfo.flags =
            VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

        if (vkBeginCommandBuffer(
            commandBuffer,
            &commandBufferBeginInfo
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to begin BRDF LUT command buffer."
            );
        }

        // =====================================================
        // Begin BRDF LUT render pass
        // =====================================================

        VkClearValue clearValue{};

        clearValue.color =
        {
            {
                0.0f,
                0.0f,
                0.0f,
                1.0f
            }
        };

        VkRenderPassBeginInfo
            renderPassBeginInfo{};

        renderPassBeginInfo.sType =
            VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;

        renderPassBeginInfo.renderPass =
            m_BRDFLUTRenderPass->GetHandle();

        renderPassBeginInfo.framebuffer =
            m_BRDFLUTFramebuffer->GetHandle();

        renderPassBeginInfo.renderArea.offset =
        {
            0,
            0
        };

        renderPassBeginInfo.renderArea.extent =
        {
            brdfLUTSize,
            brdfLUTSize
        };

        renderPassBeginInfo.clearValueCount =
            1;

        renderPassBeginInfo.pClearValues =
            &clearValue;

        vkCmdBeginRenderPass(
            commandBuffer,
            &renderPassBeginInfo,
            VK_SUBPASS_CONTENTS_INLINE
        );

        // =====================================================
        // Bind BRDF LUT pipeline
        // =====================================================

        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            m_BRDFLUTPipeline->GetPipeline()
        );

        // =====================================================
        // Draw full-screen triangle
        //
        // The vertex shader generates all positions using
        // gl_VertexIndex, so no vertex buffer is required.
        // =====================================================

        vkCmdDraw(
            commandBuffer,
            3,
            1,
            0,
            0
        );

        vkCmdEndRenderPass(
            commandBuffer
        );

        // The BRDF LUT render pass automatically transitions:
        //
        // COLOR_ATTACHMENT_OPTIMAL
        //              ↓
        // SHADER_READ_ONLY_OPTIMAL

        if (vkEndCommandBuffer(
            commandBuffer
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to finish BRDF LUT command buffer."
            );
        }

        // =====================================================
        // Submit generation commands
        // =====================================================

        VkSubmitInfo submitInfo{};

        submitInfo.sType =
            VK_STRUCTURE_TYPE_SUBMIT_INFO;

        submitInfo.commandBufferCount =
            1;

        submitInfo.pCommandBuffers =
            &commandBuffer;

        if (vkQueueSubmit(
            m_LogicalDevice->GetGraphicsQueue(),
            1,
            &submitInfo,
            VK_NULL_HANDLE
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed to submit BRDF LUT generation commands."
            );
        }

        if (vkQueueWaitIdle(
            m_LogicalDevice->GetGraphicsQueue()
        ) != VK_SUCCESS)
        {
            throw std::runtime_error(
                "Failed while waiting for BRDF LUT generation."
            );
        }

        vkFreeCommandBuffers(
            m_LogicalDevice->GetHandle(),
            commandPool,
            1,
            &commandBuffer
        );

        commandBuffer =
            VK_NULL_HANDLE;

        vkDestroyCommandPool(
            m_LogicalDevice->GetHandle(),
            commandPool,
            nullptr
        );

        commandPool =
            VK_NULL_HANDLE;
    }
    catch (...)
    {
        if (commandBuffer != VK_NULL_HANDLE)
        {
            vkFreeCommandBuffers(
                m_LogicalDevice->GetHandle(),
                commandPool,
                1,
                &commandBuffer
            );
        }

        if (commandPool != VK_NULL_HANDLE)
        {
            vkDestroyCommandPool(
                m_LogicalDevice->GetHandle(),
                commandPool,
                nullptr
            );
        }

        throw;
    }

    std::cout
        << "[IBL] BRDF integration LUT generated successfully."
        << std::endl;
}

void VulkanContext::CreateShadowSampler()
{
    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType =
        VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;

    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;

    samplerInfo.addressModeU =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;

    samplerInfo.addressModeV =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;

    samplerInfo.addressModeW =
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;

    samplerInfo.anisotropyEnable = VK_FALSE;
    samplerInfo.maxAnisotropy = 1.0f;

    samplerInfo.borderColor =
        VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;

    samplerInfo.unnormalizedCoordinates = VK_FALSE;

    // We will manually compare depths in the shader first.
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    samplerInfo.mipmapMode =
        VK_SAMPLER_MIPMAP_MODE_LINEAR;

    samplerInfo.mipLodBias = 0.0f;
    samplerInfo.minLod = 0.0f;
    samplerInfo.maxLod = 0.0f;

    if (vkCreateSampler(
        m_LogicalDevice->GetHandle(),
        &samplerInfo,
        nullptr,
        &m_ShadowSampler
    ) != VK_SUCCESS)
    {
        throw std::runtime_error(
            "Failed to create shadow map sampler."
        );
    }

    std::cout
        << "[Shadow] Shadow sampler created successfully."
        << std::endl;
}

void VulkanContext::UpdateUniformBuffer()
{
    m_Renderer->WaitForFrame();
    if(m_RoughFilter)m_RoughFilter->ReadCompleted();
    if(m_Taa)m_Taa->ReadCompleted();
    if(m_Skinning)m_Skinning->ReadCompleted();
    if(m_Reflections){m_Reflections->ReadCompleted(m_Skinning?&m_Skinning->CompletedVertices():m_ReflectionSubmittedVertices.empty()?nullptr:&m_ReflectionSubmittedVertices);m_Reflections->Update();}
    if(m_Skinning){
        auto& c=m_AnimationControls;
        if(m_CharacterControl)m_CharacterControl->SetContactSkinning(c.dual);
        if(c.modeDirty || c.discontinuity){
            m_Skinning->ReadCompleted();m_ScenePrepass->ReadCompleted();
            if(c.modeDirty){m_Skinning->SetDualQuaternion(c.dual);m_Skinning->SetSurfaceNormals(c.surface);m_CommandManager->Refresh();c.modeDirty=false;}
            ResetMotionHistory();c.discontinuity=false;
        }
        m_AnimationClip=c.clip;m_AnimationTime=float(c.time);
        if(m_LegIk){
            if(m_CharacterControl)m_CharacterControl->Update(0,{},m_LegIkEnabled);
            m_Skinning->UpdatePose(m_CharacterControl?m_CharacterControl->Pose():m_LegIk->Sample(m_AnimationTime,m_LegIkEnabled));
            if(m_CharacterControl && m_VerifyLegIk && !m_CharacterControl->Current().authored){
                const auto& state=m_CharacterControl->Current();
                std::ostringstream diagnostic;
                diagnostic<<std::setprecision(9)<<"[Character Control] position="<<state.position.x<<","<<state.position.z
                    <<" yaw="<<state.yaw<<" speed="<<state.speed<<" blend="<<state.blend
                    <<" active="<<state.active<<" steps="<<state.steps<<" distance="<<state.distance;
                std::cout<<diagnostic.str()<<std::endl;
                const auto& d=m_CharacterControl->PostureDiagnostics();
                std::ostringstream posture;
                posture<<std::setprecision(9)<<"[Posture Verify] custom="<<m_PoseControls.custom<<" auto="<<m_CharacterControl->Settings().autoReach
                    <<" paused="<<!c.playing<<" visible="<<m_PoseControls.visible<<" error="<<d.contactError
                    <<" reach="<<d.reach[0]<<","<<d.reach[1]<<" correction="<<d.automaticHeight<<" clamped="<<d.clamped;
                for(float value:m_CharacterControl->Settings().values)posture<<" "<<value;
                std::cout<<posture.str()<<std::endl;
                std::ostringstream roll;
                roll<<std::setprecision(9)<<"[Foot Roll Verify] left="<<CharacterLocomotion::PhaseName(d.phase[0])
                    <<" right="<<CharacterLocomotion::PhaseName(d.phase[1])<<" pitch="<<d.pitch[0]<<","<<d.pitch[1]
                    <<" clearance="<<d.clearance[0]<<","<<d.clearance[1];
                std::cout<<roll.str()<<std::endl;
                std::ostringstream rest;
                rest<<std::setprecision(9)<<"[Rest Pose Verify] width="<<d.stanceWidth<<" fore_aft="<<d.bodyForeAft<<" tilt="<<d.bodyTilt<<" knees="<<d.kneeFlex[0]<<","<<d.kneeFlex[1];
                std::cout<<rest.str()<<std::endl;
            }
            if(m_VerifyLegIk && (!m_CharacterControl || !m_CharacterControl->Current().authored)){
                for(size_t i=0;i<m_LegIk->LegCount();++i){
                    const auto& leg=m_LegIk->Leg(i);
                    const auto side=m_LegIk->LegCount()==2 && i==0?"left":leg.Side();
                    std::cout<<"[Leg IK Verify] side="<<side<<" enabled="<<m_LegIkEnabled
                        <<" time="<<m_AnimationTime<<" target_error="<<leg.Error()<<" clamped="<<leg.Clamped()<<" lengths=OK"<<std::endl;
                    std::cout<<"[Leg Contact Verify] phase="<<(leg.Stance()?"stance":"swing")
                        <<" error="<<glm::length(leg.ContactPosition()-leg.ContactTarget())
                        <<" clearance="<<leg.ContactPosition().y-leg.GroundHeight()<<std::endl;
                }
                if(m_LegIk->LegCount()==2){
                    const auto offset=m_LegIk->PelvisOffset();
                    std::cout<<"[Gait Verify] enabled="<<m_LegIkEnabled<<" left="<<m_LegIk->Stance()
                        <<" right="<<m_LegIk->Leg(1).Stance()<<" pelvis="<<offset.x<<","<<offset.y<<","<<offset.z<<std::endl;
                    if(m_LegIk->Walking()){
                        const auto root=m_LegIk->RootOffset();
                        std::ostringstream state;
                        state<<std::setprecision(9)<<"[Walk Verify] root="<<root.x<<","<<root.y<<","<<root.z
                            <<" distance="<<glm::length(root)<<" duration="<<LegIK::WalkDuration;
                        std::cout<<state.str()<<std::endl;
                    }
                }
            }
        }else m_Skinning->Update(m_AnimationClip,m_AnimationTime,false);
        int w,h;glfwGetWindowSize(m_Window.GetHandle(),&w,&h);if(m_CharacterControl)m_AnimationPanel->UpdatePosture(m_PoseControls,*m_CharacterControl,c.playing,m_LegIkEnabled,w,h);
        else m_AnimationPanel->Update(c,w,h);
    }
    UniformBufferObject ubo{};

    // =========================================================
    // Model
    // =========================================================

    ubo.model = glm::scale(
        glm::mat4(1.0f),
        glm::vec3(m_IsGltfScene ? 1.0f : 0.35f)
    );

    // =========================================================
    // Orbit camera
    // =========================================================

    glm::vec3 cameraTarget = m_CameraTarget+(m_CharacterControl && !m_FixedMotionReview?glm::vec3(ubo.model*m_CharacterPlacement*glm::vec4(m_CharacterControl->Current().position,0)):glm::vec3(0));

    if(m_CharacterControl && m_PoseControls.visible){
        int w,h;glfwGetWindowSize(m_Window.GetHandle(),&w,&h);
        const float fraction=(PoseControls::Width*PoseControls::Scale(w,h)+24.f)/std::max(1,w);
        const auto extent=m_Swapchain->GetExtent();const float aspect=float(extent.width)/std::max(1u,extent.height);
        const glm::vec3 right(std::cos(m_CameraYaw),0,-std::sin(m_CameraYaw));
        cameraTarget-=right*(m_CameraDistance*std::tan(glm::radians(22.5f))*aspect*fraction);
    }

    const float cosPitch =
        std::cos(m_CameraPitch);

    glm::vec3 cameraPosition{};

    cameraPosition.x =
        cameraTarget.x +
        m_CameraDistance *
        cosPitch *
        std::sin(m_CameraYaw);

    cameraPosition.y =
        cameraTarget.y +
        m_CameraDistance *
        std::sin(m_CameraPitch);

    cameraPosition.z =
        cameraTarget.z +
        m_CameraDistance *
        cosPitch *
        std::cos(m_CameraYaw);

    ubo.view = glm::lookAt(
        cameraPosition,
        cameraTarget,
        glm::vec3(0.0f, 1.0f, 0.0f)
    );

    if(m_Skinning)m_CommandManager->SetDrawOrder(m_Skinning->DrawOrder(ubo.view));
    ubo.cameraPosition =
        glm::vec4(
            cameraPosition,
            1.0f
        );

    // =========================================================
    // Main camera projection
    // =========================================================

    int windowWidth=0,windowHeight=0;
    glfwGetWindowSize(m_Window.GetHandle(),&windowWidth,&windowHeight);
    const auto workbenchViewport=Workbench::Viewport(windowWidth,windowHeight);
    const float aspect = m_Workbench ? workbenchViewport.z/workbenchViewport.w :
        float(m_Swapchain->GetExtent().width)/m_Swapchain->GetExtent().height;

    ubo.proj = glm::perspective(
        glm::radians(45.0f),
        aspect,
        0.1f,
        m_StressCount ? 300.0f : 100.0f
    );

    ubo.proj[1][1] *= -1.0f;
    if(m_Workbench) {
        // Frame the scene inside the workbench's visible region. The same
        // projection feeds raster, depth reconstruction, motion and ray queries.
        glm::mat4 frame(1);
        frame[0][0]=workbenchViewport.z/windowWidth;
        frame[1][1]=workbenchViewport.w/windowHeight;
        frame[3][0]=(2*workbenchViewport.x+workbenchViewport.z)/windowWidth-1;
        frame[3][1]=(2*workbenchViewport.y+workbenchViewport.w)/windowHeight-1;
        ubo.proj=frame*ubo.proj;
    }


    // =========================================================
    // Shadow mode
    // =========================================================

    ubo.shadowSettings = glm::ivec4(
        m_ShadowMode,
        m_EnableEnvironmentLighting ? 1 : 0,

        // Store exposure as an integer multiplied by 100.
        static_cast<int>(m_Exposure * 100.0f),

        m_MaterialView
    );
    ubo.lightingSettings = glm::vec4(m_EnvironmentRotation, float(m_LightingView), m_ScenePrepass && m_ScenePrepass->Mode()==7 ? 1.f:0.f, m_ShadowSoftness);
    ubo.rayShadowSettings=glm::vec4(m_MirrorSoftShadows?m_MirrorShadowRadius:0.f,m_MirrorSoftShadows?float(m_MirrorShadowSamples):1.f,m_MirrorShadowPreview?1.f:0.f,0.f);

    // =========================================================
    // Orbiting / manually controlled light
    // =========================================================

    const double currentTime =
        glfwGetTime();

    if (m_LastLightUpdateTime == 0.0)
    {
        m_LastLightUpdateTime =
            currentTime;
    }

    const float deltaTime =
        static_cast<float>(
            currentTime -
            m_LastLightUpdateTime
            );

    m_LastLightUpdateTime =
        currentTime;

    if (m_PointLightAnimationEnabled &&
        !m_ManualPointLightControl)
    {
        constexpr float lightSpeed = 0.8f;

        m_PointLightAngle +=
            deltaTime * lightSpeed;
    }

    constexpr float lightRadius = 2.8f;
    constexpr float lightHeight = 2.5f;

    glm::vec3 pointLightPosition{};

    if (m_ManualPointLightControl)
    {
        pointLightPosition =
            m_ManualPointLightPosition;
    }
    else
    {
        pointLightPosition =
            glm::vec3(
                std::cos(m_PointLightAngle) *
                lightRadius,

                lightHeight,

                std::sin(m_PointLightAngle) *
                lightRadius
            );

        m_ManualPointLightPosition =
            pointLightPosition;
    }

    ubo.pointLight.position =
        glm::vec4(
            pointLightPosition,
            1.0f
        );

    ubo.pointLight.color =
        glm::vec4(
            1.0f,
            0.82f,
            0.68f,
            m_PointLightEnabled
            ? m_PointLightIntensity
            : 0.0f
        );

    // =========================================================
    // Shadow camera follows the same moving light
    // =========================================================

    const glm::vec3 shadowTarget(
        0.0f,
        0.8f,
        0.0f
    );

    const glm::vec3 fixedLightPosition(
        0.0f,
        2.2f,
        3.5f
    );

    glm::vec3 shadowLightPosition =
        m_PointLightEnabled
        ? pointLightPosition
        : fixedLightPosition;

    // A light directly overhead must not make lookAt's up vector collinear
    // with its viewing direction. Also handle a target-coincident light.
    glm::vec3 shadowDirection=shadowTarget-shadowLightPosition;
    if(glm::length(shadowDirection)<.001f)shadowDirection={0,-1,0};
    const auto lightUp=std::abs(glm::dot(glm::normalize(shadowDirection),glm::vec3(0,1,0)))>.99f?glm::vec3(0,0,1):glm::vec3(0,1,0);
    glm::mat4 lightView =
        glm::lookAt(
            shadowLightPosition,
            shadowLightPosition+shadowDirection,
            lightUp
        );

    glm::mat4 lightProjection =
        glm::perspective(
            glm::radians(70.0f),
            1.0f,
            0.1f,
            12.0f
        );

    lightProjection[1][1] *= -1.0f;

    ubo.lightViewProj =
        lightProjection *
        lightView;

    if (!m_CullingFrozen || !m_FrozenCameraValid) {
        m_FrozenCamera = ubo;
        m_FrozenCameraValid = true;
    }
    if(m_Taa){
        const bool active=!m_ReflectionMovingVertices && m_MaterialView==0 && m_LightingView==0 && (m_ScenePrepass->Mode()==0 || m_ScenePrepass->Mode()==7) && (!m_RoughFilter || m_RoughFilter->Display()==0);
        if(active){const auto jitter=m_Taa->Jitter();glm::mat4 offset(1);offset[3][0]=2*jitter.x/float(Extent().width);offset[3][1]=2*jitter.y/float(Extent().height);ubo.proj=offset*ubo.proj;}
        m_Taa->Update(ubo,active);
    }
    const auto& cullingCamera = m_CullingFrozen ? m_FrozenCamera : ubo;
    if(m_ScenePrepass) m_ScenePrepass->Update(ubo,!m_CullingFrozen);
    if(m_RoughFilter && m_Workbench){
        int width=0,height=0;glfwGetWindowSize(m_Window.GetHandle(),&width,&height);
        if(width>0 && height>0){
            const auto region=Workbench::Viewport(width,height);
            m_RoughFilter->SetDisplayRegion(region*glm::vec4(float(Extent().width)/width,float(Extent().height)/height,float(Extent().width)/width,float(Extent().height)/height));
        }
    }
    if(m_RoughFilter && m_WorkbenchState)m_RoughFilter->SetTimingTag(m_WorkbenchState->labRevision);
    if(m_RoughFilter)m_RoughFilter->Update(ubo,
        glm::vec4(float(m_AnimationClip),m_CharacterControl?float(m_CharacterControl->Current().poseRevision):m_AnimationTime,m_AnimationControls.dual?1.f:0.f,m_AnimationControls.surface?1.f:0.f),
        glm::ivec4(m_Reflections->Enabled()?1:0,m_Reflections->Filtered()?1:0,m_Reflections->Debug(),0));
    if (m_HiZ) m_HiZ->Update(cullingCamera);
    if (m_GpuCulling) m_GpuCulling->Update(cullingCamera,m_CullingEnabled,m_VerifyCulling,m_OcclusionEnabled);
    UpdateWorkbenchInspectorRegion();
    if (m_HiZInspector) m_HiZInspector->Update(cullingCamera,m_CullingEnabled,m_OcclusionEnabled,m_VerifyCulling);
    if (m_FrustumDebug) m_FrustumDebug->Update(ubo,cullingCamera,m_CullingFrozen,
        m_HiZInspector?m_HiZInspector->SelectedSphere():glm::vec4(0),m_HiZInspector && m_HiZInspector->Enabled());
    m_CharacterDebugVP=ubo.proj*ubo.view*ubo.model*m_CharacterPlacement;
    if(m_LegIkOverlay){
        const bool bilateral=m_LegIk->LegCount()==2;
        std::vector<glm::vec3> lines;
        const float radius=.045f;
        for(size_t legIndex=0;legIndex<m_LegIk->LegCount();++legIndex){
            const auto& leg=m_LegIk->Leg(legIndex);
            const auto& pose=leg.LastPose();
            const glm::vec3 hip(pose.world[leg.Hip()][3]),knee(pose.world[leg.Knee()][3]),foot(pose.world[leg.Foot()][3]);
            const auto target=leg.ContactTarget(),contact=leg.ContactPosition();
            if(!m_ControlDebug)lines.insert(lines.end(),{hip,knee,knee,foot});
            for(auto axis:{glm::vec3(radius,0,0),glm::vec3(0,radius,0),glm::vec3(0,0,radius)}){
                lines.push_back(target-axis);lines.push_back(target+axis);
            }
            const int segments=bilateral?4:8;
            for(int i=0;i<segments;++i){
                const float a=6.2831853f*i/segments,b=6.2831853f*(i+1)/segments;
                lines.push_back(contact+glm::vec3(std::cos(a)*radius*.7f,0,std::sin(a)*radius*.7f));
                lines.push_back(contact+glm::vec3(std::cos(b)*radius*.7f,0,std::sin(b)*radius*.7f));
            }
            lines.push_back(foot);lines.push_back(contact);
            if(m_CharacterControl){lines.push_back(leg.HeelPosition());lines.push_back(leg.ToePosition());}
            const auto ground=glm::vec3(target.x,leg.GroundHeight(),target.z);
            lines.push_back(target);lines.push_back(ground);
            if(!bilateral){
                for(auto axis:{glm::vec3(radius*2,0,0),glm::vec3(0,0,radius*2)}){
                    lines.push_back(ground-axis);lines.push_back(ground+axis);
                }
                lines.push_back(knee);lines.push_back(knee+glm::normalize(leg.Pole()-knee)*.2f);
            }
        }
        if(bilateral){
            const glm::vec3 pelvis(m_LegIk->LastPose().world[m_LegIk->Pelvis()][3]);
            lines.push_back(pelvis-m_LegIk->PelvisOffset());lines.push_back(pelvis);
            lines.push_back(pelvis);lines.push_back(glm::vec3(pelvis.x,m_LegIk->GroundHeight(),pelvis.z));
        }
        if(m_ControlDebug){
            // Skin joints and their connecting ancestors form the skeleton;
            // mesh nodes are excluded from the bone overlay.
            std::vector<bool> skeleton(m_AnimationRig->nodes.size(),false);
            for(const auto& skin:m_AnimationRig->skins)for(int joint:skin.joints)
                for(int node=joint;node>=0;node=m_AnimationRig->nodes[size_t(node)].parent)skeleton[size_t(node)]=true;
            const auto& pose=m_LegIk->LastPose();size_t segments=0,joints=0;
            for(size_t node=0;node<skeleton.size();++node)if(skeleton[node]){
                ++joints;const int parent=m_AnimationRig->nodes[node].parent;
                if(parent<0 || !skeleton[size_t(parent)])continue;
                const glm::vec3 a(pose.world[size_t(parent)][3]),b(pose.world[node][3]);
                if(glm::dot(a-b,a-b)<1e-10f)continue;
                lines.push_back(a);lines.push_back(b);++segments;
            }
            if(m_VerifyLegIk)std::cout<<"[Skeleton Overlay] joints="<<joints<<" segments="<<segments<<" vertices="<<lines.size()<<std::endl;
        }
        if(m_CharacterControl && (!m_ControlDebug || m_CharacterControl->Current().authored))lines.clear();
        if(m_CharacterControl && (m_CharacterControl->Current().stairs || m_FixedMotionReview) && m_ControlDebug){
            // Only the actual pelvis/leg chains, visible through clothing.
            // Avoid unrelated hair/skirt joints and stale flat-ground markers.
            lines.clear();const auto& pose=m_CharacterControl->Pose();
            const auto pelvis=glm::vec3(pose.world[m_LegIk->Pelvis()][3]);
            for(size_t side=0;side<2;++side){
                const auto& leg=m_LegIk->Leg(side);
                const auto hip=glm::vec3(pose.world[leg.Hip()][3]),knee=glm::vec3(pose.world[leg.Knee()][3]),ankle=glm::vec3(pose.world[leg.Foot()][3]);
                const auto contact=m_CharacterControl->Current().stairs?m_CharacterControl->Stairs().forefootTarget[side]:leg.ContactPosition();
                lines.insert(lines.end(),{pelvis,hip,hip,knee,knee,ankle,ankle,contact});
                for(auto point:{hip,knee,ankle,contact})for(auto axis:{glm::vec3(.025f,0,0),glm::vec3(0,.025f,0),glm::vec3(0,0,.025f)}){lines.push_back(point-axis);lines.push_back(point+axis);}
            }
        }
        m_LegIkOverlay->UpdateLines(ubo.proj*ubo.view*ubo.model*m_CharacterPlacement,lines);
    }
    // Uniform updates and readback happen only after the preceding render fence.
    m_UniformBuffer->UploadData(
        &ubo,
        sizeof(ubo)
    );
}

void VulkanContext::ToggleSkybox()
{
    m_EnableSkybox =
        !m_EnableSkybox;


    if (m_CommandManager)
    {
        m_CommandManager->SetSkyboxEnabled(
            m_EnableSkybox
        );
    }

    std::cout
        << "[Lighting] Skybox: "
        << (m_EnableSkybox ? "ON" : "OFF")
        << std::endl;

    std::cout
        << "[Lighting] Environment Lighting: "
        << (
            m_EnableEnvironmentLighting
            ? "ON"
            : "OFF"
        )
        << std::endl;
}

void VulkanContext::DrawFrame()
{
    if(m_Workbench) {
        m_Renderer->WaitForFrame();
        m_Workbench->Build(*this,m_Renderer->LastTiming(),m_Renderer->HasTiming());
        if(m_AoRebuild) return;
    }
    const auto timingSerial=m_Renderer->TimingSerial();
    const bool submitted=m_Renderer->DrawFrame();
    if(m_RoughFilter && m_Renderer->TimingSerial()!=timingSerial){
        m_RoughTimedPolicy=m_RoughFilter->LastPolicy();m_RoughTimedSamples=m_RoughFilter->LastSamples();m_RoughTimingTag=m_RoughFilter->LastTimingTag();
    }
    if(!submitted)return;
    if(m_ReflectionMovingVertices){
        m_ReflectionSubmittedVertices.resize(m_ReflectionCurrentVertices.size()*sizeof(Vertex)/sizeof(float));
        std::memcpy(m_ReflectionSubmittedVertices.data(),m_ReflectionCurrentVertices.data(),m_ReflectionCurrentVertices.size()*sizeof(Vertex));
    }
    if(m_Taa)m_Taa->MarkSubmitted();
    if(m_RoughFilter)m_RoughFilter->MarkSubmitted();
    if(m_Skinning)m_Skinning->MarkSubmitted();
    if(m_Reflections)m_Reflections->MarkSubmitted();
    if(m_ScenePrepass) m_ScenePrepass->MarkSubmitted();
    if (m_GpuCulling && !m_BenchmarkDirect) m_GpuCulling->MarkSubmitted();
    if (m_HiZInspector) m_HiZInspector->MarkSubmitted();
    if (m_ReuseRayAfterSubmission) {
        // The first submission skins the selected pose and updates both acceleration structures.
        // Wait before re-recording so the reused geometry is complete and command buffers are idle.
        m_Renderer->WaitForFrame();
        m_Reflections->ReuseUpdates();
        m_CommandManager->Refresh();
        m_ReuseRayAfterSubmission = false;
    }
}
void VulkanContext::SetInspection(int materialView, int lightingView, float environmentDegrees)
{
    if (materialView < 0 || materialView > 5 || lightingView < 0 || lightingView > 3 || !std::isfinite(environmentDegrees))
        throw std::runtime_error("Invalid material view (0..5), lighting view (0..3), or environment angle.");
    m_MaterialView = materialView;
    m_LightingView = lightingView;
    m_EnvironmentRotation = glm::radians(std::remainder(environmentDegrees, 360.0f));
}

void VulkanContext::CaptureNextFrame(const std::string& path) { m_Renderer->CaptureNextFrame(path); }
void VulkanContext::ConfigureShadowDiagnostic(int shadowMode, float yawDegrees, float pitchDegrees, bool paused) {
    if (shadowMode < 0 || shadowMode > 3 || !std::isfinite(yawDegrees) || !std::isfinite(pitchDegrees) || std::abs(pitchDegrees) >= 89.0f)
        throw std::runtime_error("Shadow mode must be 0..3; camera angles must be finite and pitch within (-89,89)");
    m_ShadowMode = shadowMode;
    m_CameraYaw = glm::radians(yawDegrees); m_CameraPitch = glm::radians(pitchDegrees);
    m_PointLightAnimationEnabled = !paused;
}

void VulkanContext::SetCulling(bool enabled, bool verify) { m_CullingEnabled=enabled; m_VerifyCulling=verify; }
void VulkanContext::FinishDiagnostics() {
    m_Renderer->WaitForFrame();
    if(m_RoughFilter)m_RoughFilter->ReadCompleted();
    if(m_Taa)m_Taa->ReadCompleted();
    if(m_Skinning)m_Skinning->ReadCompleted();
    if(m_Reflections)m_Reflections->ReadCompleted(m_Skinning?&m_Skinning->CompletedVertices():m_ReflectionSubmittedVertices.empty()?nullptr:&m_ReflectionSubmittedVertices);
    if(m_ScenePrepass) m_ScenePrepass->ReadCompleted();
    m_Renderer->FinishAoTiming();
    if (m_GpuCulling) {
        m_GpuCulling->ReadCompleted();
        std::cout << "[GPU Culling] Visible: " << m_GpuCulling->VisibleCount() << " / " << m_GpuCulling->TotalCount()
            << " | frustum survivors: " << m_GpuCulling->FrustumCount() << " | Hi-Z occluded: " << m_GpuCulling->OccludedCount()
            << " | enabled: " << m_CullingEnabled << " | shadows: all instances" << std::endl;
        for(size_t g=0;g<m_GpuCulling->Layout().batches.size();++g) {
            const auto& counts=m_GpuCulling->BatchStatistics()[g];
            std::cout << "[Group Stats] " << g << ' ' << m_GpuCulling->Layout().names[g] << " visible " << counts.visible
                << '/' << m_GpuCulling->Layout().batches[g].instances.y << " frustum " << counts.frustum << " occluded " << counts.occluded << std::endl;
        }
        if (m_HiZInspector) { m_HiZInspector->ReadCompleted(); if(m_HiZInspector->Enabled()) std::cout << "[HiZ Inspector] " << m_HiZInspector->Status() << std::endl; }
    }
}

void VulkanContext::ConfigureCullingCamera(float distance, float targetOffsetX) {
    if(!std::isfinite(distance)||!std::isfinite(targetOffsetX)||distance<0.0f)
        throw std::runtime_error("Invalid diagnostic camera distance/offset");
    if(distance>0.0f) m_CameraDistance=distance;
    m_CameraTarget.x+=targetOffsetX;
}

void VulkanContext::StartCullingObserver() {
    if (!m_FrustumDebug) throw std::runtime_error("--culling-observer requires --occlusion-scene or --stress-count");
    UpdateUniformBuffer();
    m_CullingFrozen = true;
    m_CameraYaw += glm::radians(65.0f);
    m_CameraPitch = glm::radians(30.0f);
    m_CameraDistance *= 2.2f;
    std::cout << "[Observer] Frozen culling camera; observer moved aside. F9: live/frozen, C: frustum, F8: Hi-Z." << std::endl;
}

void VulkanContext::ConfigureHiZInspector(bool enabled,int instance,int mip,int group) {
    if(!enabled) return;
    if(!m_HiZInspector) throw std::runtime_error("Hi-Z inspector requires --occlusion-scene");
    m_HiZInspector->SelectGroup(group);
    if(instance>=0) m_HiZInspector->Select(instance);
    m_HiZInspector->SetMip(mip);
    m_HiZInspector->SetEnabled(true);
    m_CommandManager->SetInspectorEnabled(true);
    std::cout << "[HiZ Inspector] ON: F10 toggle, PgUp/PgDn preview mip, Tab instance, F11 group" << std::endl;
}

void VulkanContext::ConfigureAo(float radius,float bias,int samples,bool planeAware) {
    m_ScenePrepass->SetAo(radius,bias,samples);
    m_ScenePrepass->SetPlaneAwareBlur(planeAware);
    std::cout << "[SSAO] radius " << radius << " bias " << bias << " samples " << samples << " blur " << (planeAware?"plane":"depth") << std::endl;
}
void VulkanContext::ConfigurePrepass(int mode,float range) {
    // This experiment supplies reflected-hit motion, not primary vertex motion.
    if(m_ReflectionMovingVertices && mode==8)mode=0;
    // Updating descriptors invalidates recorded command buffers; SetPrepassEnabled re-records
    // on every mode change, after the update and before the next submission.
    if((m_ScenePrepass->Mode()==7)!=(mode==7)) {
        if(vkDeviceWaitIdle(m_LogicalDevice->GetHandle())!=VK_SUCCESS) throw std::runtime_error("Cannot wait for AO composition toggle");
        m_DescriptorManager->SetAoImage(mode==7?m_ScenePrepass->BlurredView():VK_NULL_HANDLE,m_ScenePrepass->Sampler());
    }
    m_ScenePrepass->SetMode(mode);m_ScenePrepass->SetDepthRange(range);
    m_CommandManager->SetPrepassEnabled(m_ScenePrepass->Enabled(),m_ScenePrepass->AoEnabled(),mode);
    static const char* names[]={"OFF","VIEW NORMAL","LINEAR DEPTH","WORLD NORMAL","PREPASS + SHADED","RAW SSAO","BLURRED SSAO","SSAO COMPOSITE","MOTION"};
    std::cout << "[Scene Prepass] " << names[mode] << " | depth display range " << range << std::endl;
}
VkExtent2D VulkanContext::Extent() const { return m_Swapchain->GetExtent(); }
bool VulkanContext::NeedsRebuild() const { return m_AoRebuild || m_Renderer->NeedsRebuild(); }

std::function<void(VulkanContext&)> VulkanContext::SaveRuntimeState() const {
    // Snapshot CPU state only. No Vulkan handle crosses the old device's lifetime.
    auto fields=std::make_tuple(
        std::make_pair(&VulkanContext::m_CameraTarget,m_CameraTarget),
        std::make_pair(&VulkanContext::m_FixedMotionReview,m_FixedMotionReview),
        std::make_pair(&VulkanContext::m_MaterialView,m_MaterialView),
        std::make_pair(&VulkanContext::m_LightingView,m_LightingView),
        std::make_pair(&VulkanContext::m_EnvironmentRotation,m_EnvironmentRotation),
        std::make_pair(&VulkanContext::m_CullingFrozen,m_CullingFrozen),
        std::make_pair(&VulkanContext::m_FrozenCameraValid,m_FrozenCameraValid),
        std::make_pair(&VulkanContext::m_FrozenCamera,m_FrozenCamera),
        std::make_pair(&VulkanContext::m_CullingEnabled,m_CullingEnabled),
        std::make_pair(&VulkanContext::m_OcclusionEnabled,m_OcclusionEnabled),
        std::make_pair(&VulkanContext::m_CameraYaw,m_CameraYaw),
        std::make_pair(&VulkanContext::m_CameraPitch,m_CameraPitch),
        std::make_pair(&VulkanContext::m_CameraDistance,m_CameraDistance),
        std::make_pair(&VulkanContext::m_ShadowMode,m_ShadowMode),
        std::make_pair(&VulkanContext::m_PointLightEnabled,m_PointLightEnabled),
        std::make_pair(&VulkanContext::m_PointLightAnimationEnabled,m_PointLightAnimationEnabled),
        std::make_pair(&VulkanContext::m_EnableSkybox,m_EnableSkybox),
        std::make_pair(&VulkanContext::m_EnableEnvironmentLighting,m_EnableEnvironmentLighting),
        std::make_pair(&VulkanContext::m_Exposure,m_Exposure),
        std::make_pair(&VulkanContext::m_PointLightAngle,m_PointLightAngle),
        std::make_pair(&VulkanContext::m_PointLightIntensity,m_PointLightIntensity),
        std::make_pair(&VulkanContext::m_ShadowSoftness,m_ShadowSoftness),
        std::make_pair(&VulkanContext::m_MirrorSoftShadows,m_MirrorSoftShadows),
        std::make_pair(&VulkanContext::m_MirrorShadowPreview,m_MirrorShadowPreview),
        std::make_pair(&VulkanContext::m_MirrorShadowRadius,m_MirrorShadowRadius),
        std::make_pair(&VulkanContext::m_MirrorShadowSamples,m_MirrorShadowSamples),
        std::make_pair(&VulkanContext::m_ManualPointLightPosition,m_ManualPointLightPosition),
        std::make_pair(&VulkanContext::m_ManualPointLightControl,m_ManualPointLightControl));
    const auto ao=m_ScenePrepass->AoSettings();
    const bool planeAware=m_ScenePrepass->PlaneAwareBlur();
    const bool temporal=m_ScenePrepass->TemporalEnabled();
    const bool varying=m_ScenePrepass->VaryingSampling();
    const int historyView=m_ScenePrepass->TemporalDebug();
    const bool adaptive=m_ScenePrepass->AdaptiveAo();
    const int mode=m_ScenePrepass->Mode();const float range=m_ScenePrepass->DepthRange();
    const bool inspect=m_HiZInspector && m_HiZInspector->Enabled();
    const int group=inspect?m_HiZInspector->Group():0,selection=inspect?m_HiZInspector->Selection():-1,mip=inspect?m_HiZInspector->Mip():0;
    const bool legIkEnabled=m_LegIkEnabled;
    const auto postureControls=m_PoseControls;
    const auto controllerState=m_CharacterControl?m_CharacterControl->Snapshot():CharacterLocomotion::State{};
    const auto controlInput=m_ControlTestInput;const bool controlOverride=m_ControlTestOverride,controlDebug=m_ControlDebug;
    const auto animation=m_AnimationControls;
    const bool taaEnabled=m_Taa && m_Taa->Enabled();
    const int rayDisplay=m_RoughFilter?m_RoughFilter->Display():0;
    const int raySupport=m_RoughFilter?m_RoughFilter->HistorySupport():-1;
    const bool rayAdaptiveTemporal=!m_RoughFilter || m_RoughFilter->AdaptiveTemporal();
    const bool rayAdaptive=m_RoughFilter && m_RoughFilter->Adaptive();
    const bool rayFixedPhase=m_RoughFilter && m_RoughFilter->FixedPhase();
    const bool rayHistoryBilinear=m_RoughFilter && m_RoughFilter->HistoryBilinear();
    const bool rayHitReprojection=m_RoughFilter && m_RoughFilter->HitReprojection();
    const bool rayBoundaryFilter=m_RoughFilter && m_RoughFilter->BoundaryFilter();
    const glm::vec4 rayVariance=m_RoughFilter?glm::vec4(m_RoughFilter->VarianceEnabled()?1.f:0.f,m_RoughFilter->VarianceStrength(),m_RoughFilter->VarianceFloor(),m_RoughFilter->VarianceNoiseAware()?1.f:0.f):glm::vec4(0,4,.0001f,1);
    const bool rayReprojection=m_RoughFilter && m_RoughFilter->Reprojection();
    const bool rayTemporal=m_RoughFilter && m_RoughFilter->TemporalEnabled();
    const bool rayFurnace=m_RoughFilter && m_RoughFilter->Furnace();
    const int raySamples=m_RoughFilter?m_RoughFilter->Samples():8;
    const bool rayHitGuidance=!m_RoughFilter || m_RoughFilter->HitGuidance();
    const bool rayFiltered=!m_Reflections || m_Reflections->Filtered();
    const bool rayStylized=m_Reflections && m_Reflections->Stylized();
    const bool rayRebuild=m_Reflections && m_Reflections->RebuildBlas();
    const auto mirrorPresets=m_Reflections?m_Reflections->MirrorPresets():MirrorStyles::Defaults();
    const bool rayEnabled=m_Reflections && m_Reflections->Enabled();const int rayDebug=m_Reflections?m_Reflections->Debug():0;
    return [fields,mode,range,inspect,group,selection,mip,ao,planeAware,temporal,varying,historyView,adaptive,animation,rayEnabled,rayDebug,rayStylized,rayRebuild,mirrorPresets,rayFiltered,rayHitGuidance,raySamples,rayFurnace,rayTemporal,rayReprojection,rayDisplay,rayHitReprojection,rayBoundaryFilter,rayVariance,rayHistoryBilinear,raySupport,rayFixedPhase,rayAdaptive,rayAdaptiveTemporal,legIkEnabled,controllerState,controlInput,controlOverride,controlDebug,postureControls,taaEnabled](VulkanContext& context) {
        context.ConfigureReflectionVariance(rayVariance.x>.5f,rayVariance.y,rayVariance.z,rayVariance.w>.5f);
        context.SetReflectionBoundaryFilter(rayBoundaryFilter);
        context.SetRayBlasRebuild(rayRebuild);
        if(context.m_Reflections)context.SetMirrorPresets(mirrorPresets);
        std::apply([&](const auto&... member) { ((context.*(member.first)=member.second),...); },fields);
        context.m_CommandManager->SetSkyboxEnabled(context.m_EnableSkybox);
        if(context.m_Taa)context.SetTaaEnabled(taaEnabled);
        context.ConfigureAo(ao.x,ao.y,int(ao.z),planeAware);
        context.ConfigurePrepass(mode,range);
        context.SetTemporalAo(temporal);
        context.SetVaryingAoSampling(varying);
        context.SetAoHistoryView(historyView);
        context.SetAdaptiveAo(adaptive);
        context.ConfigureHiZInspector(inspect,selection,mip,group);
        context.m_LegIkEnabled=legIkEnabled;
        context.m_PoseControls=postureControls;context.m_PoseControls.dragging=-1;
        if(context.m_CharacterControl){context.m_CharacterControl->SetContactSkinning(animation.dual);context.m_CharacterControl->SetPoseSettings(context.m_PoseControls.Effective());context.m_CharacterControl->Restore(controllerState);}
        context.m_ControlTestInput=controlInput;context.m_ControlTestOverride=controlOverride;context.m_ControlDebug=controlDebug;
        if(context.m_AnimationRig){context.m_AnimationControls=animation;context.m_AnimationControls.scrubbing=false;context.m_AnimationControls.modeDirty=context.m_AnimationControls.discontinuity=true;}
        if(context.m_Reflections){context.SetRayReflections(rayEnabled,rayDebug);context.m_Reflections->SetStylized(rayStylized);context.m_Reflections->SetFiltered(rayFiltered);}
        if(context.m_RoughFilter){context.m_RoughFilter->SetHitGuidance(rayHitGuidance);context.m_RoughFilter->SetSamples(raySamples);context.m_RoughFilter->SetFurnace(rayFurnace);context.m_RoughFilter->SetReprojection(rayReprojection);context.m_RoughFilter->SetTemporal(rayTemporal);context.SetReflectionDisplay(rayDisplay);context.SetReflectionHitReprojection(rayHitReprojection);context.SetReflectionHistoryBilinear(rayHistoryBilinear);context.SetReflectionHistorySupport(raySupport);context.SetReflectionFixedPhase(rayFixedPhase);context.SetReflectionAdaptive(rayAdaptive);context.SetReflectionAdaptiveTemporal(rayAdaptiveTemporal);}
    };
}

void VulkanContext::StartAoTiming(const std::string& path,int warmup,int samples) {
    const auto& p=m_PhysicalDevice->GetProperties();const auto ao=m_ScenePrepass->AoSettings();
    std::ostringstream metadata;
    metadata<<"device="<<p.deviceName<<" driverRaw="<<p.driverVersion<<" width="<<Extent().width<<" height="<<Extent().height
      <<" adaptive="<<(m_ScenePrepass->AdaptiveAo()?1:0)<<" sampling="<<(m_ScenePrepass->VaryingSampling()?"varying":"fixed")<<" temporal="<<(m_ScenePrepass->TemporalEnabled()?1:0)<<" motionOutput=1 scale="<<(m_HalfAo?"half":"full")<<" samples="<<int(ao.z)<<" radius="<<ao.x<<" bias="<<ao.y
      <<" guidance="<<(m_ScenePrepass->PlaneAwareBlur()?"plane":"depth")<<" shadow="<<m_ShadowMode
      <<" yaw="<<m_CameraYaw<<" pitch="<<m_CameraPitch<<" distance="<<m_CameraDistance;
    m_Renderer->StartAoTiming(path,warmup,samples,metadata.str());m_AoTimingActive=true;
}

void VulkanContext::SetVaryingAoSampling(bool enabled){if(m_ScenePrepass)m_ScenePrepass->SetVaryingSampling(enabled);}
void VulkanContext::SetTemporalAo(bool enabled){
    if(m_ReflectionMovingVertices && enabled){
        std::cout<<"[Temporal AO] unavailable in rigid reflection experiment: primary vertex motion is not supplied"<<std::endl;
        return;
    }
    if(!m_ScenePrepass || m_ScenePrepass->TemporalEnabled()==enabled)return;
    m_Renderer->WaitForFrame();
    m_ScenePrepass->SetTemporalAo(enabled);
    m_CommandManager->Refresh();
}
void VulkanContext::ResetMotionHistory(){
    if(m_Taa)m_Taa->Reset();
    if(m_ScenePrepass)m_ScenePrepass->ResetMotionHistory();
    if(m_RoughFilter)m_RoughFilter->ResetHistory();
}
void VulkanContext::SetMotionTestOffset(float offset){
    m_Renderer->WaitForFrame();InstanceData instance;
    m_InstanceBuffer->DownloadData(&instance,sizeof(instance));
    if(!m_MotionTestInitialized){m_MotionTestBase=instance.model;m_MotionTestInitialized=true;}
    instance.model=glm::translate(glm::mat4(1),glm::vec3(offset,0,0))*m_MotionTestBase;
    m_InstanceBuffer->UploadData(&instance,sizeof(instance));
}

void VulkanContext::SetAoBoxOffset(float offset){
    if(m_InstanceBuffer->GetSize()!=2*sizeof(InstanceData))throw std::runtime_error("AO box scene requires exactly two instances");
    m_Renderer->WaitForFrame();
    InstanceData instances[2];m_InstanceBuffer->DownloadData(instances,sizeof(instances));
    instances[1].model=glm::translate(glm::mat4(1),glm::vec3(offset,0,0));
    m_InstanceBuffer->UploadData(instances,sizeof(instances));
}

void VulkanContext::SetAoHistoryView(int mode){
    if(mode<0||mode>2)throw std::runtime_error("Invalid AO history view");
    if(m_ScenePrepass->TemporalDebug()==mode)return;
    m_Renderer->WaitForFrame();
    m_ScenePrepass->SetTemporalDebug(mode);
    m_CommandManager->Refresh();
}

void VulkanContext::SetAdaptiveAo(bool enabled){m_ScenePrepass->SetAdaptiveAo(enabled);}

void VulkanContext::SetAnimationClip(const std::string& name){
    if(!m_AnimationRig)throw std::runtime_error("No animated scene loaded");
    for(size_t i=0;i<m_AnimationRig->clips.size();++i)if(m_AnimationRig->clips[i].name==name){m_AnimationControls.Select(i);m_AnimationClip=i;return;}
    throw std::runtime_error("Animation clip not found: "+name);
}
void VulkanContext::SetDualQuaternionSkinning(bool enabled){
    if(!m_Skinning)throw std::runtime_error("No animated scene loaded");
    m_AnimationControls.Activate(enabled?AnimationControls::Dual:AnimationControls::Linear);
}
void VulkanContext::SetSurfaceSkinningNormals(bool enabled){
    if(!m_Skinning)throw std::runtime_error("No animated scene loaded");
    m_AnimationControls.Activate(enabled?AnimationControls::Surface:AnimationControls::Authored);
}
void VulkanContext::SetRayReflections(bool enabled,int debug){
    if(!m_Reflections)throw std::runtime_error("No Ray Query scene loaded");
    if(debug<0||debug>2)throw std::runtime_error("Ray view must be 0..2");
    m_Reflections->SetEnabled(enabled);m_Reflections->SetDebug(debug);
    std::cout << "[Ray Reflections] " << (enabled?"ON":"OFF")
              << " view=" << debug << " | F11 toggles reflections, F10 changes view" << std::endl;
}
bool VulkanContext::AnimationPointer(double x,double y,int action){
    if(!m_AnimationPanel)return false;
    if(m_CharacterControl){
        auto& panel=m_PoseControls;
        if(action==GLFW_RELEASE){const bool consumed=panel.dragging>=0;panel.dragging=-1;return consumed;}
        int w,h;glfwGetWindowSize(m_Window.GetHandle(),&w,&h);const float scale=PoseControls::Scale(w,h);
        const float px=float((x-12)/scale),py=float((y-12)/scale);
        if(action==GLFW_REPEAT){if(!panel.Drag(px))return false;ApplyPosture();return true;}
        if(!panel.Contains(px,py))return false;
        try{
            const auto command=panel.Press(px,py);
            if(command==PoseControls::Pause)m_AnimationControls.playing=!m_AnimationControls.playing;
            if(command==PoseControls::Defaults){panel.settings=PoseSettings{};panel.custom=true;panel.status="DEFAULTS RESTORED";}
            if(command==PoseControls::Compare){panel.custom=!panel.custom;panel.status=panel.custom?"CUSTOM POSE":"BASELINE POSE";}
            if(command==PoseControls::Stand){m_AnimationControls.playing=false;m_CharacterControl->FitStandingPose();panel.status="STANCE APPLIED - PAUSED";m_AnimationControls.discontinuity=true;}
            if(command==PoseControls::Reach){panel.custom=true;panel.settings.autoReach=!panel.settings.autoReach;panel.status=panel.settings.autoReach?"AUTO REACH ON":"MANUAL - CHECK CONTACT";}
            if(command==PoseControls::Save){panel.settings.Save(panel.configPath);panel.status="CONFIG SAVED";}
            if(command==PoseControls::Load){panel.settings=PoseSettings::Load(panel.configPath);panel.custom=true;panel.status="CONFIG LOADED";}
            if(panel.dragging>=0){panel.custom=true;panel.status="WIDTH NEXT STEP";}
            if((command!=PoseControls::None && command!=PoseControls::Pause && command!=PoseControls::Save) || panel.dragging>=0)ApplyPosture();
        }catch(const std::exception& error){panel.status="CONFIG ERROR";std::cerr<<"[Posture] "<<error.what()<<std::endl;}
        return true;
    }
    auto& c=m_AnimationControls;
    if(action==GLFW_RELEASE){bool consumed=c.scrubbing;c.scrubbing=false;return consumed;}
    int w,h;glfwGetWindowSize(m_Window.GetHandle(),&w,&h);float s=AnimationPanel::Scale(w,h);
    float px=float((x-12)/s),py=float((y-12)/s);
    if(action==GLFW_REPEAT)return c.Drag(px);
    return c.Press(px,py);
}

void VulkanContext::SetMirrorStyles(bool enabled){if(m_Reflections && m_Reflections->Stylized()!=enabled){m_Reflections->SetStylized(enabled);if(m_RoughFilter)m_RoughFilter->ResetHistory();if(m_Taa)m_Taa->Reset();}}

void VulkanContext::SetReflectionDenoise(bool enabled){
    if(m_Reflections)m_Reflections->SetFiltered(enabled);
    if(m_RoughFilter)std::cout<<"[Reflection Spatial] "<<(enabled?"ON":"OFF")<<" [B]"<<std::endl;
}

void VulkanContext::SetReflectionHitGuidance(bool enabled){
    if(m_RoughFilter){m_RoughFilter->SetHitGuidance(enabled);std::cout<<"[Reflection Hit Guidance] "<<(enabled?"ON":"OFF")<<" [N]"<<std::endl;}
}

void VulkanContext::ConfigureReflectionSampling(int samples,const std::string& dumpPath,bool furnace){
    if(m_RoughFilter){
        m_RoughFilter->SetSamples(samples);m_RoughFilter->SetDumpPath(dumpPath);m_RoughFilter->SetFurnace(furnace);
        std::cout<<"[Reflection Sampling] spp="<<samples<<" furnace="<<furnace<<" BRDF=GGX-Smith-correlated-Schlick denominator=all_samples receiver_Fresnel=once"<<std::endl;
    }
}

void VulkanContext::SetReflectionDisplay(int mode){
    if(mode<0 || mode>10)throw std::runtime_error("Reflection display must be 0..10");
    if(m_RoughFilter)m_RoughFilter->SetDisplay(mode);
    if(m_Reflections)m_Reflections->SetPresentation(mode);
    if(m_WorkbenchState)m_WorkbenchState->reflectionDisplay=mode;
}
void VulkanContext::SetReflectionAdaptiveTemporal(bool enabled){
    if(m_RoughFilter && m_RoughFilter->AdaptiveTemporal()!=enabled){
        m_Renderer->WaitForFrame();m_RoughFilter->SetAdaptiveTemporal(enabled);m_CommandManager->Refresh();
    }
}
void VulkanContext::SetReflectionAdaptive(bool enabled){
    if(m_RoughFilter && m_RoughFilter->Adaptive()!=enabled){
        m_Renderer->WaitForFrame();m_RoughFilter->SetAdaptive(enabled);m_CommandManager->Refresh();
    }
}
void VulkanContext::SetReflectionReprojection(bool enabled){
    if(m_RoughFilter)m_RoughFilter->SetReprojection(enabled);
}
void VulkanContext::SetReflectionTemporal(bool enabled){
    if(m_WorkbenchState)m_WorkbenchState->reflectionTemporal=enabled;
    if(m_RoughFilter){m_RoughFilter->SetTemporal(enabled);std::cout<<"[Reflection Temporal] "<<(enabled?"ON":"OFF")<<" mode="<<(m_RoughFilter->Reprojection()?"motion":"static")<<" [Q]"<<std::endl;}
}

void VulkanContext::SetAuthoredWalking(bool enabled){
    if(!m_CharacterControl)return;
    m_CharacterControl->SetAuthoredWalking(enabled);m_AnimationControls.discontinuity=true;
}
void VulkanContext::StartStairCourse(bool ik){if(m_CharacterControl){m_CharacterControl->StartStairs(ik);m_AnimationControls.playing=true;m_AnimationControls.discontinuity=true;ResetWorkbenchCamera();}}
void VulkanContext::StartManualStairCourse(bool ik){if(m_CharacterControl){m_CharacterControl->StartManualStairs(ik);m_AnimationControls.playing=true;m_AnimationControls.discontinuity=true;ResetWorkbenchCamera();}}
void VulkanContext::StartContinuousStairCourse(bool ik,bool terrain){if(m_CharacterControl){if(terrain)m_CharacterControl->StartTerrainWalking(ik);else m_CharacterControl->StartContinuousStairs(ik);m_AnimationControls.playing=true;m_AnimationControls.discontinuity=true;ResetWorkbenchCamera();}}
void VulkanContext::SetStairToeOff(bool enabled){
    if(!m_CharacterControl)return;
    m_CharacterControl->SetStairToeOff(enabled);m_AnimationControls.playing=false;m_AnimationControls.discontinuity=true;
}
void VulkanContext::SeekStairCourse(float seconds){
    if(!m_CharacterControl)return;
    m_CharacterControl->SeekStairs(seconds);
    if(m_WorkbenchState && m_WorkbenchState->scene==5)m_WorkbenchState->stairInspectStep=std::clamp(int(std::max(0.f,seconds-StairCourse::Delay)/StairCourse::StepSeconds),0,StairCourse::Count);
    m_AnimationControls.playing=false;m_AnimationControls.discontinuity=true;
}
void VulkanContext::SetMotionReviewView(bool stairs,int view,bool navigation){
    if(!m_CharacterControl)return;
    const bool continuous=stairs && m_CharacterControl->Current().stairTravel.enabled;
    const auto target=glm::vec3(m_CharacterPlacement*glm::vec4(navigation?1.5f:continuous?1.5f:stairs?.95f:m_CharacterControl->Current().sourcePreview?0.f:2.6f,1.2f,0,1));
    const float yaw=glm::radians(view==1?180.f:view==2?45.f:-90.f),pitch=glm::radians(navigation?30.f:view==0?5.f:view==2?25.f:12.f),distance=navigation?18.f:continuous?11.5f:stairs?6.5f:7.2f;
    if(m_FixedMotionReview && m_CameraYaw==yaw && m_CameraPitch==pitch && m_CameraDistance==distance && m_CameraTarget==target && m_ControlDebug)return;
    m_FixedMotionReview=true;m_CameraYaw=yaw;m_CameraPitch=pitch;m_CameraDistance=distance;m_CameraTarget=target;
    m_ControlDebug=true;ResetMotionHistory();
}
void VulkanContext::SetStairInspectionView(bool side){
    m_FixedMotionReview=false;
    if(!m_CharacterControl || (!m_CharacterControl->Current().stairs && !m_CharacterControl->Current().stairTravel.enabled))return;
    const bool continuous=m_CharacterControl->Current().stairTravel.enabled;
    if(side){m_CameraYaw=glm::radians(-90.f);m_CameraPitch=glm::radians(5.f);m_CameraDistance=continuous?11.5f:5.8f;m_CameraTarget={continuous?1.5f:0,1.1f,0};}
    else{m_CameraTarget={0,.55f,0};ResetWorkbenchCamera();}
    ResetMotionHistory();
}
void VulkanContext::StartCharacterRoute(bool footLock,double startTime){
    if(!m_CharacterControl)return;
    if(!std::isfinite(startTime) || startTime<0 || startTime>CharacterLocomotion::RouteDuration)throw std::runtime_error("Invalid replay warmup time");
    m_CharacterControl->StartRoute(footLock);
    const int steps=int(std::ceil(startTime*120));for(int i=0;i<steps;++i)m_CharacterControl->Update(float(startTime/steps),{});m_AnimationControls.playing=true;m_AnimationControls.discontinuity=true;ResetWorkbenchCamera();
}
void VulkanContext::StopCharacterRoute(){
    if(m_CharacterControl)m_CharacterControl->StopRoute();m_ControlTestOverride=false;m_ControlTestInput={};
}
void VulkanContext::SetAuthoredFootLock(bool enabled){
    if(m_CharacterControl){m_CharacterControl->SetAuthoredFootLock(enabled);m_AnimationControls.discontinuity=true;}
}
void VulkanContext::SetPhaseStopping(bool enabled){if(m_CharacterControl){m_CharacterControl->SetPhaseStopping(enabled);m_AnimationControls.discontinuity=true;}}
void VulkanContext::SetGatherFeet(bool enabled){if(m_CharacterControl){m_CharacterControl->SetGatherFeet(enabled);m_AnimationControls.discontinuity=true;}}
void VulkanContext::SetStopCorrectionLimits(float ankle,float degrees){if(m_CharacterControl){m_CharacterControl->SetStopCorrectionLimits(ankle,degrees);m_AnimationControls.discontinuity=true;}}
void VulkanContext::SetContactGround(float offset){if(m_CharacterControl){m_CharacterControl->SetContactGround(offset);if(m_CharacterControl->Current().authoredFootLock)m_AnimationControls.discontinuity=true;}}
void VulkanContext::SetContactWindow(size_t side,float start,float end){if(m_CharacterControl){m_CharacterControl->SetContactWindow(side,start,end);if(m_CharacterControl->Current().authoredFootLock)m_AnimationControls.discontinuity=true;}}
void VulkanContext::SetContactLabels(bool enabled){if(m_CharacterControl){const bool locking=m_CharacterControl->Current().authoredFootLock;m_CharacterControl->SetContactLabels(enabled);if(locking && !enabled)m_AnimationControls.discontinuity=true;}}
std::array<glm::vec3,2> VulkanContext::CharacterFootScreen() const{
    std::array<glm::vec3,2> result{};if(!m_CharacterControl)return result;
    int width,height;glfwGetWindowSize(m_Window.GetHandle(),&width,&height);
    auto feet=m_CharacterControl->AuthoredFeet();
    if(m_CharacterControl->Current().authoredFootLock)for(size_t i=0;i<2;++i){const auto& lock=m_CharacterControl->Current().locks[i];if(lock.valid && lock.weight>.01f)feet[i]=lock.anchor;}
    for(size_t i=0;i<2;++i){const auto clip=m_CharacterDebugVP*glm::vec4(feet[i],1);if(clip.w<=0)continue;
        const auto ndc=glm::vec3(clip)/clip.w;
        if(std::abs(ndc.x)>1 || std::abs(ndc.y)>1 || ndc.z<0 || ndc.z>1)continue;
        result[i]={(ndc.x*.5f+.5f)*width,(ndc.y*.5f+.5f)*height,1};
    }
    return result;
}
void VulkanContext::SetWalkLoopRange(float start,float end){
    if(!m_CharacterControl)return;
    m_CharacterControl->SetLoopRange(start,end);m_AnimationControls.discontinuity=true;
}
void VulkanContext::SetWalkLoopPreview(bool enabled){
    if(!m_CharacterControl)return;
    m_CharacterControl->SetLoopPreview(enabled);m_AnimationControls.discontinuity=true;
}
void VulkanContext::StartWalkSourcePreview(){
    if(!m_CharacterControl)return;
    m_CharacterControl->StartSourcePreview();m_AnimationControls.playing=true;m_AnimationControls.speed=1;m_AnimationControls.discontinuity=true;
    SetDualQuaternionSkinning(false);
    ResetWorkbenchCamera();
}
void VulkanContext::SeekWalkLoop(float time){
    if(!m_CharacterControl)return;
    m_AnimationControls.playing=false;m_CharacterControl->SeekWalk(time);m_AnimationControls.discontinuity=true;
}
void VulkanContext::FitWalkStride(){if(m_CharacterControl)m_CharacterControl->CalibrateWalkStride();}
void VulkanContext::SetWalkReferenceSpeed(float speed){
    if(m_CharacterControl)m_CharacterControl->SetReferenceSpeed(speed);
}
void VulkanContext::ResetCharacterControl(){
    if(!m_CharacterControl)return;
    m_CharacterControl->Reset();m_AnimationControls.discontinuity=true;
}

void VulkanContext::SetLegIkEnabled(bool enabled){
    if(!m_LegIk)throw std::runtime_error("No leg IK demo loaded");
    if(m_LegIkEnabled!=enabled){m_LegIkEnabled=enabled;m_AnimationControls.discontinuity=true;}
    std::cout<<"[Leg IK] "<<(enabled?"ON":"OFF")<<" [Y] sole target / contact ring / leg chain"<<std::endl;
}

void VulkanContext::AdvanceAnimation(double seconds){
    if(!m_AnimationRig)return;
    if(!m_CharacterControl){m_AnimationControls.Advance(seconds);return;}
    if(!m_AnimationControls.playing)return;
    glm::vec3 direction(0);
    auto window=m_Window.GetHandle();
    if(m_ControlTestOverride)direction=m_ControlTestInput;
    else if(glfwGetWindowAttrib(window,GLFW_FOCUSED) && (!m_Workbench || !m_Workbench->CapturesKeyboard())){
        const float horizontal=float(glfwGetKey(window,GLFW_KEY_RIGHT)==GLFW_PRESS)-float(glfwGetKey(window,GLFW_KEY_LEFT)==GLFW_PRESS);
        const float vertical=float(glfwGetKey(window,GLFW_KEY_UP)==GLFW_PRESS)-float(glfwGetKey(window,GLFW_KEY_DOWN)==GLFW_PRESS);
        const glm::vec3 forward(-std::sin(m_CameraYaw),0,-std::cos(m_CameraYaw));
        const auto right=glm::cross(forward,glm::vec3(0,1,0));
        direction=(m_CharacterControl->Current().manualStairs && !m_CharacterControl->Current().stairTravel.enabled)?glm::vec3(vertical,0,horizontal):glm::inverse(glm::mat3(m_CharacterPlacement))*(forward*vertical+right*horizontal);
    }
    m_CharacterControl->Update(float(seconds*m_AnimationControls.speed),direction,m_LegIkEnabled);
}

void VulkanContext::ApplyPosture(){
    if(!m_CharacterControl)return;
    m_CharacterControl->SetPoseSettings(m_PoseControls.Effective());
    if(m_PoseControls.dragging==PoseSettings::Width)m_PoseControls.status=(m_CharacterControl->Current().active<0 && m_CharacterControl->Current().speed<.001f)?"STANDING WIDTH APPLIED":"WIDTH NEXT STEP OR STAND";
    m_AnimationControls.discontinuity=true;
}
void VulkanContext::RunPosePanelTest(int frame){
    int w,h;glfwGetWindowSize(m_Window.GetHandle(),&w,&h);const float scale=PoseControls::Scale(w,h);
    const auto click=[&](float x,float y){AnimationPointer(12+x*scale,12+y*scale,GLFW_PRESS);AnimationPointer(12+x*scale,12+y*scale,GLFW_RELEASE);};
    const auto slider=[&](int row,float fraction){
        const float y=PoseControls::RowTop+row*PoseControls::RowHeight+24;
        AnimationPointer(12+162*scale,12+y*scale,GLFW_PRESS);
        AnimationPointer(12+(12+300*fraction)*scale,12+y*scale,GLFW_REPEAT);
        AnimationPointer(12+(12+300*fraction)*scale,12+y*scale,GLFW_RELEASE);
    };
    if(frame==18)click(40,54);
    if(frame==19)slider(PoseSettings::Drop,0);
    if(frame==20)slider(PoseSettings::Support,.9f);
    if(frame==21)slider(PoseSettings::Lean,.85f);
    if(frame==22)slider(PoseSettings::Knee,.95f);
    if(frame==23)slider(PoseSettings::Width,.47058824f);
    if(frame==24)slider(PoseSettings::Arm,.9f);
    if(frame==25)slider(PoseSettings::Elbow,.65f);
    if(frame==26)click(250,54);
    if(frame==27)click(250,54);
    if(frame==28)click(250,PoseControls::ActionTop+12);
    if(frame==29)click(250,PoseControls::ActionTop+12);
    if(frame==30)click(40,PoseControls::ActionTop+12);
    if(frame==31)click(150,54);
    if(frame==32)click(150,PoseControls::ActionTop+12);
    if(frame==33){m_PoseControls.visible=false;m_PoseControls.dragging=-1;}
    if(frame==34)m_PoseControls.visible=true;
    if(frame==35)click(40,54);
    if(frame==36)slider(PoseSettings::Heel,.8f);
    if(frame==37)slider(PoseSettings::Toe,.8f);
    if(frame==38)slider(PoseSettings::RollTime,.5f);
    if(frame==39)click(160,PoseControls::ActionTop+44);
    if(frame==40)slider(PoseSettings::HipForward,1.f/3.f);
    if(frame==41)slider(PoseSettings::RestTilt,.3f);
    if(frame==42)slider(PoseSettings::HipForward,2.f/3.f);
    if(frame==43)slider(PoseSettings::RestTilt,23.f/30.f);
    if(frame==44)click(150,54);
    if(frame==45)click(160,PoseControls::ActionTop+44);
}

void VulkanContext::SetRayGatherAll(bool enabled)
{
    if (!m_Reflections) return;
    m_Renderer->WaitForFrame();
    m_Reflections->SetGatherAll(enabled);
    m_CommandManager->Refresh();
}

void VulkanContext::ConfigureFixedRayPose(bool reuseUpdates)
{
    if (!m_AnimationRig || !m_Reflections || !m_Reflections->Dynamic())
        throw std::runtime_error("Fixed ray pose requires an animated Ray Query scene");
    m_AnimationControls.playing = false;
    m_AnimationControls.visible = false;
    m_PointLightAnimationEnabled = false;
    m_ReuseRayAfterSubmission = reuseUpdates;
    m_AoTimingActive = true; // Lock input and reject resize during this controlled experiment.
}

void VulkanContext::SetRayBlasRebuild(bool enabled)
{
    if (!m_Reflections || m_Reflections->RebuildBlas()==enabled) return;
    m_Renderer->WaitForFrame();
    m_Reflections->SetRebuildBlas(enabled);
    m_CommandManager->Refresh();
}

VulkanContext::RayAsReport VulkanContext::GetRayAsReport() const
{
    RayAsReport r;
    if(!m_Reflections)return r;
    r.available=true;r.dynamic=m_Reflections->Dynamic();r.updates=m_Reflections->UpdatesEnabled();
    r.rebuild=m_Reflections->RebuildBlas();r.split=m_Reflections->SplitBlas();r.revision=m_Reflections->OperationRevision();
    const auto& t=m_Renderer->LastTiming();const auto& op=t.rayOperation;
    r.timingValid=m_Renderer->HasTiming() && r.updates && op.updates && op.revision==r.revision && op.rebuild==r.rebuild && op.split==r.split;
    if(r.timingValid){r.blasMs=t.blasUpdateMs;r.tlasMs=t.tlasUpdateMs;r.totalMs=t.totalGpuMs;}
    return r;
}

VulkanContext::LightControls VulkanContext::GetLightControls() const
{
    LightControls c;c.enabled=m_PointLightEnabled;c.orbit=m_PointLightAnimationEnabled && !m_ManualPointLightControl;
    c.environment=m_EnableEnvironmentLighting;c.position=m_ManualPointLightPosition;
    c.intensity=m_PointLightIntensity;c.softness=m_ShadowSoftness;
    c.mirrorSoftShadows=m_MirrorSoftShadows;c.mirrorShadowPreview=m_MirrorShadowPreview;
    c.mirrorShadowRadius=m_MirrorShadowRadius;c.mirrorShadowSamples=m_MirrorShadowSamples;return c;
}
void VulkanContext::SetLightControls(const LightControls& c)
{
    if(!std::isfinite(c.position.x) || !std::isfinite(c.position.y) || !std::isfinite(c.position.z) || !std::isfinite(c.intensity) || !std::isfinite(c.softness) || !std::isfinite(c.mirrorShadowRadius))
        throw std::runtime_error("Nonfinite light controls");
    m_PointLightEnabled=c.enabled;m_EnableEnvironmentLighting=c.environment;
    m_PointLightAnimationEnabled=c.orbit;m_ManualPointLightControl=!c.orbit;
    m_ManualPointLightPosition=glm::clamp(c.position,glm::vec3(-6,.2f,-6),glm::vec3(6,7,6));
    m_PointLightIntensity=glm::clamp(c.intensity,0.f,30.f);m_ShadowSoftness=glm::clamp(c.softness,1.f,32.f);
    m_MirrorSoftShadows=c.mirrorSoftShadows;m_MirrorShadowPreview=c.mirrorShadowPreview;
    m_MirrorShadowRadius=glm::clamp(c.mirrorShadowRadius,0.f,1.f);m_MirrorShadowSamples=std::clamp(c.mirrorShadowSamples,1,32);
}
void VulkanContext::ResetLightControls()
{
    LightControls defaults;defaults.orbit=false;
    m_PointLightAngle=0;SetLightControls(defaults);
}

MirrorStyles::Library VulkanContext::GetMirrorPresets() const {return m_Reflections?m_Reflections->MirrorPresets():MirrorStyles::Library{};}
void VulkanContext::SetMirrorPresets(const MirrorStyles::Library& presets){
    if(!m_Reflections)throw std::runtime_error("No ray mirrors in this scene");
    m_Renderer->WaitForFrame();m_Reflections->SetMirrorPresets(presets);m_Reflections->Update();
    if(m_RoughFilter)m_RoughFilter->ResetHistory();if(m_Taa)m_Taa->Reset();
}
void VulkanContext::SaveMirrorPresets(const std::string& path) const {
    if(!m_Reflections || path.empty())throw std::runtime_error("Choose a preset file and a mirror scene");
    std::ostringstream text;MirrorStyles::Write(text,m_Reflections->MirrorPresets());
    const std::filesystem::path file(path);if(file.has_parent_path())std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file,std::ios::binary|std::ios::trunc);out<<text.str();out.flush();if(!out)throw std::runtime_error("Cannot save mirror preset file");
}
void VulkanContext::LoadMirrorPresets(const std::string& path){
    std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("Cannot open mirror preset file");
    const auto parsed=MirrorStyles::Read(in);SetMirrorPresets(parsed);
}

void VulkanContext::StartRayTiming(const std::string& path, int warmup, int samples)
{
    const auto& properties = m_PhysicalDevice->GetProperties();
    std::ostringstream metadata;
    metadata << "device=" << properties.deviceName << " driverRaw=" << properties.driverVersion
        << " width=" << Extent().width << " height=" << Extent().height
        << " reflections=" << m_Reflections->Enabled() << " stylized=" << m_Reflections->Stylized()
        << " skinningDeltaMemory=" << (m_Skinning && m_Skinning->DeviceLocalDelta() ? "device" : "host")
        << " skinningInputMemory=" << (m_Skinning && m_Skinning->DeviceLocalInput() ? "device" : "host")
        << " skinningMemory=" << (m_Skinning && m_Skinning->DeviceLocalOutput() ? "device" : "host")
        << " triangleMemory=" << (m_Reflections->DeviceLocalTriangles() ? "device" : "host")
        << " blas=" << (m_Reflections->SplitBlas() ? "split" : "combined")
        << " blasOperation=" << (m_Reflections->RebuildBlas() ? "rebuild" : "refit")
        << " gather=" << (m_Reflections->GatherAll() ? "all" : "dynamic") << " gatherTriangles=" << m_Reflections->GatherCount()
        << " dynamicAS=" << m_Reflections->Dynamic()
        << " updateMode=" << (m_ReuseRayAfterSubmission ? "reuse" : "every-frame")
        << " animationPlaying=" << m_AnimationControls.playing << " animationTime=" << m_AnimationControls.time
        << " animationStep=1/60 light=frozen timingSchema=2"
        << " aoMode=" << (m_ScenePrepass ? m_ScenePrepass->Mode() : 0)
        << " aoScale=" << (m_HalfAo ? "half" : "full")
        << " aoTemporal=" << (m_ScenePrepass && m_ScenePrepass->TemporalEnabled())
        << " aoSamples=" << (m_ScenePrepass ? int(m_ScenePrepass->AoSettings().z) : 0)
        << " shadow=" << m_ShadowMode << " roughReflections=" << bool(m_RoughFilter);
    m_Renderer->StartAoTiming(path, warmup, samples, metadata.str(), true);
    m_AoTimingActive = true;
}

void VulkanContext::EnableWorkbench(std::shared_ptr<WorkbenchState> state) {
    m_Renderer->WaitForFrame();
    m_WorkbenchState=std::move(state);
    m_AnimationControls.visible=false;
    m_PoseControls.visible=false;
    if(m_CharacterControl && m_WorkbenchState->scene>=4){
        SetAuthoredWalking(m_WorkbenchState->authoredWalk);
        if(m_WorkbenchState->authoredWalk){
            const auto& preset=GetShowcase(m_WorkbenchState->scene);SetWalkLoopRange(preset.walkLoopStart,preset.walkLoopEnd);
            if(m_WorkbenchState->scene==4){SetAuthoredFootLock(false);SetPhaseStopping(true);SetDualQuaternionSkinning(false);}
        }
    }
    if(m_CharacterControl && m_WorkbenchState->scene==5)StartContinuousStairCourse(m_WorkbenchState->stairIK);
    m_Workbench=std::make_unique<Workbench>(m_Window.GetHandle(),m_Instance,*m_PhysicalDevice,
        *m_LogicalDevice,*m_Swapchain,m_WorkbenchState);
    m_Renderer->SetWorkbench(m_Workbench.get());
    m_Renderer->SetQuiet(true);
}
void VulkanContext::ResetWorkbenchCamera() {
    if(m_FixedMotionReview)return;
    const auto& preset=GetShowcase(m_WorkbenchState?m_WorkbenchState->scene:0);
    m_CameraYaw=glm::radians(preset.yaw);
    m_CameraPitch=glm::radians(preset.pitch);
    m_CameraDistance=m_DefaultCameraDistance;
    if(m_CharacterControl && m_CharacterControl->Current().stairTravel.enabled){m_CameraTarget=glm::vec3(m_CharacterPlacement*glm::vec4(1.5f,1.2f,0,1));m_CameraDistance=11.5f;}
    ResetMotionHistory();
    m_IsDragging=false;
}

VisibilityReport VulkanContext::GetVisibilityReport() const {
    VisibilityReport report;
    if(!m_GpuCulling) return report;
    report.available=true; report.completed=m_GpuCulling->HasCompletedStatistics();
    report.frustumEnabled=m_GpuCulling->CompletedFrustumEnabled();
    report.occlusionEnabled=m_GpuCulling->CompletedOcclusionEnabled();
    const auto& layout=m_GpuCulling->Layout();
    report.drawCommands=uint32_t(layout.commands.size());
    if(report.completed) {
        report.counts=MakeVisibilityCounts(m_GpuCulling->TotalCount(),m_GpuCulling->FrustumCount(),
            m_GpuCulling->VisibleCount(),m_GpuCulling->OccludedCount());
        for(size_t i=0;i<layout.batches.size();++i) {
            const auto& counts=m_GpuCulling->BatchStatistics()[i];
            report.groups.push_back({layout.names[i],MakeVisibilityCounts(layout.batches[i].instances.y,
                counts.frustum,counts.visible,counts.occluded)});
        }
    } else report.counts.total=m_GpuCulling->TotalCount();
    if(m_HiZInspector) {
        report.inspectorEnabled=m_HiZInspector->Enabled();
        report.selectedGroup=m_HiZInspector->Group(); report.selectedInstance=m_HiZInspector->Selection();
        report.selectedGroupSize=int(layout.batches.at(report.selectedGroup).instances.y);
        report.previewMip=m_HiZInspector->Mip(); report.mipLevels=int(m_HiZ->Levels());
        report.inspectorStatus=m_HiZInspector->Status();
    }
    return report;
}
void VulkanContext::UpdateWorkbenchInspectorRegion() {
    if(!m_Workbench || !m_HiZInspector) return;
    int width=0,height=0; glfwGetWindowSize(m_Window.GetHandle(),&width,&height);
    if(width<=0 || height<=0) return;
    const auto viewport=Workbench::Viewport(width,height);
    const float sx=float(Extent().width)/width, sy=float(Extent().height)/height;
    const float scale=std::min({1.f,(viewport.z-24)/420.f,(viewport.w-24)/408.f});
    m_HiZInspector->SetPanelRegion({(viewport.x+12)*sx,(viewport.y+12)*sy,
        std::max(.1f,scale)*std::min(sx,sy),0});
}
void VulkanContext::ConfigureVisibilityInspector(bool enabled,int group,int instance,int mip) {
    if(!m_HiZInspector) {
        if(enabled) throw std::runtime_error("Visibility inspector requires the GPU visibility showcase");
        return;
    }
    m_Renderer->WaitForFrame();
    m_HiZInspector->SetEnabled(enabled);
    if(enabled) {
        m_HiZInspector->SelectGroup(group);
        if(instance>=0) m_HiZInspector->Select(instance);
        m_HiZInspector->SetMip(mip);
        UpdateWorkbenchInspectorRegion();
        // UI actions happen after the ordinary uniform update. Populate the
        // first query now so enabling never renders an uninitialized preview.
        m_HiZInspector->Update(m_FrozenCamera,m_CullingEnabled,m_OcclusionEnabled,m_VerifyCulling);
    }
    m_CommandManager->SetInspectorEnabled(enabled);
}

RoughReflectionReport VulkanContext::GetRoughReflectionReport() const {
    RoughReflectionReport report;
    if(!m_RoughFilter || !m_Reflections) return report;
    report.boundaryFilter=m_RoughFilter->BoundaryFilter();
    report.varianceFilter=m_RoughFilter->VarianceEnabled();report.varianceStrength=m_RoughFilter->VarianceStrength();report.varianceFloor=m_RoughFilter->VarianceFloor();
    report.historyFrames=m_RoughFilter->HistoryFrames();report.historyStatus=m_RoughFilter->HistoryResetReason();
    report.varianceNoiseAware=m_RoughFilter->VarianceNoiseAware();
    report.available=true; report.enabled=m_Reflections->Enabled(); report.filtered=m_Reflections->Filtered();
    report.temporal=m_RoughFilter->TemporalEnabled(); report.samples=m_RoughFilter->Samples();
    report.policy=!m_RoughFilter->Adaptive()?0:m_RoughFilter->AdaptiveTemporal()?2:1;
    report.timedPolicy=m_RoughTimedPolicy;report.timedSamples=m_RoughTimedSamples;report.timingTag=m_RoughTimingTag;
    report.reprojection=m_RoughFilter->Reprojection();report.display=m_RoughFilter->Display();
    report.hitReprojection=m_RoughFilter->HitReprojection();report.historyBilinear=m_RoughFilter->HistoryBilinear();report.supportPolicy=m_RoughFilter->HistorySupport();
    report.timingValid=m_Renderer->HasTiming();
    if(report.timingValid) {
        const auto& timing=m_Renderer->LastTiming();
        report.traceMs=timing.reflectionTraceMs; report.spatialMs=timing.reflectionFilterMs;
        report.temporalMs=timing.reflectionTemporalMs; report.totalMs=timing.totalGpuMs;
    }
    return report;
}

void VulkanContext::SetReflectionObjectOffset(float offset){
    if(!m_ReflectionMovingVertices || !std::isfinite(offset))throw std::runtime_error("Object offset requires the reflection motion scene and a finite value");
    m_Renderer->WaitForFrame();
    for(uint32_t i=0;i<m_ReflectionMovingVertices;++i)
        m_ReflectionCurrentVertices[i].position[0]=m_ReflectionBaseVertices[i].position[0]+offset;
    m_VertexBuffer->UploadData(m_ReflectionCurrentVertices.data(),m_ReflectionMovingVertices*sizeof(Vertex));
    if(m_RoughFilter)m_RoughFilter->SetRigidTranslation(glm::vec3(offset,0,0));
}
void VulkanContext::SetReflectionHitReprojection(bool enabled){
    if(enabled && !m_ReflectionMovingVertices && !(m_Skinning && m_RoughFilter))throw std::runtime_error("Hit reprojection requires rigid motion or a skinned rough-reflection scene");
    if(m_RoughFilter && m_RoughFilter->HitReprojection()!=enabled){
        m_RoughFilter->SetHitReprojection(enabled);
        std::cout<<"[Reflection Hit Motion] "<<(enabled?"ON":"OFF")<<(m_Skinning?" skinned surface":" rigid translation")<<" experiment [Y]"<<std::endl;
    }
}
void VulkanContext::SetReflectionBoundaryFilter(bool enabled){
    if(m_RoughFilter)m_RoughFilter->SetBoundaryFilter(enabled);
}
void VulkanContext::ConfigureReflectionVariance(bool enabled,float strength,float floor,bool noiseAware){
    if(!m_RoughFilter)return;
    const bool changed=m_RoughFilter->VarianceEnabled()!=enabled;
    m_RoughFilter->ConfigureVariance(enabled,strength,floor,noiseAware);
    if(changed){m_Renderer->WaitForFrame();m_CommandManager->Refresh();}
}

void VulkanContext::SetReflectionHistoryBilinear(bool enabled){
    if(enabled && !m_ReflectionMovingVertices && !(m_Skinning && m_RoughFilter))throw std::runtime_error("Bilinear hit history requires rigid motion or a skinned rough-reflection scene");
    if(m_RoughFilter && m_RoughFilter->HistoryBilinear()!=enabled){
        m_RoughFilter->SetHistoryBilinear(enabled);
        std::cout<<"[Reflection History Sampling] "<<(enabled?"bilinear":"nearest")<<" [F5]"<<std::endl;
    }
}

void VulkanContext::SetReflectionHistorySupport(int policy){
    if(policy< -1 || policy>1 || (policy>=0 && !m_ReflectionMovingVertices))throw std::runtime_error("Explicit support policy requires rigid experiment; expected auto/on/off");
    if(m_RoughFilter)m_RoughFilter->SetHistorySupport(policy);
}
void VulkanContext::SetReflectionFixedPhase(bool enabled){
    if(enabled && !m_ReflectionMovingVertices)throw std::runtime_error("Fixed reflection phase requires the rigid experiment");
    if(m_RoughFilter)m_RoughFilter->SetFixedPhase(enabled);
}

void VulkanContext::ConfigureTaa(bool enabled,bool jitter,const std::string& dump){
    if(!enabled && dump.empty())return;
    m_Renderer->WaitForFrame();
    if(!m_Taa){
        m_Taa=std::make_unique<FinalTaa>(*m_PhysicalDevice,*m_LogicalDevice,*m_Swapchain,m_ScenePrepass->MotionImage(),m_ScenePrepass->MotionView(),m_ScenePrepass->DepthView(),m_ScenePrepass->NormalView(),m_ScenePrepass->Sampler(),bool(m_Reflections),dump);
        m_ScenePrepass->SetMotionRequired(true);m_CommandManager->SetFinalTaa(m_Taa.get());
    }
    m_Taa->SetJitter(jitter);m_Taa->SetEnabled(enabled);
}
void VulkanContext::SetTaaEnabled(bool enabled){if(!m_Taa)throw std::runtime_error("TAA was not configured at startup");m_Taa->SetEnabled(enabled);ResetMotionHistory();}
