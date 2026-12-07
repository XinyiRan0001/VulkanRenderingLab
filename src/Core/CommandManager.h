#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "LogicalDevice.h"
#include "PhysicalDevice.h"
#include "Framebuffer.h"
#include "RenderPass.h"
#include "Swapchain.h"
#include "GraphicsPipeline.h"
#include "Buffer.h"
#include "DescriptorManager.h"
#include "MeshData.h"
#include "RenderObject.h"
#include "ShadowRenderPass.h"
#include "ShadowFramebuffer.h"
#include "ShadowPipeline.h"
#include "SkyboxPipeline.h"

#include <vector>
#include <array>
#include "GpuCulling.h"
#include "HiZ.h"
#include "ScenePrepass.h"
#include "GpuSkinning.h"
#include "AnimationPanel.h"
#include "RayQueryReflections.h"
#include "RoughReflectionFilter.h"
#include "FinalTaa.h"
#include "HiZInspector.h"
#include "FrustumDebug.h"

class CommandManager
{
    RoughReflectionFilter* m_RoughFilter=nullptr;
    FrustumDebug* m_LegIkOverlay=nullptr;
public:
    struct TimingRegion
    {
        const char* name;
        uint32_t startQuery;
        uint32_t endQuery;
    };
    inline static constexpr std::array<TimingRegion, 14> TimingRegions{{
        {"skinning", 18, 19}, {"as_update", 20, 21}, {"prepass", 8, 9},
        {"reflection_trace", 22, 23}, {"reflection_temporal", 26, 27}, {"reflection_filter", 24, 25},
        {"ssao", 10, 11}, {"blur", 12, 13}, {"resolve", 14, 15}, {"temporal", 16, 17},
        {"hiz", 6, 7}, {"culling", 4, 5}, {"shadow", 0, 1}, {"main", 2, 3}
    }};
    struct TimingSpan
    {
        double startMs = 0, endMs = 0;
        bool active = false;
    };
    struct GpuTimingResult
    {
        RayQueryReflections::SubmittedOperation rayOperation;
        double reflectionTraceMs = 0, reflectionFilterMs = 0, reflectionTemporalMs = 0;
        double skinningMs = 0;
        double accelerationUpdateMs = 0;
        double gatherMs = 0, blasUpdateMs = 0, tlasUpdateMs = 0;
        double prepassMs = 0.0;
        double ssaoMs = 0.0;
        double blurMs = 0.0;
        double resolveMs = 0.0;
        double temporalMs = 0.0;
        double hiZPassMs = 0.0;
        double cullingPassMs = 0.0;
        double shadowPassMs = 0.0;
        double mainPassMs = 0.0;
        double totalGpuMs = 0.0;
        std::array<TimingSpan, TimingRegions.size()> spans{};
    };

    CommandManager(
        const LogicalDevice& logicalDevice,
        const PhysicalDevice& physicalDevice,
        const Framebuffer& framebuffer,
        const RenderPass& renderPass,
        const Swapchain& swapchain,
        const GraphicsPipeline& graphicsPipeline,
        const SkyboxPipeline& skyboxPipeline,
        const ShadowRenderPass& shadowRenderPass,
        const ShadowFramebuffer& shadowFramebuffer,
        const ShadowPipeline& shadowPipeline,
        const Buffer& vertexBuffer,
        const Buffer& indexBuffer,
        const DescriptorManager& descriptorManager,
        const std::vector<SubMesh>& subMeshes,
        const std::vector<MaterialData>& materials,
        GpuCulling* culling = nullptr, HiZ* hiZ = nullptr, FrustumDebug* debug = nullptr, HiZInspector* inspector = nullptr, ScenePrepass* prepass = nullptr, VkImage mainDepth = VK_NULL_HANDLE, GpuSkinning* skinning=nullptr, AnimationPanel* animationPanel=nullptr, RayQueryReflections* reflections=nullptr, RoughReflectionFilter* roughFilter=nullptr, FrustumDebug* legIkOverlay=nullptr
    );
    ~CommandManager();

    CommandManager(const CommandManager&) = delete;
    CommandManager& operator=(const CommandManager&) = delete;

    VkCommandPool GetCommandPool() const
    {
        return m_CommandPool;
    }

    VkCommandBuffer GetCommandBuffer(uint32_t imageIndex) const
    {
        return m_CommandBuffers[imageIndex];
    }

    bool GetGpuTimingResult(
        GpuTimingResult& result
    ) const;

    void CaptureFrame(uint32_t imageIndex, const std::string& path) const;
    void SetSkyboxEnabled(bool enabled);
    void SetDrawOrder(const std::vector<uint32_t>& order);
    void Refresh(){RecordCommandBuffers();}
    void SetFinalTaa(FinalTaa* taa){m_Taa=taa;RecordCommandBuffers();}
    void SetPrepassEnabled(bool enabled, bool rawAo=false, int debugMode=0);
    void SetInspectorEnabled(bool enabled);
    void SetBenchmarkMode(int mode); // 0 direct, 1 frustum, 2 frustum + full Hi-Z


private:
    FinalTaa* m_Taa=nullptr;
    const LogicalDevice& m_LogicalDevice;
    const PhysicalDevice& m_PhysicalDevice;
    const Framebuffer& m_Framebuffer;
    const RenderPass& m_RenderPass;
    const Swapchain& m_Swapchain;
    const GraphicsPipeline& m_GraphicsPipeline;
    const SkyboxPipeline& m_SkyboxPipeline;
    const ShadowRenderPass& m_ShadowRenderPass;
    const ShadowFramebuffer& m_ShadowFramebuffer;
    const ShadowPipeline& m_ShadowPipeline;
    const Buffer& m_VertexBuffer;
    const Buffer& m_IndexBuffer;
    const DescriptorManager& m_DescriptorManager;

    GpuCulling* m_Culling = nullptr;
    HiZ* m_HiZ = nullptr;
    ScenePrepass* m_Prepass = nullptr;
    GpuSkinning* m_Skinning=nullptr;
    AnimationPanel* m_AnimationPanel=nullptr;
    RayQueryReflections* m_Reflections=nullptr;
    std::vector<uint32_t> m_DrawOrder;
    VkImage m_MainDepth = VK_NULL_HANDLE;
    bool m_PrepassEnabled = false, m_RawAoEnabled=false;
    int m_PrepassMode=0;
    FrustumDebug* m_Debug = nullptr;
    HiZInspector* m_Inspector = nullptr;
    bool m_InspectorEnabled = false;
    std::vector<SubMesh> m_SubMeshes;
    std::vector<MaterialData> m_Materials;

    VkCommandPool m_CommandPool = VK_NULL_HANDLE;
    VkQueryPool m_TimestampQueryPool = VK_NULL_HANDLE;

    float m_TimestampPeriod = 0.0f;

    std::vector<VkCommandBuffer> m_CommandBuffers;
    bool m_SkyboxEnabled = true;
    bool m_RunCulling = true, m_RunHiZ = true;
    bool m_BenchmarkMode = false;

private:
    void CreateCommandPool();
    void CreateTimestampQueryPool();
    void AllocateCommandBuffers();
    void RecordCommandBuffers();
};
