#pragma once
#include "Image.h"
#include "Buffer.h"
#include "Swapchain.h"
#include "UniformBufferObject.h"
#include <memory>
#include <string>
// Optional post-tone-map TAA. The UI is composed afterwards. Single frame in flight.
class FinalTaa {
public:
    FinalTaa(const PhysicalDevice&,const LogicalDevice&,const Swapchain&,VkImage motionImage,VkImageView motion,VkImageView depth,VkImageView normal,VkSampler,bool rayScene,const std::string& dump);
    ~FinalTaa();
    void SetEnabled(bool enabled){if(m_Enabled!=enabled){m_Enabled=enabled;Reset();}}
    bool Enabled() const{return m_Enabled;}
    void SetJitter(bool enabled){if(m_Jitter!=enabled){m_Jitter=enabled;Reset();}}
    glm::vec2 Jitter() const;
    void Reset(){++m_Reset;}
    void Update(const UniformBufferObject&,bool active);
    void Record(VkCommandBuffer,VkImage swapImage) const;
    void MarkSubmitted();
    void ReadCompleted();
private:
    struct State{glm::ivec4 settings{};glm::vec4 jitter{};};
    static_assert(sizeof(State)==32,"Final TAA std140 layout mismatch");
    const LogicalDevice& m_Device;VkExtent2D m_Extent;VkFormat m_Format;
    std::unique_ptr<Image> m_Input,m_Output,m_Geometry,m_Raw,m_Status,m_History,m_PreviousGeometry;
    std::unique_ptr<Buffer> m_Uniform,m_Readback;
    VkImage m_Motion;VkDescriptorSetLayout m_SetLayout=VK_NULL_HANDLE;VkDescriptorPool m_Pool=VK_NULL_HANDLE;
    VkDescriptorSet m_Set=VK_NULL_HANDLE;VkPipelineLayout m_Layout=VK_NULL_HANDLE;VkPipeline m_Pipeline=VK_NULL_HANDLE;
    bool m_Enabled=true,m_Jitter=true,m_Valid=false,m_PreparedActive=false,m_Pending=false,m_RayScene=false;
    uint64_t m_Reset=1,m_PreparedReset=0,m_SubmittedReset=0;uint32_t m_Frame=0,m_LastFrame=0,m_Submissions=0;
    State m_State{},m_LastState{};glm::mat4 m_PreviousProjection{1},m_PreparedProjection{1};
    glm::vec3 m_PreviousCamera{},m_PreparedCamera{};
    glm::ivec4 m_PreviousSettings{},m_PreparedSettings{};
    glm::vec4 m_PreviousLighting{},m_PreparedLighting{};
    glm::vec4 m_PreviousRayShadows{},m_PreparedRayShadows{};
    std::string m_Dump;
    glm::vec2 m_LastJitter{},m_PreviousJitter{};
    void Release();
};
