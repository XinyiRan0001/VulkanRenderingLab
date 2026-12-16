#pragma once
#include "Vertex.h"
#include "PoseControls.h"
#include "VisibilityStatistics.h"
#include "ReflectionStatistics.h"
#include "../Rendering/MirrorStyleConfig.h"

#define GLFW_INCLUDE_VULKAN

#include "RenderObject.h"
#include "EnvironmentRenderPass.h"
#include "EnvironmentFramebuffer.h"
#include "HDRToCubemapPipeline.h"
#include "HDRToCubemapDescriptorManager.h"
#include "PrefilterFramebuffer.h"
#include "PrefilterPipeline.h"
#include "PrefilterDescriptorManager.h"
#include "BRDFLUTRenderPass.h"
#include "BRDFLUTFramebuffer.h"
#include "BRDFLUTPipeline.h"
#include "IrradianceRenderPass.h"
#include "IrradianceFramebuffer.h"
#include "IrradiancePipeline.h"
#include "IrradianceDescriptorManager.h"

#include "UniformBufferObject.h"
#include <vector>
#include <array>
#include <string>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <memory>
#include <functional>
#include "AnimationControls.h"


class AnimationRig;
class GpuSkinning;
class Window;
class PhysicalDevice;
class LogicalDevice;
class Swapchain;
class RenderPass;
class Framebuffer;
class CommandManager;
class Renderer;
class GpuCulling;
class HiZ;
class ScenePrepass;
class HiZInspector;
class FrustumDebug;
class LegIK;
class CharacterLocomotion;
class GraphicsPipeline;
class AnimationPanel;
class Workbench;
struct WorkbenchState;
class RayQueryReflections;
class RoughReflectionFilter;
class Buffer;
class Image;
class DescriptorManager;
class DescriptorSetLayout;
class TextureImage;
class ShadowRenderPass;
class ShadowFramebuffer;
class ShadowPipeline;
class SkyboxPipeline;

class FinalTaa;
class VulkanContext
{
public:
    explicit VulkanContext(Window& window, const std::string& scenePath = "", uint32_t stressCount = 0, bool verifyCulling = false, bool occlusionScene = false, bool mixedScene = false, bool verifyPrepass = false, bool halfAo=false, bool aoMotionScene=false, const std::string& animatedPath="", bool rayScene=false, bool verifyRay=false, bool roughRayScene=false, const std::string& legIkSide="", bool splitRayBlas=false, bool deviceLocalRayTriangles=false, bool deviceLocalSkinningOutput=false, bool deviceLocalSkinningInput=false, bool deviceLocalSkinningDelta=false, bool reflectionMotionScene=false,bool stairsScene=false,bool verifySkinningOnly=false);
    ~VulkanContext();
    void UpdateUniformBuffer();
    void ConfigurePrepass(int mode,float range=10.f);
    void ResetMotionHistory();
    void SetTemporalAo(bool enabled);
    void SetVaryingAoSampling(bool enabled);
    void SetAoHistoryView(int mode);
    void SetAdaptiveAo(bool enabled);
    void SetMotionTestOffset(float offset);
    void SetAoBoxOffset(float offset);
    void SetAnimationClip(const std::string& name);
    void SetLegIkEnabled(bool enabled);
    void ResetCharacterControl();
    void SetAuthoredWalking(bool enabled);
    void SetWalkReferenceSpeed(float speed);
    void FitWalkStride();
    void SetWalkLoopRange(float start,float end);
    void SetWalkLoopPreview(bool enabled);
    void StartWalkSourcePreview();
    void SeekWalkLoop(float time);
    void SetAuthoredFootLock(bool enabled);
    void SetPhaseStopping(bool enabled);
    void SetGatherFeet(bool enabled);
    void SetStopCorrectionLimits(float ankle,float degrees);
    void StartStairCourse(bool ik=true);
    void StartManualStairCourse(bool ik=true);
    void StartContinuousStairCourse(bool ik=true,bool terrain=true);
    void SeekStairCourse(float seconds);
    void SetStairToeOff(bool enabled);
    void SetStairInspectionView(bool side);
    void SetMotionReviewView(bool stairs,int view=0,bool navigation=false);
    void StartCharacterRoute(bool footLock,double startTime=0);
    void StopCharacterRoute();
    void SetContactGround(float offset);
    void SetContactWindow(size_t side,float start,float end);
    void SetContactLabels(bool enabled);
    std::array<glm::vec3,2> CharacterFootScreen() const;
    const CharacterLocomotion* CharacterController() const{return m_CharacterControl.get();}
    void SetSkeletonDebug(bool enabled){m_ControlDebug=enabled;}
    void SetDualQuaternionSkinning(bool enabled);
    void SetSurfaceSkinningNormals(bool enabled);
    void SetAnimationTime(float seconds){m_AnimationControls.Seek(seconds);}
    void AdvanceAnimation(double seconds);
    void RunPosePanelTest(int frame);
    void SetPostureConfigPath(const std::string& path){m_PoseControls.configPath=path;}
    void SetCharacterControlInput(glm::vec3 direction){m_ControlTestInput=direction;m_ControlTestOverride=true;}
    AnimationControls* Playback(){return m_AnimationRig?&m_AnimationControls:nullptr;}
    void SetRayReflections(bool enabled,int debug=0);
    void SetMirrorStyles(bool enabled);
    void SetReflectionDenoise(bool enabled);
    void SetReflectionHitGuidance(bool enabled);
    void SetReflectionTemporal(bool enabled);
    void SetReflectionReprojection(bool enabled);
    void SetReflectionDisplay(int mode);
    void SetReflectionAdaptive(bool enabled);
    void SetReflectionAdaptiveTemporal(bool enabled);
    void SetReflectionObjectOffset(float offset);
    void SetReflectionHitReprojection(bool enabled);
    void SetReflectionBoundaryFilter(bool enabled);
    void ConfigureReflectionVariance(bool enabled,float strength=4.f,float floor=.0001f,bool noiseAware=true);
    void SetReflectionHistoryBilinear(bool enabled);
    void SetReflectionHistorySupport(int policy);
    void SetReflectionFixedPhase(bool enabled);
    void ConfigureReflectionSampling(int samples,const std::string& dumpPath="",bool furnace=false);
    void ConfigureTaa(bool enabled,bool jitter,const std::string& dump="");
    void SetTaaEnabled(bool enabled);
    void ConfigureAo(float radius,float bias,int samples,bool planeAware=true);
    VkExtent2D Extent() const;
    bool NeedsRebuild() const;
    void StartAoTiming(const std::string& path,int warmup,int samples);
    void SetRayGatherAll(bool enabled);
    void SetRayBlasRebuild(bool enabled);
    struct RayAsReport {
        bool available=false,dynamic=false,updates=false,rebuild=false,split=false,timingValid=false;
        uint64_t revision=0;
        double blasMs=0,tlasMs=0,totalMs=0;
    };
    RayAsReport GetRayAsReport() const;
    struct LightControls {
        bool enabled=true,orbit=true,environment=true;
        glm::vec3 position{2.8f,2.5f,0};
        float intensity=7.f,softness=18.f;
        bool mirrorSoftShadows=false,mirrorShadowPreview=false;
        float mirrorShadowRadius=.25f;
        int mirrorShadowSamples=8;
    };
    LightControls GetLightControls() const;
    void SetLightControls(const LightControls&);
    void ResetLightControls();
    MirrorStyles::Library GetMirrorPresets() const;
    void SetMirrorPresets(const MirrorStyles::Library&);
    void SaveMirrorPresets(const std::string& path) const;
    void LoadMirrorPresets(const std::string& path);
    void ConfigureFixedRayPose(bool reuseUpdates);
    void StartRayTiming(const std::string& path, int warmup, int samples);
    bool AoTimingActive() const { return m_AoTimingActive; }
    bool HalfAo() const { return m_HalfAo; }
    void SetHalfAo(bool half) { if(m_HalfAo!=half){m_HalfAo=half;m_AoRebuild=true;} }
    std::function<void(VulkanContext&)> SaveRuntimeState() const;
    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    VkSurfaceKHR GetSurface() const { return m_Surface; }
    RoughReflectionReport GetRoughReflectionReport() const;
    VisibilityReport GetVisibilityReport() const;
    void ConfigureVisibilityInspector(bool enabled,int group=0,int instance=-1,int mip=0);
    void EnableWorkbench(std::shared_ptr<WorkbenchState>);
    void ResetWorkbenchCamera();
    void SetWorkbenchShadow(int mode) { m_ShadowMode=mode; }
    void DrawFrame();
    void UpdateWindowTitle(double deltaTime);
    void ToggleSkybox();
    void ConfigureShadowDiagnostic(int shadowMode, float yawDegrees, float pitchDegrees, bool paused);
    void CaptureNextFrame(const std::string& path);
    void ConfigureCullingCamera(float distance, float targetOffsetX);
    void StartCullingObserver();
    void ConfigureHiZInspector(bool enabled, int instance = -1, int mip = 0, int group = 0);
    void RunCullingBenchmark(const std::string& path, int warmup, int samples, int repeats, bool captures = false);
    void SetOcclusion(bool enabled) { m_OcclusionEnabled=enabled; }
    void SetCulling(bool enabled, bool verify);
    void FinishDiagnostics();
    void SetInspection(int materialView, int lightingView, float environmentDegrees);

private:
    void UpdateWorkbenchInspectorRegion();
    std::unique_ptr<Workbench> m_Workbench;
    std::shared_ptr<WorkbenchState> m_WorkbenchState;
    std::unique_ptr<AnimationRig> m_AnimationRig;
    std::unique_ptr<GpuSkinning> m_Skinning;
    std::unique_ptr<AnimationPanel> m_AnimationPanel;
    std::unique_ptr<LegIK> m_LegIk;
    std::unique_ptr<CharacterLocomotion> m_CharacterControl;
    glm::vec3 m_ControlTestInput{};
    bool m_ControlTestOverride=false,m_ControlDebug=false,m_FixedMotionReview=false;
    PoseControls m_PoseControls;
    void ApplyPosture();
    std::unique_ptr<FrustumDebug> m_LegIkOverlay;
    glm::mat4 m_CharacterPlacement{1};
    glm::mat4 m_CharacterDebugVP{1};
    bool m_LegIkEnabled=true,m_VerifyLegIk=false;
    AnimationControls m_AnimationControls;
    bool AnimationPointer(double x,double y,int action);
    size_t m_AnimationClip=0;
    float m_AnimationTime=0;
    glm::mat4 m_MotionTestBase{1};
    bool m_MotionTestInitialized=false;
    bool m_ReuseRayAfterSubmission = false;
    bool m_HalfAo=false,m_AoRebuild=false,m_AoTimingActive=false;
    Window& m_Window;
    bool m_IsGltfScene = false;
    bool m_MixedScene = false;

    VkInstance m_Instance = VK_NULL_HANDLE;
    VkSurfaceKHR m_Surface = VK_NULL_HANDLE;
    VkSampler m_ShadowSampler = VK_NULL_HANDLE;

    std::unique_ptr<PhysicalDevice> m_PhysicalDevice;
    std::unique_ptr<LogicalDevice> m_LogicalDevice;
    std::unique_ptr<RayQueryReflections> m_Reflections;
    std::unique_ptr<RoughReflectionFilter> m_RoughFilter;
    std::unique_ptr<FinalTaa> m_Taa;
    int m_RoughTimedPolicy=0,m_RoughTimedSamples=0;
    uint32_t m_RoughTimingTag=0;
    std::unique_ptr<Swapchain> m_Swapchain;
    std::unique_ptr<RenderPass> m_RenderPass;
    std::unique_ptr<DescriptorSetLayout>
    m_DescriptorSetLayout;
    std::unique_ptr<GraphicsPipeline> m_GraphicsPipeline;
    std::unique_ptr<Image> m_DepthImage;
    std::unique_ptr<Image> m_ShadowDepthImage;
    std::unique_ptr<ShadowRenderPass> m_ShadowRenderPass;
    std::unique_ptr<ShadowFramebuffer> m_ShadowFramebuffer;
    std::unique_ptr<Framebuffer> m_Framebuffer;
    std::unique_ptr<CommandManager> m_CommandManager;
    std::unique_ptr<Renderer> m_Renderer;
    std::unique_ptr<Buffer> m_VertexBuffer;
    uint32_t m_ReflectionMovingVertices=0;
    std::vector<Vertex> m_ReflectionBaseVertices,m_ReflectionCurrentVertices;
    std::vector<float> m_ReflectionSubmittedVertices;
    std::unique_ptr<Buffer> m_IndexBuffer;
    std::unique_ptr<Buffer> m_UniformBuffer;
    std::unique_ptr<Buffer> m_InstanceBuffer;
    std::unique_ptr<HiZ> m_HiZ;
    std::unique_ptr<ScenePrepass> m_ScenePrepass;
    std::unique_ptr<HiZInspector> m_HiZInspector;
    std::unique_ptr<GpuCulling> m_GpuCulling;
    std::unique_ptr<TextureImage> m_TextureImage;
    std::vector<std::unique_ptr<TextureImage>> m_MaterialImages;
    std::unique_ptr<TextureImage> m_HDRTextureImage;
    std::unique_ptr<HDRToCubemapPipeline>
        m_HDRToCubemapPipeline;
    std::unique_ptr<HDRToCubemapDescriptorManager>
        m_HDRToCubemapDescriptorManager;
    std::unique_ptr<PrefilterFramebuffer>
        m_PrefilterFramebuffer;
    std::unique_ptr<PrefilterPipeline>
        m_PrefilterPipeline;
    std::unique_ptr<PrefilterDescriptorManager>
        m_PrefilterDescriptorManager;
    std::unique_ptr<TextureImage> m_EnvironmentCubemap;
    std::unique_ptr<TextureImage> m_PrefilteredEnvironmentCubemap;
    std::unique_ptr<TextureImage>
        m_BRDFLUT;
    std::unique_ptr<BRDFLUTRenderPass>
        m_BRDFLUTRenderPass;

    std::unique_ptr<BRDFLUTFramebuffer>
        m_BRDFLUTFramebuffer;
    std::unique_ptr<BRDFLUTPipeline>
        m_BRDFLUTPipeline;

    std::unique_ptr<TextureImage>
        m_IrradianceCubemap;

    std::unique_ptr<IrradianceRenderPass>
        m_IrradianceRenderPass;

    std::unique_ptr<IrradianceFramebuffer>
        m_IrradianceFramebuffer;

    std::unique_ptr<IrradiancePipeline>
        m_IrradiancePipeline;

    std::unique_ptr<IrradianceDescriptorManager>
        m_IrradianceDescriptorManager;

    std::unique_ptr<EnvironmentRenderPass>
        m_EnvironmentRenderPass;

    std::unique_ptr<EnvironmentFramebuffer>
        m_EnvironmentFramebuffer;
    std::unique_ptr<DescriptorManager> m_DescriptorManager;
    std::unique_ptr<ShadowPipeline> m_ShadowPipeline;
    std::unique_ptr<SkyboxPipeline> m_SkyboxPipeline;

    glm::vec3 m_CameraTarget{0.0f, 0.8f, 0.0f};
    int m_MaterialView = 0;
    int m_LightingView = 0;
    float m_EnvironmentRotation = 0.0f;
    bool m_BenchmarkDirect = false;
    bool m_CullingFrozen = false;
    bool m_FrozenCameraValid = false;
    UniformBufferObject m_FrozenCamera{};
    std::unique_ptr<FrustumDebug> m_FrustumDebug;
    bool m_CullingEnabled = true;
    bool m_OcclusionEnabled = true;
    bool m_VerifyCulling = false;
    uint32_t m_StressCount = 0;
    float m_DefaultCameraDistance = 3.5f;
    float m_CameraYaw = 0.0f;
    float m_CameraPitch = 0.15f;
    float m_CameraDistance = 3.5f;

    bool m_IsDragging = false;

    double m_LastMouseX = 0.0;
    double m_LastMouseY = 0.0;

    int m_ShadowMode = 3;

    double m_LastTitleUpdateTime = 0.0;
    double m_FrameTimeAccumulator = 0.0;
    int m_FrameCount = 0;

    bool m_PointLightEnabled = true;
    bool m_PointLightAnimationEnabled = true;
    bool m_EnableSkybox = true;
    bool m_EnableEnvironmentLighting = true;
    float m_Exposure = 1.0f;


    float m_PointLightAngle = 0.0f;
    float m_PointLightIntensity=7.f,m_ShadowSoftness=18.f;
    bool m_MirrorSoftShadows=false,m_MirrorShadowPreview=false;
    float m_MirrorShadowRadius=.25f;
    int m_MirrorShadowSamples=8;
    double m_LastLightUpdateTime = 0.0;
    
    glm::vec3 m_ManualPointLightPosition{
    2.0f,
    1.5f,
    0.0f
    };

    bool m_ManualPointLightControl = false;
private:
    void CreateInstance();
    void CreateSurface();
    void SetupCameraControls();
    void CreateShadowSampler();
    void GenerateEnvironmentCubemap();
    void GeneratePrefilteredEnvironmentCubemap();
    void GenerateBRDFLUT();
    void GenerateIrradianceCubemap();
};
