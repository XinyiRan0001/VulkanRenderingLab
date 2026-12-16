#pragma once
#include "Showcase.h"
#include "../Core/CommandManager.h"
#include <memory>
#include <vector>
#include <string>

class VulkanContext;
class PhysicalDevice;
class LogicalDevice;
class Swapchain;
struct GLFWwindow;

// Presentation and interaction live here, separate from rendering experiments.
// One frame in flight: build and record only after the renderer fence completes.
class Workbench
{
public:
    Workbench(GLFWwindow*, VkInstance, const PhysicalDevice&, const LogicalDevice&, const Swapchain&,
              std::shared_ptr<WorkbenchState>);
    ~Workbench();
    void Build(VulkanContext&, const CommandManager::GpuTimingResult&, bool timingValid);
    VkCommandBuffer Record(uint32_t imageIndex);
    bool CapturesMouse() const;
    bool CapturesKeyboard() const;
    static const char* SceneName(int);
    static glm::vec4 Viewport(int width, int height);

private:
    const LogicalDevice& m_Device;
    const Swapchain& m_Swapchain;
    std::shared_ptr<WorkbenchState> m_State;
    VkRenderPass m_Pass = VK_NULL_HANDLE;
    VkCommandPool m_Pool = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> m_Framebuffers;
    std::vector<VkCommandBuffer> m_Commands;
    bool m_Context = false, m_Platform = false, m_Backend = false;
    bool m_SrgbAttachment = false;
    char m_GpuName[256]{};
    float m_History[180]{};
    int m_HistoryOffset = 0;
    double m_MeanTotal = 0;
    uint64_t m_AsRevision = 0;
    std::string m_MirrorStatus;
    void Release();
};
