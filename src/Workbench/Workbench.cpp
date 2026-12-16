#include "Workbench.h"
#include "../Core/VulkanContext.h"
#include "../Core/CharacterLocomotion.h"
#include "../Core/StairCourse.h"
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
    const auto asBefore=context.GetRayAsReport();
    Label("RENDER SETTINGS"); ImGui::TextWrapped("%s",SceneName(state.scene)); ImGui::Separator();
    if((state.scene==0 || state.scene==4) && ImGui::CollapsingHeader("Mirror style tool",ImGuiTreeNodeFlags_DefaultOpen)){
            if (ImGui::Checkbox("Mirror-specific styles",&state.styles)) context.SetMirrorStyles(state.styles);
            auto presets=context.GetMirrorPresets();
            if(presets.size()==2){
                ImGui::TextUnformatted("Receiver profile");
                state.selectedMirror=std::clamp(state.selectedMirror,0,1);ImGui::SetNextItemWidth(-1);
                ImGui::Combo("##mirror-selection",&state.selectedMirror,"Floor mirror\0Wall mirror\0");
                auto& preset=*std::find_if(presets.begin(),presets.end(),[&](const auto& p){return p.id==(state.selectedMirror==0?"floor":"wall");});
                ImGui::SetNextItemWidth(-1);bool edited=ImGui::Combo("##mirror-style",&preset.style,"PBR\0Toon\0Cool / warm\0");
                ImGui::BeginDisabled(preset.style==0);
                ImGui::SetNextItemWidth(-1);edited|=ImGui::SliderFloat("##mirror-strength",&preset.strength,0.f,1.f,"Style strength %.2f");
                const auto flags=ImGuiColorEditFlags_Float|ImGuiColorEditFlags_HDR;
                if(preset.style==1){edited|=ImGui::ColorEdit3("Shadow tint",preset.shadow.data(),flags);edited|=ImGui::ColorEdit3("Lit tint",preset.lit.data(),flags);}
                if(preset.style==2){edited|=ImGui::ColorEdit3("Cool color",preset.cool.data(),flags);edited|=ImGui::ColorEdit3("Warm color",preset.warm.data(),flags);}
                ImGui::EndDisabled();
                if(edited){try{context.SetMirrorPresets(presets);m_MirrorStatus="Applied to selected mirror";}catch(const std::exception& e){m_MirrorStatus=e.what();}}
                if(ImGui::Button("Reset selected mirror",{-1,0})){
                    const auto defaults=MirrorStyles::Defaults();preset=defaults[state.selectedMirror];context.SetMirrorPresets(presets);m_MirrorStatus="Selected mirror reset";
                }
                ImGui::SetNextItemWidth(-1);ImGui::InputText("##mirror-preset-path",state.mirrorPresetPath,sizeof(state.mirrorPresetPath));
                if(ImGui::Button("Save styles")){try{context.SaveMirrorPresets(state.mirrorPresetPath);m_MirrorStatus="Saved mirror styles";}catch(const std::exception& e){m_MirrorStatus=e.what();}}
                ImGui::SameLine();if(ImGui::Button("Load styles")){try{context.LoadMirrorPresets(state.mirrorPresetPath);m_MirrorStatus="Loaded mirror styles";}catch(const std::exception& e){m_MirrorStatus=e.what();}}
                if(!m_MirrorStatus.empty())ImGui::TextWrapped("%s",m_MirrorStatus.c_str());
                ImGui::TextWrapped(state.styles?"Edits affect this receiver and its nested reflections. HDR palette values: 0..4. Save includes both mirrors.":"Master styles are disabled. Enable Mirror-specific styles to preview these settings.");
            }
    }
    if (ImGui::CollapsingHeader("Lighting & shadows")) {
        ImGui::SetNextItemWidth(-1);
        if (ImGui::Combo("##shadows", &state.shadow, "No shadows\0Hard shadows\0PCF shadows\0PCSS shadows\0"))
            context.SetWorkbenchShadow(state.shadow);
        auto light=context.GetLightControls();bool changed=false;
        changed|=ImGui::Checkbox("Point light",&light.enabled);
        changed|=ImGui::Checkbox("Auto orbit",&light.orbit);
        ImGui::BeginDisabled(light.orbit);
        ImGui::SetNextItemWidth(-1);changed|=ImGui::SliderFloat("##light-x",&light.position.x,-6.f,6.f,"X %.2f");
        ImGui::SetNextItemWidth(-1);changed|=ImGui::SliderFloat("##light-y",&light.position.y,.2f,7.f,"Y %.2f");
        ImGui::SetNextItemWidth(-1);changed|=ImGui::SliderFloat("##light-z",&light.position.z,-6.f,6.f,"Z %.2f");
        ImGui::EndDisabled();
        ImGui::TextUnformatted("Brightness");ImGui::SetNextItemWidth(-1);
        changed|=ImGui::SliderFloat("##light-intensity",&light.intensity,0.f,30.f,"%.1f");
        ImGui::BeginDisabled(state.shadow!=3);
        ImGui::TextUnformatted("PCSS softness (main view)");ImGui::SetNextItemWidth(-1);
        changed|=ImGui::SliderFloat("##light-softness",&light.softness,1.f,32.f,"%.1f texels");
        ImGui::EndDisabled();
        if(asBefore.available){
            changed|=ImGui::Checkbox("Mirror soft shadows",&light.mirrorSoftShadows);
            ImGui::BeginDisabled(!light.mirrorSoftShadows);
            ImGui::TextUnformatted("Mirror source radius (world units)");ImGui::SetNextItemWidth(-1);
            changed|=ImGui::SliderFloat("##mirror-shadow-radius",&light.mirrorShadowRadius,0.f,1.f,"%.2f");
            const int budgets[]={1,4,8,16,32};int budget=0;for(int i=0;i<5;++i)if(light.mirrorShadowSamples>=budgets[i])budget=i;
            ImGui::SetNextItemWidth(-1);
            if(ImGui::Combo("##mirror-shadow-samples",&budget,"1 shadow ray (hard)\0 4 shadow rays\0 8 shadow rays\0 16 shadow rays\0 32 shadow rays\0")){light.mirrorShadowSamples=budgets[budget];changed=true;}
            ImGui::EndDisabled();
            if(state.scene==0 || state.scene==4)changed|=ImGui::Checkbox("Mirror shadow visibility",&light.mirrorShadowPreview);
            ImGui::TextWrapped("Mirror radius samples a disk around the point light. More rays resolve finer penumbrae and increase GPU work. Preview: black blocked, white visible, gray partial; 0.5 also marks a miss/bounce limit.");
        }
        changed|=ImGui::Checkbox("Environment fill",&light.environment);
        if(changed)context.SetLightControls(light);
        if(ImGui::Button("Reset light",{-1,0}))context.ResetLightControls();
        ImGui::TextWrapped("Disable Auto orbit and move XYZ to change illumination. PCSS controls main-view shadows; Mirror soft shadows controls reflected visibility independently.");
    }
    if(asBefore.available && ImGui::CollapsingHeader("Acceleration structures",(state.scene==0 || state.scene==4)?ImGuiTreeNodeFlags_DefaultOpen:0)){
        ImGui::Text("Layout: %s BLAS",asBefore.split?"static / dynamic split":"combined");
        int operation=asBefore.rebuild?1:0;
        ImGui::BeginDisabled(!asBefore.dynamic || !asBefore.updates);
        ImGui::SetNextItemWidth(-1);
        if(ImGui::Combo("##blas-operation",&operation,"BLAS refit (update)\0BLAS rebuild\0"))context.SetRayBlasRebuild(operation==1);
        ImGui::EndDisabled();
        const auto report=context.GetRayAsReport();
        if(!report.dynamic)ImGui::TextWrapped("Static geometry: built once; no per-frame BLAS work.");
        else if(!report.updates)ImGui::TextWrapped("Fixed-pose reuse: per-frame AS work is disabled.");
        else {
            ImGui::TextUnformatted("TLAS: update in both modes");
            if(report.timingValid){
                ImGui::Text("BLAS %s: %.3f ms",report.rebuild?"rebuild":"refit",report.blasMs);
                ImGui::Text("TLAS update: %.3f ms",report.tlasMs);
                ImGui::Text("GPU frame: %.3f ms",report.totalMs);
            }else ImGui::TextWrapped("Waiting for a completed frame with this BLAS strategy...");
            ImGui::TextWrapped("Latest completed GPU intervals. Pause animation for a fixed-pose comparison; use the benchmark tool for repeatable measurements.");
        }
    }
    if (state.scene!=2 && state.scene!=5 && ImGui::CollapsingHeader("Ray-query reflections",state.scene==4?0:ImGuiTreeNodeFlags_DefaultOpen)) {
        if (state.scene!=3 && ImGui::Checkbox("Reflections",&state.reflections)) context.SetRayReflections(state.reflections);
        if(state.scene==3)DrawReflectionLab(context,state);
        else if (state.scene==0 || state.scene==4) {
            ImGui::TextWrapped("Edit per-mirror styles in the Mirror style tool above.");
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
            if(ImGui::Combo("##reflection-display",&state.reflectionDisplay,"Shaded result\0History length\0History rejection\0Raw | Spatial | Temporal\0Sample count\0Sampling variance\0Reflected hit classes\0History weight\0Disocclusion candidates\0Reconstruction variance\0Variance source\0")){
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
            bool trackSkinnedHit=context.GetRoughReflectionReport().hitReprojection;
            if(ImGui::Checkbox("Track reflected character motion",&trackSkinnedHit)) context.SetReflectionHitReprojection(trackSkinnedHit);
            bool boundaryFilter=context.GetRoughReflectionReport().boundaryFilter;
            if(ImGui::Checkbox("Protect reflection boundaries",&boundaryFilter)) context.SetReflectionBoundaryFilter(boundaryFilter);
            ImGui::SeparatorText("Variance-guided reconstruction");
            if(ImGui::Button("Preview variance filter")){
                SetRoughComparisonPose(context,state,false);
                state.view=0;context.ConfigurePrepass(state.ao?7:0,10.f);
                state.reflectionTemporal=true;state.reflectionSamples=1;state.denoising=true;state.reflections=true;
                context.SetRayReflections(true);context.SetReflectionDenoise(true);context.ConfigureReflectionSampling(1);
                context.SetReflectionReprojection(true);context.SetReflectionTemporal(true);context.SetReflectionHitReprojection(true);
                context.SetReflectionBoundaryFilter(false);context.ConfigureReflectionVariance(true);context.SetReflectionDisplay(0);
                auto light=context.GetLightControls();light.orbit=false;context.SetLightControls(light);
            }
            auto variance=context.GetRoughReflectionReport();
            ImGui::Text("History: %u frames",variance.historyFrames);
            ImGui::TextWrapped("History state: %s",variance.historyStatus);
            bool varianceEnabled=variance.varianceFilter;
            bool noiseAware=variance.varianceNoiseAware;
            float varianceStrength=variance.varianceStrength,varianceFloor=variance.varianceFloor;
            bool varianceChanged=ImGui::Checkbox("Variance-guided filter",&varianceEnabled);
            varianceChanged=ImGui::Checkbox("Noise-aware edge weights",&noiseAware) || varianceChanged;
            ImGui::TextUnformatted("Smoothing strength");ImGui::SetNextItemWidth(-1);
            varianceChanged=ImGui::SliderFloat("##variance-strength",&varianceStrength,.5f,12.f,"%.1f") || varianceChanged;
            ImGui::TextUnformatted("Variance floor");ImGui::SetNextItemWidth(-1);
            varianceChanged=ImGui::SliderFloat("##variance-floor",&varianceFloor,.000001f,.01f,"%.6f",ImGuiSliderFlags_Logarithmic) || varianceChanged;
            if(varianceChanged){
                context.ConfigureReflectionVariance(varianceEnabled,varianceStrength,varianceFloor,noiseAware);
                if(varianceEnabled){state.denoising=true;context.SetReflectionDenoise(true);}
            }
            const auto showReconstructionView=[&](int mode){state.view=0;context.ConfigurePrepass(state.ao?7:0,10.f);context.SetReflectionDisplay(mode);};
            if(ImGui::Button("Show reconstruction variance"))showReconstructionView(9);
            if(ImGui::Button("Show variance source"))showReconstructionView(10);
            if(ImGui::Button("Show shaded result"))showReconstructionView(0);
            ImGui::TextWrapped("Preview fixes the light, keeps animation live and uses 1 spp. Higher strength allows more smoothing. Switching the filter resets statistics; sliders preserve history. Experimental: quality can regress.");
            ImGui::TextWrapped("Noise-aware: tolerate sampling noise before preserving luminance edges; young history falls back toward the fixed filter. Uncheck to compare the first variance filter without restarting history.");
            if(state.reflectionDisplay==9)ImGui::TextWrapped("Blue to yellow: relative residual variance proxy, including the configured floor. This is not ground-truth error.");
            if(state.reflectionDisplay==10)ImGui::TextWrapped("Blue: young/bootstrap statistics (under four samples). Green: temporal statistics. Gray: no statistics.");
            if(state.reflectionDisplay==6)ImGui::TextWrapped("Orange: dynamic material. Gray: static geometry. Blue: environment. Black: outside receivers.");
            if(state.reflectionDisplay==7)ImGui::TextWrapped("Green intensity shows the pre-clipping history blend weight; zero for rejected history. This is a heuristic, not an error estimate.");
            if(state.reflectionDisplay==8)ImGui::TextWrapped("Orange: receiver/hit discontinuity candidates, including normal changes. This is not an exact disocclusion mask.");
            ImGui::TextWrapped("Experimental planar hit tracking. Unlock animation and enable motion history to compare. Invalid or newly exposed hits reject history; rough reflection motion remains approximate.");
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
    if (ImGui::CollapsingHeader("Ambient occlusion",(state.scene==2 || state.scene==3 || state.scene>=4)?0:ImGuiTreeNodeFlags_DefaultOpen)) {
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
    if(state.scene==5){
        if(const auto* c=context.CharacterController()){
            ImGui::SeparatorText("Stair control");
            if(ImGui::Button("Walk + stairs"))context.StartContinuousStairCourse(state.stairIK);
            if(ImGui::Button("Legacy stair IK / diagnostic"))context.StartManualStairCourse(state.stairIK);
            const bool continuous=c->Current().stairTravel.enabled;
            const bool manual=c->Current().manualStairs || continuous;
            if(continuous){ImGui::Text("%s",c->Current().stairTravel.terrain?"Walking base / terrain IK":CharacterLocomotion::StairTravelName(c->Current().stairTravel.stage));ImGui::TextWrapped("Arrow keys move relative to the camera. Approach any reachable tread from any direction. Stop or turn on the stairs; each foot searches for a supported landing. High walls and unsafe drops block movement.");if(c->Current().stairTravel.blocked)ImGui::TextWrapped("No safe landing in this direction. Change direction or move along the edge.");}
            if(manual){const auto& s=c->Current().stairControl;
                if(!continuous)ImGui::TextWrapped("Up: walk forward. Down: walk backward. At the top, hold Left/Right to turn in planted-foot steps; Up then descends facing downstairs.");
                if(c->Current().manualStairs){const char* action=!s.active?"Standing":s.kind==2?"Turning":c->Current().stairTravel.terrain?(s.kind==3?"Gathering feet":s.goal.y>s.start.y+.01f?"Stepping up":s.goal.y<s.start.y-.01f?"Stepping down":"Walking"):s.kind==1?"Landing placement":s.kind==3?"Floor transition":s.direction>0?"Stepping up":"Stepping down";ImGui::Text("Tread L %d / R %d | %s",s.levels[0],s.levels[1],action);}
                else ImGui::Text("Ground speed %.2f",c->Current().speed);
                ImGui::Text("Facing %.0f deg",glm::degrees(continuous && !c->Current().manualStairs?c->Current().yaw:s.heading));
                const auto& contacts=c->Stairs();
                ImGui::Text("Tread gap L %.3f / R %.3f",contacts.supportGap[0],contacts.supportGap[1]);
                ImGui::TextWrapped("Gap is distance to the selected tread; the swinging shoe is expected to be airborne before landing.");
                ImGui::TextWrapped(continuous?"Release lands the current foot, then gathers onto a supported tread. Walking continues through the stair handoff. Space pauses.":"Release completes the current step / turn sector. Space pauses. Manual stair turning is limited to the top landing.");
            }
            ImGui::TextWrapped("%d treads, rise %.2f / run %.2f model units. Authored walking with terrain foot placement.",StairCourse::Count,StairCourse::Rise,StairCourse::Run);
            if(ImGui::Button("Replay / IK on")){state.stairIK=true;context.StartStairCourse(true);}
            if(ImGui::Button("Replay / IK off")){state.stairIK=false;context.StartStairCourse(false);}
            if(auto* playback=context.Playback()){if(ImGui::Button(playback->playing?"Pause stairs":"Resume stairs"))playback->playing=!playback->playing;}
            bool toeOff=c->Current().stairToeOff;
            ImGui::BeginDisabled(manual);
            if(ImGui::Checkbox("Forefoot pivot / heel rise",&toeOff))context.SetStairToeOff(toeOff);
            ImGui::EndDisabled();
            if(ImGui::Button("Side view")){context.SetStairInspectionView(true);state.skeleton=true;context.SetSkeletonDebug(true);}
            ImGui::SameLine();if(ImGui::Button("Overview"))context.SetStairInspectionView(false);
            if(ImGui::Checkbox("Leg bones through mesh",&state.skeleton))context.SetSkeletonDebug(state.skeleton);
            if(auto* playback=context.Playback()){
                float speed=float(playback->speed);ImGui::SetNextItemWidth(-1);
                if(ImGui::SliderFloat("##stair-rate",&speed,.1f,1.f,"Playback %.2fx"))playback->speed=speed;
            }
            float time=c->Current().stairTime;ImGui::SetNextItemWidth(-1);
            ImGui::BeginDisabled(manual);
            if(ImGui::SliderFloat("##stair-time",&time,0,StairCourse::Duration,"%.3f s"))context.SeekStairCourse(time);
            if(ImGui::Button("< 1/60 s"))context.SeekStairCourse(std::max(0.f,c->Current().stairTime-1.f/60));
            ImGui::SameLine();if(ImGui::Button("1/60 s >"))context.SeekStairCourse(std::min(StairCourse::Duration,c->Current().stairTime+1.f/60));
            ImGui::TextWrapped("%s",StairCourse::StageName(c->Current().stairTime));
            const int active=std::min(StairCourse::Count,int(std::max(0.f,c->Current().stairTime-StairCourse::Delay)/StairCourse::StepSeconds));
            if(StairCourse::Stage(c->Current().stairTime)==StairCourse::Phase::Lift || StairCourse::Stage(c->Current().stairTime)==StairCourse::Phase::Advance || StairCourse::Stage(c->Current().stairTime)==StairCourse::Phase::Land)
                ImGui::Text("Swing %s | support %s",active%2==0?"L":"R",active%2==0?"R":"L");
            ImGui::Text("Knee flex L %.1f / R %.1f deg",c->Stairs().kneeFlex[0],c->Stairs().kneeFlex[1]);
            ImGui::Text("Heel roll L %.1f / R %.1f deg",c->Stairs().heelRoll[0],c->Stairs().heelRoll[1]);
            ImGui::Text("Heel height L %.3f / R %.3f",c->Stairs().heelClearance[0],c->Stairs().heelClearance[1]);
            ImGui::Text("Forefoot error L %.5f / R %.5f",c->Stairs().pivotError[0],c->Stairs().pivotError[1]);
            ImGui::SetNextItemWidth(-1);ImGui::SliderInt("##stair-step",&state.stairInspectStep,0,StairCourse::Count,"Foot move %d (0-4)");
            auto mark=[&](const char* label,float phase){if(ImGui::Button(label))context.SeekStairCourse(StairCourse::Delay+(state.stairInspectStep+phase)*StairCourse::StepSeconds);};
            mark("Lift",.08f);ImGui::SameLine();mark("Land",.65f);ImGui::SameLine();mark("Transfer",.86f);ImGui::SameLine();mark("Push off",.98f);
            ImGui::TextWrapped("Seek/frame-step pauses playback. Markers describe planned contact, not measured force.");
            ImGui::EndDisabled();
            ImGui::Text("Shoe clearance L %.4f R %.4f",c->Stairs().clearance[0],c->Stairs().clearance[1]);
            ImGui::TextWrapped("Fixed treads and a top turn landing. Manual ascent, landing turn and forward/backward descent; no mid-stair turning, navigation or cloth collision. Replay retains the scripted ascent.");
        }
    }
    if(state.scene==4){
        if(ImGui::CollapsingHeader("Character control",ImGuiTreeNodeFlags_DefaultOpen)){
            ImGui::TextWrapped("Movement mode: arrow keys move/turn. Space pauses playback. Flat ground only.");
            if(ImGui::Checkbox("Authored walking",&state.authoredWalk))context.SetAuthoredWalking(state.authoredWalk);
            ImGui::TextWrapped("Changing mode resets the character.");
            if(state.authoredWalk){
                ImGui::TextWrapped("Interactive locomotion uses authored walking as its base. Procedural adaptation is optional.");
                if(const auto* control=context.CharacterController()){
                    const auto& current=control->Current();
                    if(ImGui::Button("Control locomotion")){
                        const auto& preset=GetShowcase(4);context.SetWalkLoopRange(preset.walkLoopStart,preset.walkLoopEnd);context.SetWalkLoopPreview(false);context.ResetCharacterControl();
                        context.SetDualQuaternionSkinning(false);
                        context.SetPhaseStopping(true);
                        if(auto* p=context.Playback()){p->playing=true;p->speed=1;}
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Original full clip")){context.StartWalkSourcePreview();state.loopInspector=false;state.contactInspector=false;}
                    if(current.sourcePreview){
                        ImGui::TextWrapped("Original walking clip at 1x. No Idle blend, IK, foot planning or stance replacement. Holds the last pose; click Original full clip to restart.");
                        float time=current.walkTime;ImGui::SetNextItemWidth(-1);
                        if(ImGui::SliderFloat("##source-time",&time,0,control->WalkDuration(),"Original time %.3f s"))context.SeekWalkLoop(time);
                    }else if(!current.authoredFootLock)ImGui::TextWrapped("Walking phase follows travel. Phase stopping finishes the authored step, brakes movement and retains the landing stance.");
                    auto replay=[&](bool adapted){const auto& preset=GetShowcase(4);context.SetWalkLoopRange(preset.walkLoopStart,preset.walkLoopEnd);context.StartCharacterRoute(adapted);};
                    if(ImGui::Button("Replay authored"))replay(false);
                    ImGui::SameLine();if(ImGui::Button("Replay adapted"))replay(true);
                    if(auto* p=context.Playback()){
                        bool dual=p->dual;if(ImGui::Checkbox("Dual-quaternion skinning",&dual))context.SetDualQuaternionSkinning(dual);
                        ImGui::TextWrapped(dual?"Dual quaternion changes skin deformation; animation keys stay unchanged.":"Linear skinning: standard glTF deformation baseline.");
                    }
                    if(current.routeMode){
                        ImGui::Text("Replay %.2f / %.2f s",current.routeTime,CharacterLocomotion::RouteDuration);
                        ImGui::TextUnformatted(CharacterLocomotion::RouteStage(current.routeTime));
                        ImGui::TextWrapped("Replay controls input. Return to manual for arrow keys.");
                        if(ImGui::Button("Return to manual"))context.StopCharacterRoute();
                    }
                    bool locking=current.authoredFootLock;
                    ImGui::BeginDisabled(current.loopPreview || locking);
                    bool phaseStopping=current.phaseStopping;
                    if(ImGui::Checkbox("Finish authored step on release",&phaseStopping))context.SetPhaseStopping(phaseStopping);
                    if(phaseStopping){
                        bool gather=current.gatherFeet;
                        if(ImGui::Checkbox("Gather feet after landing (resets)",&gather))context.SetGatherFeet(gather);
                        ImGui::Text("Stop: %s",CharacterLocomotion::PhaseStopName(current.phaseStop.stage));
                        float ankle=current.stopAnkleLimit,joints=current.stopJointLimit;
                        if(ImGui::SliderFloat("Ankle correction budget",&ankle,0,.15f,"%.3f units"))context.SetStopCorrectionLimits(ankle,joints);
                        if(ImGui::SliderFloat("Joint correction budget",&joints,0,25,"%.1f deg"))context.SetStopCorrectionLimits(ankle,joints);
                        const auto& d=control->PhaseStopDiagnostics();
                        if(current.phaseStop.gatherPlanned){
                            ImGui::Text("Planned step: %s / gap %.3f",current.phaseStop.gatherSide==0?"L":"R",d.stanceGap);
                            ImGui::Text("Placement error L %.3f / R %.3f",d.placementError[0],d.placementError[1]);
                        }
                        for(size_t side=0;side<2;++side)ImGui::Text("%s: ankle %.3f / joint %.1f / residual %.3f%s",side?"R":"L",d.ankleCorrection[side],d.jointCorrection[side],d.contactError[side],d.limited[side]?" (limited)":"");
                        ImGui::TextWrapped("Budgets limit contact correction during the authored landing. The optional gather step generates new leg targets and transfers body weight; planned travel is separate from these budgets. Short taps use the normal Idle blend.");
                    }
                    ImGui::EndDisabled();
                    ImGui::BeginDisabled(current.loopPreview);
                    if(ImGui::Checkbox("Experimental gait adaptation",&locking))context.SetAuthoredFootLock(locking);
                    ImGui::EndDisabled();
                    ImGui::TextWrapped("Adaptation replans feet, knees, start/stop and standing pose. Leave off to preserve the authored poses.");
                    if(current.authoredFootLock){
                        if(current.start.stage==CharacterLocomotion::State::StartPlan::Step)ImGui::Text("First step: %s",current.start.swing==0?"left":"right");
                        else if(current.start.stage==CharacterLocomotion::State::StartPlan::Handoff)ImGui::TextUnformatted("Entering walking cycle");
                        else ImGui::Text("Gait: %s",current.speed<.001f && current.stop.stage==CharacterLocomotion::State::StopPlan::None?"Ready":CharacterLocomotion::StopStageName(current.stop.stage));
                        const auto& d=control->FootLockDiagnostics();
                        ImGui::TextWrapped(current.loopPreview?"Preview bypasses locking. Exit preview and move.":"Locks horizontal contact and lifts the sole envelope at full IK weight. Draft timing. Vertical plane protection remains during release.");
                        const auto sole=control->AuthoredShoeHeights();
                        ImGui::Text("Sole clearance L %.4f R %.4f",sole[0]-control->ContactGround(),sole[1]-control->ContactGround());
                        ImGui::TextWrapped("Negative clearance means shoe geometry is below the reference plane.");
                        ImGui::Text("Ground lift L %.4f R %.4f",d.groundLift[0],d.groundLift[1]);
                        ImGui::Text("Sole lift L %.4f R %.4f",d.soleLift[0],d.soleLift[1]);
                        ImGui::Text("IK weight L %.2f R %.2f",d.weight[0],d.weight[1]);
                        ImGui::Text("Target error L %.4f -> %.4f",d.sourceError[0],d.error[0]);
                        ImGui::Text("Target error R %.4f -> %.4f",d.sourceError[1],d.error[1]);
                        ImGui::Text("Reach L %.2f R %.2f",d.reach[0],d.reach[1]);
                        ImGui::Text("Release L %s / R %s",CharacterLocomotion::ReleaseName(current.locks[0].reason),CharacterLocomotion::ReleaseName(current.locks[1].reason));
                        ImGui::Text("Turn %u | stop %u | reach %u",current.turnReleases,current.stopReleases,current.reachReleases);
                        ImGui::Text("Pelvis %.3f | clamp %s/%s",d.pelvis,d.clamped[0]?"L":"-",d.clamped[1]?"R":"-");
                        if(auto* p=context.Playback();p && !p->playing)ImGui::TextWrapped("Resume playback to acquire fresh anchors after enabling.");
                    }
                    const bool contactOpen=ImGui::TreeNodeEx("Contact calibration",state.contactInspector?ImGuiTreeNodeFlags_DefaultOpen:0);
                    if(contactOpen){
                        ImGui::TextWrapped(current.authoredFootLock?"Draft timing drives experimental foot locking.":"Draft timing only; no IK or foot locking.");
                        bool labels=current.contactLabels;
                        if(ImGui::Checkbox("Show draft labels",&labels))context.SetContactLabels(labels);
                        ImGui::TextWrapped("Phase 0-1; in > out wraps. End is exclusive.");
                        for(size_t side=0;side<2;++side){
                            auto window=current.supportWindows[side];ImGui::SetNextItemWidth(150.f);
                            if(ImGui::DragFloat2(side==0?"L in/out":"R in/out",&window.x,.005f,0,1,"%.3f")){
                                const float a=window.x==1?0:window.x,b=window.y==1?0:window.y;
                                if(a!=b)context.SetContactWindow(side,window.x,window.y);
                            }
                        }
                        float offset=current.groundOffset;ImGui::SetNextItemWidth(130.f);
                        if(ImGui::SliderFloat("Ground delta",&offset,-.2f,.2f,"%.3f"))context.SetContactGround(offset);
                        if(ImGui::Button("Idle reference"))context.SetContactGround(0);
                        ImGui::SameLine();
                        const auto& samples=control->WalkTrajectory();float low=control->WalkGround();
                        for(const auto& sample:samples)for(float y:sample.shoeMinY)low=std::min(low,y);
                        if(ImGui::Button("Sampled minimum"))context.SetContactGround(low-control->WalkGround());
                        Panel("Contact calibration",{left+12,top+46},{std::max(120.f,std::min(370.f,w-left-right-24)),380});
                        ImGui::TextUnformatted("DRAFT CONTACT CALIBRATION");
                        ImGui::Text("Reference Y %.3f | phase %.3f",control->ContactGround(),control->WalkPhase());
                        auto* draw=ImGui::GetWindowDrawList();
                        const ImU32 support=IM_COL32(70,215,125,255),swing=IM_COL32(255,165,65,255),unknown=IM_COL32(115,125,135,255);
                        for(size_t side=0;side<2;++side){
                            ImGui::Text("%s: %s",side==0?"LEFT":"RIGHT",!control->ContactLabelsActive()?"UNLABELED":control->DraftSupport(side)?"SUPPORT (draft)":"SWING (draft)");
                            const auto pos=ImGui::GetCursorScreenPos();const float width=ImGui::GetContentRegionAvail().x;
                            for(int i=0;i<100;++i){const bool stance=CharacterLocomotion::InContactWindow((i+.5f)/100,current.supportWindows[side]);
                                draw->AddRectFilled({pos.x+width*i/100,pos.y},{pos.x+width*(i+1)/100,pos.y+10},!control->ContactLabelsActive()?unknown:stance?support:swing);
                            }
                            const float cursor=pos.x+width*control->WalkPhase();draw->AddLine({cursor,pos.y-2},{cursor,pos.y+12},IM_COL32(255,255,255,255),2);
                            ImGui::Dummy({width,13});
                        }
                        const auto height=control->AuthoredShoeHeights();
                        ImGui::Text("Shoe / reference L %.3f R %.3f",height[0]-control->ContactGround(),height[1]-control->ContactGround());
                        ImGui::TextUnformatted("Shoe minimum height / loop phase");
                        const auto pos=ImGui::GetCursorScreenPos();const ImVec2 size(ImGui::GetContentRegionAvail().x,70);
                        float minY=control->ContactGround(),maxY=minY;
                        for(const auto& sample:samples)for(float y:sample.shoeMinY){minY=std::min(minY,y);maxY=std::max(maxY,y);}
                        auto yAt=[&](float y){return pos.y+size.y-4-(size.y-8)*(y-minY)/std::max(.01f,maxY-minY);};
                        draw->AddRectFilled(pos,{pos.x+size.x,pos.y+size.y},IM_COL32(30,38,47,255));
                        draw->AddLine({pos.x,yAt(control->ContactGround())},{pos.x+size.x,yAt(control->ContactGround())},IM_COL32(220,220,220,255));
                        const ImU32 colors[]={IM_COL32(40,210,225,255),IM_COL32(255,170,60,255)};
                        for(size_t side=0;side<2;++side)for(size_t i=1;i<samples.size();++i)
                            draw->AddLine({pos.x+size.x*(i-1)/(samples.size()-1),yAt(samples[i-1].shoeMinY[side])},{pos.x+size.x*i/(samples.size()-1),yAt(samples[i].shoeMinY[side])},colors[side],1.5f);
                        ImGui::Dummy(size);
                        ImGui::TextWrapped(current.authoredFootLock?"Green support / orange swing = draft. Ground reference drives IK targets. Markers show stored anchors. Idle/blends are unlabeled.":"Green support / orange swing = draft. Height: cyan L / orange R. Reference does not move geometry. Idle/blends are unlabeled.");
                        ImGui::End();ImGui::TreePop();
                    }
                    if(ImGui::TreeNodeEx("Loop inspection",state.loopInspector?ImGuiTreeNodeFlags_DefaultOpen:0)){
                        bool preview=current.loopPreview;
                        if(ImGui::Checkbox("In-place preview",&preview))context.SetWalkLoopPreview(preview);
                        float start=current.loopStart,end=control->LoopEnd();
                        ImGui::SetNextItemWidth(130.f);
                        if(ImGui::SliderFloat("Loop in",&start,0,end-.02f,"%.3f s"))context.SetWalkLoopRange(start,end);
                        ImGui::SetNextItemWidth(130.f);
                        if(ImGui::SliderFloat("Loop out",&end,start+.02f,control->WalkDuration(),"%.3f s"))context.SetWalkLoopRange(start,end);
                        if(ImGui::Button("Full clip"))context.SetWalkLoopRange(0,control->WalkDuration());
                        if(ImGui::Button("Show start")){context.SetWalkLoopPreview(true);context.SeekWalkLoop(current.loopStart);}
                        ImGui::SameLine();
                        if(ImGui::Button("Show end")){context.SetWalkLoopPreview(true);context.SeekWalkLoop(control->LoopEnd());}
                        if(current.loopPreview){
                            float cursor=current.loopStart+current.walkTime;ImGui::SetNextItemWidth(130.f);
                            if(ImGui::SliderFloat("Clip time",&cursor,current.loopStart,control->LoopEnd(),"%.3f s"))context.SeekWalkLoop(cursor);
                            if(auto* playback=context.Playback()){
                                if(ImGui::Button(playback->playing?"Pause loop":"Play loop"))playback->playing=!playback->playing;
                                ImGui::SameLine();if(ImGui::Button("0.25x"))playback->speed=.25;
                            }
                        }
                        if(!contactOpen){
                        Panel("Walk trajectory",{left+12,top+46},{std::max(120.f,std::min(350.f,w-left-right-24)),370});
                        ImGui::TextUnformatted("SOLE PROXY TRAJECTORIES");
                        const auto& tracks=control->WalkTrajectory();
                        float lowestProxy=tracks.front().feet[0].y;
                        for(const auto& sample:tracks)for(const auto& foot:sample.feet)lowestProxy=std::min(lowestProxy,foot.y);
                        ImGui::Text("End gap L %.3f / R %.3f",glm::length(tracks.front().feet[0]-tracks.back().feet[0]),glm::length(tracks.front().feet[1]-tracks.back().feet[1]));
                        ImGui::TextWrapped("Left cyan / right orange. Rig X / height.");
                        float minX=tracks.front().feet[0].x,maxX=minX,minY=control->WalkGround(),maxY=minY;
                        for(const auto& sample:tracks)for(const auto& foot:sample.feet){minX=std::min(minX,foot.x);maxX=std::max(maxX,foot.x);minY=std::min(minY,foot.y);maxY=std::max(maxY,foot.y);}
                        const auto origin=ImGui::GetCursorScreenPos();const ImVec2 size(ImGui::GetContentRegionAvail().x,120);
                        auto point=[&](glm::vec3 p){return ImVec2(origin.x+6+(size.x-12)*(p.x-minX)/std::max(.01f,maxX-minX),origin.y+size.y-6-(size.y-12)*(p.y-minY)/std::max(.01f,maxY-minY));};
                        auto* draw=ImGui::GetWindowDrawList();draw->AddRectFilled(origin,{origin.x+size.x,origin.y+size.y},IM_COL32(15,20,28,255));
                        const float ground=point({0,control->WalkGround(),0}).y;
                        draw->AddLine({origin.x,ground},{origin.x+size.x,ground},IM_COL32(130,140,150,255));
                        const ImU32 colors[]={IM_COL32(40,210,225,255),IM_COL32(255,170,60,255)};
                        for(size_t side=0;side<2;++side){
                            for(size_t i=1;i<tracks.size();++i)draw->AddLine(point(tracks[i-1].feet[side]),point(tracks[i].feet[side]),colors[side],1.5f);
                            const auto a=point(tracks.front().feet[side]),b=point(tracks.back().feet[side]);
                            draw->AddRectFilled({a.x-3,a.y-3},{a.x+3,a.y+3},colors[side]);draw->AddCircle(b,4,colors[side]);
                            const size_t index=std::min(tracks.size()-1,size_t(current.walkTime/(control->LoopEnd()-current.loopStart)*(tracks.size()-1)));
                            draw->AddCircleFilled(point(tracks[index].feet[side]),3,IM_COL32(255,255,255,255));
                        }
                        ImGui::Dummy(size);
                        ImGui::Text("Lowest proxy / ground: %.3f",lowestProxy-control->WalkGround());
                        ImGui::TextWrapped("Square start / ring end / white cursor. Ground: Idle. Proxy paths do not prove ground contact or a seamless cycle.");
                        ImGui::End();
                        }
                        ImGui::TreePop();
                    }
                    ImGui::Text("%s cruise %.2f units/s",current.autoStride?"Fitted":"Reference",current.referenceSpeed);
                    if(ImGui::Button("Fit stride from clip"))context.FitWalkStride();
                    ImGui::Text("Cycle travel %.2f | step ~%.2f",control->WalkCycleDistance(),control->WalkCycleDistance()*.5f);
                    ImGui::Text("Speed %.2f | blend %.2f",current.speed,current.loopPreview?1.f:current.walkBlend);
                    ImGui::Text("Clip time %.2f s",current.loopStart+current.walkTime);
                    ImGui::TextWrapped("Stride fit uses backward foot travel; unequal source steps can still slide. Grid spacing: 1 model unit.");


                }
            } else ImGui::TextWrapped("Procedural gait from Idle, with optional contact IK.");
            if(auto* playback=context.Playback()){
                if(ImGui::Button(playback->playing?"Pause movement":"Resume movement"))playback->playing=!playback->playing;
                float speed=float(playback->speed);
                ImGui::SetNextItemWidth(130.f);
                if(ImGui::SliderFloat("Movement pace",&speed,.25f,2.f))playback->speed=speed;
            }
            if(ImGui::Button("Reset character"))context.ResetCharacterControl();
            ImGui::BeginDisabled(state.authoredWalk);
            if(ImGui::Checkbox("Leg IK",&state.legIk))context.SetLegIkEnabled(state.legIk);
            if(ImGui::Checkbox("Skeleton & contacts",&state.skeleton))context.SetSkeletonDebug(state.skeleton);
            ImGui::EndDisabled();
        }
    } else if (auto* playback=context.Playback();playback && state.scene!=5) {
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
    ImGui::TextUnformatted(SceneName(state.scene)); ImGui::SameLine(); ImGui::TextColored(accent,state.motionReview?" / REVIEW: 60 Hz / 1x":" / LIVE"); ImGui::End();
    if(state.scene==4){
        if(const auto* controller=context.CharacterController();controller && controller->ContactLabelsActive()){
            const auto points=context.CharacterFootScreen();const auto region=Viewport(int(w),int(h));
            auto* draw=ImGui::GetForegroundDrawList();draw->PushClipRect({region.x,region.y},{region.x+region.z,region.y+region.w},true);
            for(size_t side=0;side<2;++side)if(points[side].z>0){
                const bool released=controller->Current().authoredFootLock && controller->Current().locks[side].blocked;
                const auto color=controller->DraftSupport(side) && !released?IM_COL32(70,215,125,255):IM_COL32(255,165,65,255);
                const ImVec2 point(points[side].x,points[side].y);draw->AddCircle(point,7,color,16,2);
                const char* label=side==0?(released?"L release*":controller->DraftSupport(side)?"L support*":"L swing*"):(released?"R release*":controller->DraftSupport(side)?"R support*":"R swing*");
                draw->AddText({point.x+(side==0?-90.f:12.f),point.y-20},color,label);
            }
            draw->PopClipRect();
        }
    }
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
    const auto as=context.GetRayAsReport();
    if(as.available && as.dynamic){
        if(m_AsRevision!=as.revision){m_AsRevision=as.revision;m_MeanTotal=0;m_HistoryOffset=0;std::fill(std::begin(m_History),std::end(m_History),0.f);}
        if(!as.timingValid)valid=false;
    }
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
        if(as.available && as.dynamic && (state.scene==0 || state.scene==4)){
            labels[1]="Triangle gather";values[1]=timing.gatherMs;
            labels[2]=as.rebuild?"BLAS rebuild":"BLAS refit";values[2]=timing.blasUpdateMs;
            labels[3]="TLAS update";values[3]=timing.tlasUpdateMs;
            labels[4]="AS total";values[4]=timing.accelerationUpdateMs;
        }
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
