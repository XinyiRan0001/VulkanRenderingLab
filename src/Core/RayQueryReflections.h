#pragma once
#include "Buffer.h"
#include "MeshData.h"
#include "TextureImage.h"
#include "../Rendering/MirrorStyleConfig.h"
#include <functional>
#include <memory>
class RayQueryReflections
{
  public:
    RayQueryReflections(const PhysicalDevice &, const LogicalDevice &);
    ~RayQueryReflections();
    // Vertices outside the supplied dynamic prefix must remain immutable.
    // Omitting the range keeps the full deformed mesh in the gather work list.
    void Build(const MeshData &, bool verify, const Buffer *deformed = nullptr, uint32_t dynamicVertexCount = UINT32_MAX, bool splitBlas = false, bool deviceLocalTriangles = false, uint32_t previousPositionOffset = 0);
    void Update();
    const MirrorStyles::Library& MirrorPresets() const {return m_MirrorPresets;}
    void SetMirrorPresets(const MirrorStyles::Library& presets);
    void SetFilterImages(VkImageView raw,VkImageView filtered,VkSampler sampler);
    void SetPresentation(int mode){m_Presentation=mode;}
    void SetFiltered(bool value) { m_Filtered=value; }
    bool Filtered() const { return m_Filtered; }
    bool HasFilter() const { return m_HasFilter; }
    void RecordUpdates(VkCommandBuffer, VkQueryPool timingPool = VK_NULL_HANDLE) const;
    void SetGatherAll(bool enabled) { m_GatherAll = enabled; }
    void SetRebuildBlas(bool enabled) { if(m_RebuildBlas!=enabled){m_RebuildBlas=enabled;++m_OperationRevision;} }
    bool RebuildBlas() const { return m_RebuildBlas; }
    uint64_t OperationRevision() const { return m_OperationRevision; }
    struct SubmittedOperation { bool updates=false,rebuild=false,split=false;uint64_t revision=0; };
    const SubmittedOperation& LastSubmittedOperation() const { return m_SubmittedOperation; }
    bool DeviceLocalTriangles() const { return m_DeviceLocalTriangles; }
    bool SplitBlas() const { return m_SplitBlas; }
    bool GatherAll() const { return m_GatherAll; }
    uint32_t GatherCount() const { return m_GatherAll ? uint32_t(m_Data.size()) : m_DynamicTriangleCount; }
    bool UpdatesEnabled() const { return m_Dynamic && !m_ReuseUpdates; }
    void ReuseUpdates() { m_ReuseUpdates = true; }
    void MarkSubmitted()
    {
        m_SubmittedOperation={UpdatesEnabled(),m_RebuildBlas,m_SplitBlas,m_OperationRevision};
        if (UpdatesEnabled() && m_Verify)
            m_Pending = true;
    }
    void ReadCompleted(const std::vector<float> *vertices = nullptr);
    bool Dynamic() const
    {
        return m_Dynamic;
    }
    void SetEnabled(bool enabled)
    {
        m_Enabled = enabled;
    }
    void SetStylized(bool value) { m_Stylized=value; }
    bool Stylized() const { return m_Stylized; }
    bool Enabled() const
    {
        return m_Enabled;
    }
    void SetDebug(int debug)
    {
        m_Debug = debug;
    }
    int Debug() const
    {
        return m_Debug;
    }
    VkDescriptorSetLayout Layout() const
    {
        return m_Layout;
    }
    VkDescriptorSet Set() const
    {
        return m_Set;
    }

  private:
    struct Triangle
    {
        glm::vec4 a, b, c, na, nb, nc, color, properties, uv01, uv2;
        // Same topology and vertex order, evaluated at the preceding submitted pose.
        glm::vec4 previousA, previousB, previousC;
    };
    struct CheckRay
    {
        glm::vec4 origin, direction, result;
        glm::uvec4 hit;
    };
    static_assert(sizeof(Triangle) == 208 && sizeof(CheckRay) == 64, "Ray Query std430 layout mismatch");
    uint32_t m_PreviousPositionOffset = 0; // float offset in the skinning output, zero means unavailable
    const PhysicalDevice &m_Physical;
    const LogicalDevice &m_Device;
    VkDescriptorSetLayout m_Layout = VK_NULL_HANDLE;
    VkDescriptorPool m_Pool = VK_NULL_HANDLE;
    VkDescriptorSet m_Set = VK_NULL_HANDLE;
    VkAccelerationStructureKHR m_Blas = VK_NULL_HANDLE, m_StaticBlas = VK_NULL_HANDLE, m_Tlas = VK_NULL_HANDLE;
    std::unique_ptr<Buffer> m_BlasBuffer, m_TlasBuffer, m_Geometry, m_Triangles, m_Settings, m_Checks;
    std::unique_ptr<Buffer> m_StaticBlasBuffer, m_TriangleReadback;
    std::vector<Triangle> m_Data;
    std::vector<glm::uvec4> m_Map;
    std::unique_ptr<TextureImage> m_Atlas;
    TextureData m_AtlasPixels;
    std::unique_ptr<Buffer> m_Indices, m_Metadata, m_Instances, m_BlasScratch, m_TlasScratch;
    VkDeviceAddress m_BlasScratchAddress = 0, m_TlasScratchAddress = 0;
    VkPipeline m_Gather = VK_NULL_HANDLE;
    VkPipelineLayout m_GatherLayout = VK_NULL_HANDLE;
    uint32_t m_DynamicTriangleCount = 0;
    bool m_DeviceLocalTriangles = false;
    bool m_SplitBlas = false;
    uint32_t m_InstanceCount = 1;
    bool m_GatherAll = false;
    bool m_ReuseUpdates = false;
    bool m_RebuildBlas = false;
    uint64_t m_OperationRevision = 1;
    SubmittedOperation m_SubmittedOperation;
    bool m_Dynamic = false, m_Verify = false, m_Pending = false;
    bool m_HasAlpha=false, m_HasFilter=false, m_Filtered=true;
    VkAccelerationStructureGeometryKHR Geometry(uint32_t firstTriangle = 0) const;
    VkAccelerationStructureGeometryKHR Instances() const;
    bool Accept(const Triangle &, glm::vec2 bary) const;
    bool m_Enabled = true, m_Stylized = true;
    MirrorStyles::Library m_MirrorPresets=MirrorStyles::Defaults();
    static constexpr size_t SettingsBytes=(2+MirrorStyles::Capacity*5)*sizeof(glm::vec4);
    int m_Debug = 0,m_Presentation=0;
    PFN_vkCreateAccelerationStructureKHR m_Create = nullptr;
    PFN_vkDestroyAccelerationStructureKHR m_Destroy = nullptr;
    PFN_vkGetAccelerationStructureBuildSizesKHR m_Sizes = nullptr;
    PFN_vkCmdBuildAccelerationStructuresKHR m_Build = nullptr;
    PFN_vkGetAccelerationStructureDeviceAddressKHR m_Address = nullptr;
    void Submit(const std::function<void(VkCommandBuffer)> &);
    void Verify();
    void Release();
};
