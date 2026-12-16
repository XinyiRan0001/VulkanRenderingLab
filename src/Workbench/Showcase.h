#pragma once
#include <array>
#include <cstdint>

class VulkanContext;

enum class ShowcaseTechnique { MirrorStyles, Reflections, AmbientOcclusion, Denoising, SampleBudget, Occlusion, Culling, Shadows, AdaptiveSampling, HitHistory, TemporalHistory, LegIk, StairIk };
struct ShowcaseStep {
    const char* title;
    const char* observation;
    const char* limitation;
    ShowcaseTechnique technique;
};
struct ShowcasePreset {
    const char* name;
    const char* purpose;
    const char* asset;
    const char* animation;
    bool rayQuery, roughReflections, mixedGeometry;
    uint32_t instances;
    float yaw, pitch;
    std::array<ShowcaseStep,3> steps;
    float walkLoopStart=0,walkLoopEnd=-1;
};
struct WorkbenchState {
    int scene = 0, requestedScene = -1, tourStep = 0;
    bool ao = true, temporalAo = false, halfAo = false, styles = true, reflections = true;
    bool stairIK=true;
    int stairInspectStep=0,motionReview=0;
    bool legIk = true, skeleton = false, authoredWalk = true, loopInspector = false, contactInspector = false;
    bool culling = true, occlusion = true, denoising = true;
    int view = 0, shadow = 3, aoSamples = 32, reflectionSamples = 8;
    float radius = .5f, bias = .025f;
    int reflectionDisplay = 0;
    bool reflectionTemporal = false;
    int labPolicy=0,labPreset=1;
    bool labPlaying=true,labHitHistory=true;
    double labTime=0;
    uint32_t labRevision=1;
    bool help = false, visibilityInspector = false, roughPoseLocked = false;
    int selectedMirror=0;
    char mirrorPresetPath[256]="build/mirror-styles.vrlmirrors";
    int inspectorGroup = 0, inspectorInstance = -1, inspectorMip = 0;
};
constexpr int ShowcaseCount = 6;
const ShowcasePreset& GetShowcase(int id);
const ShowcasePreset& SelectShowcase(WorkbenchState&,int id);
void RequestShowcase(WorkbenchState&,int id);
void RequestShowcaseReset(WorkbenchState&);
bool TechniqueEnabled(const WorkbenchState&,ShowcaseTechnique);
void ApplyShowcaseTechnique(VulkanContext&,WorkbenchState&,ShowcaseTechnique,bool enabled);

struct RoughComparisonPreset { const char* label; int samples; bool filtered; };
constexpr int RoughComparisonCount=4;
const RoughComparisonPreset& GetRoughComparison(int id);
void SetRoughComparisonPose(VulkanContext&,WorkbenchState&,bool locked);
void ApplyRoughComparison(VulkanContext&,WorkbenchState&,int preset);
void ApplyReflectionLabPolicy(VulkanContext&,WorkbenchState&,int policy);
void ApplyReflectionLabPreset(VulkanContext&,WorkbenchState&,int preset);
void AdvanceReflectionLab(VulkanContext&,WorkbenchState&,double delta);
const char* ReflectionLabPolicyName(int policy);
const char* ReflectionLabPresetName(int preset);
double ReflectionLabOffset(int preset,double time);
void DrawReflectionLab(VulkanContext&,WorkbenchState&);
