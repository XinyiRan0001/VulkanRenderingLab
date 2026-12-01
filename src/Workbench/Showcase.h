#pragma once
#include <array>
#include <cstdint>

class VulkanContext;

enum class ShowcaseTechnique { MirrorStyles, Reflections, AmbientOcclusion, Denoising, SampleBudget, Occlusion, Culling, Shadows };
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
};
struct WorkbenchState {
    int scene = 0, requestedScene = -1, tourStep = 0;
    bool ao = true, temporalAo = false, halfAo = false, styles = true, reflections = true;
    bool culling = true, occlusion = true, denoising = true;
    int view = 0, shadow = 3, aoSamples = 32, reflectionSamples = 8;
    float radius = .5f, bias = .025f;
    bool help = false, visibilityInspector = false;
    int inspectorGroup = 0, inspectorInstance = -1, inspectorMip = 0;
};
constexpr int ShowcaseCount = 3;
const ShowcasePreset& GetShowcase(int id);
const ShowcasePreset& SelectShowcase(WorkbenchState&,int id);
void RequestShowcase(WorkbenchState&,int id);
void RequestShowcaseReset(WorkbenchState&);
bool TechniqueEnabled(const WorkbenchState&,ShowcaseTechnique);
void ApplyShowcaseTechnique(VulkanContext&,WorkbenchState&,ShowcaseTechnique,bool enabled);
