#include "Workbench.h"
#include "../Core/VulkanContext.h"
#include "../Core/PhysicalDevice.h"
#include "../Core/LogicalDevice.h"
#include "../Core/Swapchain.h"
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_vulkan.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <stdexcept>

namespace {
void Check(VkResult result) {
    if (result != VK_SUCCESS) throw std::runtime_error("Workbench Vulkan operation failed: " + std::to_string(result));
}
constexpr ImGuiWindowFlags Fixed = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar;
const ImVec4 Accent(.24f,.78f,.70f,1), Muted(.52f,.59f,.67f,1);
ImVec4 Linear(ImVec4 c) {
    auto convert=[](float x) { return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f); };
    return {convert(c.x),convert(c.y),convert(c.z),c.w};
}
void Panel(const char* name, ImVec2 position, ImVec2 size, ImGuiWindowFlags extra=0) {
    ImGui::SetNextWindowPos(position); ImGui::SetNextWindowSize(size);
    ImGui::Begin(name, nullptr, Fixed | extra);
}
}

const char* Workbench::SceneName(int scene) {
    return GetShowcase(scene).name;
}
glm::vec4 Workbench::Viewport(int width, int height) {
    const float left=width<1150?195.f:232.f, right=width<1150?260.f:300.f;
    const float bottom=std::min(194.f,height*.27f);
    return {left,94.f,std::max(1.f,width-left-right),std::max(1.f,height-bottom-94.f)};
}

Workbench::Workbench(GLFWwindow* window, VkInstance instance, const PhysicalDevice& physical,
                     const LogicalDevice& device, const Swapchain& swapchain,
                     std::shared_ptr<WorkbenchState> state)
    : m_Device(device), m_Swapchain(swapchain), m_State(std::move(state)) {
    try {
        std::snprintf(m_GpuName, sizeof(m_GpuName), "%s", physical.GetProperties().deviceName);
        VkAttachmentDescription attachment{};
        attachment.format = swapchain.GetImageFormat(); attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{}; subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1; subpass.pColorAttachments = &color;
        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL; dependency.dstSubpass = 0;
        dependency.srcStageMask = dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        pass.attachmentCount = 1; pass.pAttachments = &attachment; pass.subpassCount = 1;
        pass.pSubpasses = &subpass; pass.dependencyCount = 1; pass.pDependencies = &dependency;
        Check(vkCreateRenderPass(device.GetHandle(), &pass, nullptr, &m_Pass));
        for (auto view : swapchain.GetImageViews()) {
            VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            info.renderPass = m_Pass; info.attachmentCount = 1; info.pAttachments = &view;
            info.width = swapchain.GetExtent().width; info.height = swapchain.GetExtent().height; info.layers = 1;
            VkFramebuffer framebuffer; Check(vkCreateFramebuffer(device.GetHandle(), &info, nullptr, &framebuffer));
            m_Framebuffers.push_back(framebuffer);
        }
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = physical.FindQueueFamilies().graphicsFamily.value();
        Check(vkCreateCommandPool(device.GetHandle(), &pool, nullptr, &m_Pool));
        m_Commands.resize(swapchain.GetImageCount());
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = m_Pool; allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = uint32_t(m_Commands.size());
        Check(vkAllocateCommandBuffers(device.GetHandle(), &allocate, m_Commands.data()));
        IMGUI_CHECKVERSION(); ImGui::CreateContext(); m_Context = true;
        auto& io = ImGui::GetIO(); io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        // Use a readable system face when present; Dear ImGui provides a portable fallback.
        if (std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf"))
            io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 17.f);
        else io.Fonts->AddFontDefault();
        ImGui::StyleColorsDark(); auto& style = ImGui::GetStyle();
        style.WindowPadding = {16,14}; style.FramePadding = {10,6}; style.ItemSpacing = {9,9};
        style.WindowRounding = 0; style.FrameRounding = 4; style.GrabRounding = 4;
        style.WindowBorderSize = 1; style.Colors[ImGuiCol_WindowBg] = {.055f,.066f,.083f,1};
        style.Colors[ImGuiCol_Border] = {.13f,.16f,.20f,1};
        style.Colors[ImGuiCol_FrameBg] = {.10f,.13f,.16f,1};
        style.Colors[ImGuiCol_Button] = {.11f,.16f,.19f,1};
        style.Colors[ImGuiCol_ButtonHovered] = {.14f,.29f,.30f,1};
        style.Colors[ImGuiCol_ButtonActive] = {.12f,.38f,.36f,1};
        style.Colors[ImGuiCol_CheckMark] = Accent; style.Colors[ImGuiCol_SliderGrab] = Accent;
        style.Colors[ImGuiCol_PlotLines] = Accent; style.Colors[ImGuiCol_PlotHistogram] = Accent;
        // The swapchain is sRGB: UI palette values need decoding before attachment encoding.
        const auto format=swapchain.GetImageFormat();
        m_SrgbAttachment=format==VK_FORMAT_B8G8R8A8_SRGB || format==VK_FORMAT_R8G8B8A8_SRGB;
        if(m_SrgbAttachment) for(auto& color:style.Colors) color=Linear(color);
        if (!ImGui_ImplGlfw_InitForVulkan(window, true)) throw std::runtime_error("Cannot initialize workbench input");
        m_Platform = true;
        ImGui_ImplVulkan_InitInfo init{}; init.ApiVersion = VK_API_VERSION_1_2;
        init.Instance = instance; init.PhysicalDevice = physical.GetHandle(); init.Device = device.GetHandle();
        init.QueueFamily = physical.FindQueueFamilies().graphicsFamily.value(); init.Queue = device.GetGraphicsQueue();
        init.DescriptorPoolSize = 64; init.MinImageCount = 2; init.ImageCount = uint32_t(swapchain.GetImageCount());
        init.PipelineInfoMain.RenderPass = m_Pass; init.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        init.CheckVkResultFn = Check;
        if (!ImGui_ImplVulkan_Init(&init)) throw std::runtime_error("Cannot initialize workbench renderer");
        m_Backend = true;
    } catch (...) { Release(); throw; }
}
Workbench::~Workbench() { Release(); }
void Workbench::Release() {
    if (m_Backend) { ImGui_ImplVulkan_Shutdown(); m_Backend = false; }
    if (m_Platform) { ImGui_ImplGlfw_Shutdown(); m_Platform = false; }
    if (m_Context) { ImGui::DestroyContext(); m_Context = false; }
    for (auto f : m_Framebuffers) vkDestroyFramebuffer(m_Device.GetHandle(), f, nullptr);
    m_Framebuffers.clear();
    if (m_Pool) { vkDestroyCommandPool(m_Device.GetHandle(), m_Pool, nullptr); m_Pool = VK_NULL_HANDLE; }
    if (m_Pass) { vkDestroyRenderPass(m_Device.GetHandle(), m_Pass, nullptr); m_Pass = VK_NULL_HANDLE; }
}
bool Workbench::CapturesMouse() const { return ImGui::GetIO().WantCaptureMouse; }
bool Workbench::CapturesKeyboard() const { return ImGui::GetIO().WantCaptureKeyboard; }

void Workbench::Build(VulkanContext& context, const CommandManager::GpuTimingResult& timing, bool valid) {
    ImGui_ImplVulkan_NewFrame(); ImGui_ImplGlfw_NewFrame(); ImGui::NewFrame();
    auto& state = *m_State; auto& io = ImGui::GetIO();
    const auto accent=m_SrgbAttachment?Linear(Accent):Accent;
    const auto muted=m_SrgbAttachment?Linear(Muted):Muted;
    const auto Label=[&](const char* text) { ImGui::TextColored(muted,"%s",text); ImGui::Spacing(); };
    const float w = io.DisplaySize.x, h = io.DisplaySize.y;
    const bool compact = w < 1150;
    const float left = compact ? 195.f : 232.f, right = compact ? 260.f : 300.f;
    const float top = 60.f, bottom = std::min(194.f, h * .27f);
    Panel("Header", {0,0}, {w,top});
    ImGui::TextColored(accent,"VULKAN"); ImGui::SameLine(); ImGui::TextUnformatted("RENDERING LAB");
    ImGui::SameLine(left + 22); ImGui::TextColored(muted,"RENDERER WORKBENCH");
    ImGui::SameLine(std::max(left + 270,w - 365));
    if (ImGui::Button("Reset showcase")) RequestShowcaseReset(state);
    ImGui::SameLine();
    if (ImGui::Button("Reset camera")) context.ResetWorkbenchCamera();
    ImGui::SameLine(); if (ImGui::Button("Guide")) state.help = !state.help;
    ImGui::End();

    Panel("Scenes", {0,top}, {left,h-top});
    Label("SHOWCASES");
    for (int i=0;i<ShowcaseCount;++i) {
        ImGui::PushID(i);
        if (ImGui::Selectable(SceneName(i), state.scene==i, 0, {0,32}) && state.scene!=i)
            RequestShowcase(state,i);
        ImGui::PopID();
    }
    const auto& preset=GetShowcase(state.scene);
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing(); Label("WHAT THIS DEMONSTRATES");
    ImGui::TextWrapped("%s",preset.purpose);
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing(); Label("GUIDED COMPARISON");
    const auto changeStep=[&](int next) {
        // Leave the old comparison in its technique-enabled state, so disabled
        // features do not accidentally accumulate across demonstration steps.
        ApplyShowcaseTechnique(context,state,preset.steps[state.tourStep].technique,true);
        state.tourStep=next;
    };
    ImGui::BeginDisabled(state.tourStep==0);
    if(ImGui::Button("<")) changeStep(state.tourStep-1);
    ImGui::EndDisabled(); ImGui::SameLine(); ImGui::Text("STEP %d / 3",state.tourStep+1); ImGui::SameLine();
    ImGui::BeginDisabled(state.tourStep==2);
    if(ImGui::Button(">")) changeStep(state.tourStep+1);
    ImGui::EndDisabled();
    const auto& step=preset.steps[state.tourStep];
    ImGui::Spacing(); ImGui::TextWrapped("%s",step.title);
    ImGui::TextWrapped("%s",step.observation);
    ImGui::Spacing();
    const bool enabled=TechniqueEnabled(state,step.technique);
    if(ImGui::Button(enabled?"Show baseline":"Show technique",{-1,32}))
        ApplyShowcaseTechnique(context,state,step.technique,!enabled);
    ImGui::TextColored(accent,"%s",enabled?"TECHNIQUE ENABLED":"BASELINE ENABLED");
    ImGui::Spacing(); Label("LIMITATION");
    ImGui::TextWrapped("%s",step.limitation);
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
    ImGui::TextWrapped(state.scene==3?"Pause the object for a fixed-pose comparison. Replay preset restarts motion and history.":"Pause animation for a steady comparison. Reset showcase restores its starting view and settings.");
    ImGui::End();

    Panel("Inspector", {w-right,top}, {right,h-top});
    Label("RENDER SETTINGS"); ImGui::TextWrapped("%s",SceneName(state.scene)); ImGui::Separator();
    if (ImGui::CollapsingHeader("Lighting & shadows", (state.scene==2 || state.scene==3)?0:ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(-1);
        if (ImGui::Combo("##shadows", &state.shadow, "No shadows\0Hard shadows\0PCF shadows\0PCSS shadows\0"))
            context.SetWorkbenchShadow(state.shadow);
    }
    if (state.scene!=2 && ImGui::CollapsingHeader("Ray-query reflections",ImGuiTreeNodeFlags_DefaultOpen)) {
        if (state.scene!=3 && ImGui::Checkbox("Reflections",&state.reflections)) context.SetRayReflections(state.reflections);
        if(state.scene==3)DrawReflectionLab(context,state);
        else if (state.scene==0) {
            if (ImGui::Checkbox("Mirror-specific styles",&state.styles)) context.SetMirrorStyles(state.styles);
            ImGui::TextWrapped("Turn styles off to compare with PBR mirror shading.");
        } else {
            Label("FIXED-POSE COMPARISONS");
            const float buttonWidth=(ImGui::GetContentRegionAvail().x-ImGui::GetStyle().ItemSpacing.x)*.5f;
            for(int i=0;i<RoughComparisonCount;++i) {
                const auto& preset=GetRoughComparison(i);
                const bool selected=state.reflections && state.denoising==preset.filtered &&
                    state.reflectionSamples==preset.samples && state.view==0;
                ImGui::PushID(i);
                if(selected) ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
                if(ImGui::Button(preset.label,{buttonWidth,32})) ApplyRoughComparison(context,state,i);
                if(selected) ImGui::PopStyleColor();
                ImGui::PopID();
                if(i%2==0) ImGui::SameLine();
            }
            if(ImGui::Button(state.roughPoseLocked?"Unlock animation":"Pin reference pose",{-1,30}))
                SetRoughComparisonPose(context,state,!state.roughPoseLocked);
            if(state.roughPoseLocked) ImGui::TextColored(accent,"REFERENCE: Hello / 0.50 s");
            else ImGui::TextWrapped("Preset buttons pin the same pose for comparison.");
            ImGui::TextWrapped("Raw selects the source image. Spatial and temporal/history passes still execute.");
            ImGui::Separator();
            ImGui::SetNextItemWidth(-1);
            if(ImGui::Combo("##reflection-display",&state.reflectionDisplay,"Shaded result\0History length\0History rejection\0Raw | Spatial | Temporal\0")){
                state.view=0;context.ConfigurePrepass(state.ao?7:0,10.f);
                context.SetReflectionDisplay(state.reflectionDisplay);
            }
            if(state.reflectionDisplay==1) ImGui::TextWrapped("Blue to yellow: reused history age, capped at 8 in motion mode (64 static). Gray: no reused history.");
            if(state.reflectionDisplay==2){
                ImGui::TextWrapped("Green: reused. Blue: reset. Amber: outside. Red: receiver. Magenta: roughness. Orange: reflected hit. Gray: disabled/sharp. Black: invalid.");
            }
            if(state.reflectionDisplay==3) ImGui::TextWrapped("Left: raw. Center: spatial only. Right: temporal + spatial. Same frame and samples; adds spatial filter work.");
            if(ImGui::Checkbox("Motion temporal history",&state.reflectionTemporal)){
                context.SetReflectionReprojection(true);
                context.SetReflectionTemporal(state.reflectionTemporal);
            }
            ImGui::TextWrapped("History feeds the filtered output. Unlock animation to inspect motion; reflected-hit changes reject old samples.");
            if(ImGui::Checkbox("Guided filtering",&state.denoising)) context.SetReflectionDenoise(state.denoising);
            ImGui::TextUnformatted("Reflection samples"); ImGui::SetNextItemWidth(-1);
            if (ImGui::SliderInt("##reflection-samples",&state.reflectionSamples,1,32)) context.ConfigureReflectionSampling(state.reflectionSamples);
        }
    }
    if (state.scene==2 && ImGui::CollapsingHeader("GPU visibility",ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Checkbox("Frustum testing",&state.culling)) context.SetCulling(state.culling,false);
        if (ImGui::Checkbox("Hi-Z occlusion",&state.occlusion)) context.SetOcclusion(state.occlusion);
        ImGui::TextWrapped("Switches bypass rejection tests; GPU compaction and depth setup still run.");
        auto visibility=context.GetVisibilityReport();
        ImGui::Spacing(); Label("LAST COMPLETED GPU COUNTS");
        ImGui::Text("Tracked instances: %u",visibility.counts.total);
        if(visibility.completed) {
            ImGui::TextColored(accent,"Submitted: %u",visibility.counts.submitted);
            ImGui::Text("Frustum rejected: %u",visibility.counts.frustumRejected);
            ImGui::Text("Hi-Z rejected: %u",visibility.counts.occluded);
            ImGui::Text("Total rejected: %u",visibility.counts.Rejected());
            ImGui::Text("Indirect commands: %u",visibility.drawCommands);
            ImGui::TextWrapped("Completed settings: frustum %s / Hi-Z %s",
                visibility.frustumEnabled?"on":"off",visibility.occlusionEnabled?"on":"off");
            const float ratio=visibility.counts.total?float(visibility.counts.submitted)/visibility.counts.total:0.f;
            ImGui::ProgressBar(ratio,{-1,16},"GPU survivors / tracked");
            if(ImGui::TreeNode("Per-group counts")) {
                for(const auto& group:visibility.groups) {
                    ImGui::TextWrapped("%s",group.name.c_str());
                    ImGui::Text("%u / %u submitted",group.counts.submitted,group.counts.total);
                    ImGui::Text("Frustum %u / Hi-Z %u rejected",group.counts.frustumRejected,group.counts.occluded);
                }
                ImGui::TreePop();
            }
        } else ImGui::TextWrapped("Waiting for the first completed GPU result...");
        ImGui::TextWrapped("Counts cover instanced groups, excluding static scene geometry. Submitted does not mean pixel-visible.");
        ImGui::Separator();
        if(ImGui::Checkbox("Hi-Z inspector",&state.visibilityInspector)) {
            context.ConfigureVisibilityInspector(state.visibilityInspector,state.inspectorGroup,
                state.inspectorInstance,state.inspectorMip);
            visibility=context.GetVisibilityReport();
            state.inspectorInstance=visibility.selectedInstance;
        }
        if(state.visibilityInspector) {
            bool changed=false;
            ImGui::SetNextItemWidth(-1);
            const char* name=visibility.groups.empty()?"Geometry group":visibility.groups.at(state.inspectorGroup).name.c_str();
            if(ImGui::BeginCombo("##visibility-group",name)) {
                for(size_t i=0;i<visibility.groups.size();++i) {
                    if(ImGui::Selectable(visibility.groups[i].name.c_str(),state.inspectorGroup==int(i))) {
                        state.inspectorGroup=int(i); state.inspectorInstance=-1; changed=true;
                    }
                }
                ImGui::EndCombo();
            }
            if(!changed) {
                ImGui::TextUnformatted("Instance within group"); ImGui::SetNextItemWidth(-1);
                changed=ImGui::SliderInt("##visibility-instance",&state.inspectorInstance,0,
                    std::max(0,visibility.selectedGroupSize-1))||changed;
            }
            ImGui::TextUnformatted("Preview mip (-1 = raw depth)"); ImGui::SetNextItemWidth(-1);
            changed=ImGui::SliderInt("##visibility-mip",&state.inspectorMip,-1,
                std::max(0,visibility.mipLevels-1))||changed;
            if(changed) {
                context.ConfigureVisibilityInspector(true,state.inspectorGroup,state.inspectorInstance,state.inspectorMip);
                visibility=context.GetVisibilityReport(); state.inspectorInstance=visibility.selectedInstance;
            }
            ImGui::TextWrapped("Last completed query: %s",visibility.inspectorStatus.c_str());
            ImGui::TextWrapped("Cyan: projected bound. Colored region: cells used by the Hi-Z query. Purple: depth padding.");
        }
    }
    if (ImGui::CollapsingHeader("Ambient occlusion",(state.scene==2 || state.scene==3)?0:ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Checkbox("SSAO composition",&state.ao)) { state.view=0; context.ConfigurePrepass(state.ao?7:0,10.f); }
        if (ImGui::Checkbox("Temporal accumulation",&state.temporalAo)) context.SetTemporalAo(state.temporalAo);
        if (ImGui::Checkbox("Half resolution",&state.halfAo)) context.SetHalfAo(state.halfAo);
        ImGui::TextUnformatted("Radius"); ImGui::SetNextItemWidth(-1);
        bool changed=ImGui::SliderFloat("##radius",&state.radius,.1f,2.f,"%.2f");
        ImGui::TextUnformatted("AO samples"); ImGui::SetNextItemWidth(-1); changed=ImGui::SliderInt("##ao-samples",&state.aoSamples,1,64)||changed;
        if (changed) context.ConfigureAo(state.radius,state.bias,state.aoSamples,true);
    }
    if (ImGui::CollapsingHeader("Diagnostic view")) {
        ImGui::SetNextItemWidth(-1);
        if (ImGui::Combo("##view",&state.view,state.scene==3?"Final shading\0View normals\0Linear depth\0Raw AO\0Filtered AO\0":"Final shading\0View normals\0Linear depth\0Raw AO\0Filtered AO\0Motion vectors\0")) {
            const int modes[]={state.ao?7:0,1,2,5,6,8}; context.ConfigurePrepass(modes[state.view],10.f);
        }
        ImGui::TextWrapped("Diagnostic views replace final shading.");
    }
    if (auto* playback=context.Playback()) {
        if (ImGui::CollapsingHeader("Animation",ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::BeginDisabled(state.roughPoseLocked);
            if (ImGui::Button(playback->playing?"Pause":"Play")) playback->playing=!playback->playing;
            ImGui::SameLine(); if (ImGui::Button("Restart")) playback->Seek(0);
            if (!playback->clips.empty()) {
                ImGui::SetNextItemWidth(-1);
                if (ImGui::BeginCombo("##clip",playback->clips[playback->clip].name.c_str())) {
                    for (size_t i=0;i<playback->clips.size();++i)
                        if (ImGui::Selectable(playback->clips[i].name.c_str(),playback->clip==i)) context.SetAnimationClip(playback->clips[i].name);
                    ImGui::EndCombo();
                }
            }
            float time=float(playback->time); ImGui::SetNextItemWidth(-1);
            if (ImGui::SliderFloat("##time",&time,0,float(playback->Duration()),"%.2f s")) playback->Seek(time);
            ImGui::EndDisabled();
            if(state.roughPoseLocked) ImGui::TextWrapped("Unlock the reference pose to edit or play animation.");
        }
    }
    ImGui::End();

    // Only this title strip captures input; the scene below stays interactive.
    Panel("Viewport title", {left,top}, {std::max(1.f,w-left-right),34},ImGuiWindowFlags_NoScrollbar);
    ImGui::TextUnformatted(SceneName(state.scene)); ImGui::SameLine(); ImGui::TextColored(accent," / LIVE"); ImGui::End();
    if((state.scene==1 || state.scene==3) && state.reflectionDisplay==3){
        const auto region=Viewport(int(w),int(h));
        const char* names[]={"RAW","SPATIAL ONLY","TEMPORAL + SPATIAL"};
        auto* overlay=ImGui::GetForegroundDrawList();
        for(int i=0;i<3;++i){
            const ImVec2 p(region.x+region.z*i/3+8,region.y+8);
            const auto text=ImGui::CalcTextSize(names[i]);
            overlay->AddRectFilled({p.x-4,p.y-3},{p.x+text.x+4,p.y+text.y+3},IM_COL32(12,18,24,225));
            overlay->AddText(p,IM_COL32(230,245,245,255),names[i]);
            if(i>0)overlay->AddLine({region.x+region.z*i/3,region.y},{region.x+region.z*i/3,region.y+region.w},IM_COL32(60,220,200,190));
        }
    }
    Panel("Profiler", {left,h-bottom}, {std::max(1.f,w-left-right),bottom});
    if (valid) {
        m_MeanTotal=m_MeanTotal==0?timing.totalGpuMs:m_MeanTotal*.92+timing.totalGpuMs*.08;
        m_History[m_HistoryOffset]=float(timing.totalGpuMs); m_HistoryOffset=(m_HistoryOffset+1)%180;
    }
    if(state.scene==3){
        const auto report=context.GetRoughReflectionReport();
        const bool matching=valid && report.timingValid && report.timingTag==state.labRevision && report.timedPolicy==state.labPolicy && report.timedSamples==state.reflectionSamples;
        if(matching)ImGui::Text("Completed: %s / %d avg spp / %s",ReflectionLabPolicyName(report.timedPolicy),report.timedSamples,ReflectionLabPresetName(state.labPreset));
        else ImGui::TextUnformatted("Waiting for a completed frame with the selected settings...");
        if(!matching)valid=false;
    }
    ImGui::TextColored(accent,state.scene==3?"GPU FRAME (LATEST)":"GPU FRAME (EMA)"); ImGui::SameLine();
    if (valid) ImGui::Text("%.3f ms",state.scene==3?timing.totalGpuMs:m_MeanTotal); else ImGui::TextUnformatted("Waiting for timestamps...");
    ImGui::SameLine(); ImGui::TextColored(muted," | %.0f FPS",io.Framerate);
    ImGui::TextColored(muted,"%s",m_GpuName);
    if(state.scene!=3)ImGui::PlotLines("##frame",m_History,180,m_HistoryOffset,nullptr,0.f,
        std::max(4.f,float(m_MeanTotal)*1.8f),{-1,35});
    if (ImGui::BeginTable("Phases",3,ImGuiTableFlags_SizingStretchSame)) {
        const char* labels[]={"Skinning","AS update","SSAO","AO blur","Shadow","Main"};
        double values[]={timing.skinningMs,timing.accelerationUpdateMs,timing.ssaoMs,timing.blurMs,timing.shadowPassMs,timing.mainPassMs};
        if(state.scene==1 || state.scene==3) {
            labels[0]="Reflection trace"; values[0]=timing.reflectionTraceMs;
            labels[1]="Spatial filter"; values[1]=timing.reflectionFilterMs;
            labels[2]="Temporal / history"; values[2]=timing.reflectionTemporalMs;
            labels[3]="AS update"; values[3]=timing.accelerationUpdateMs;
            labels[4]="Main"; values[4]=timing.mainPassMs;
            labels[5]="Frame (latest)"; values[5]=timing.totalGpuMs;
        }
        if(state.scene==2) {
            labels[0]="Hi-Z setup"; values[0]=timing.hiZPassMs;
            labels[1]="Cull / query"; values[1]=timing.cullingPassMs;
        }
        for(int i=0;i<6;++i) { ImGui::TableNextColumn(); if(valid)ImGui::Text("%s  %.3f ms",labels[i],values[i]);else ImGui::Text("%s  --",labels[i]); }
        ImGui::EndTable();
    }
    if(state.scene==1 || state.scene==3) ImGui::TextColored(muted,"Latest completed intervals; allow settings to settle. Total includes other passes. UI excluded.");
    else ImGui::TextColored(muted,"Drag scene to orbit / wheel to zoom. GPU intervals exclude UI and presentation.");
    ImGui::End();
    if (state.help) {
        ImGui::SetNextWindowSize({520,340},ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Explore the renderer",&state.help)) {
            ImGui::TextWrapped("Start with Animated mirrors and follow the three guided comparison steps on the left. Each step explains the result to inspect, provides a baseline/technique toggle, and states a limitation.");
            ImGui::Separator();
            ImGui::TextWrapped("Use Rough reflections for the sampling/filtering experiment, or GPU visibility for compute culling and indirect draws. Settings apply immediately. Reset showcase restores rendering defaults, camera, animation and the first guide step. Changing showcase rebuilds scene resources.");
            ImGui::Spacing(); ImGui::TextWrapped("The profiler shows measured GPU command intervals, including waits. It is not a hardware utilization meter. For repeatable benchmarks use the command-line tools with the workbench disabled.");
        } ImGui::End();
    }
    ImGui::Render();
}
VkCommandBuffer Workbench::Record(uint32_t image) {
    auto cmd=m_Commands.at(image); Check(vkResetCommandBuffer(cmd,0));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; Check(vkBeginCommandBuffer(cmd,&begin));
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass=m_Pass; pass.framebuffer=m_Framebuffers.at(image); pass.renderArea.extent=m_Swapchain.GetExtent();
    vkCmdBeginRenderPass(cmd,&pass,VK_SUBPASS_CONTENTS_INLINE);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(),cmd); vkCmdEndRenderPass(cmd);
    Check(vkEndCommandBuffer(cmd)); return cmd;
}
