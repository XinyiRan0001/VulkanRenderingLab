#include "Showcase.h"
#include <stdexcept>

namespace {
const std::array<ShowcasePreset,ShowcaseCount> Presets{{
    {"Animated mirrors",
     "One GPU-skinned character feeds raster rendering and dynamic ray-query mirrors. Each mirror keeps its own shading style.",
     "assets/models/character/character.glb","Hello",true,false,false,0,20,14,{{
         {"Mirror-specific shading","Compare PBR mirrors with Toon and cool/warm reflections. Watch the reflected character and the reflection inside the other mirror.","Stylized mirror shading is an artistic model, not physically based transport.",ShowcaseTechnique::MirrorStyles},
         {"Dynamic ray-query reflections","Pause or play the character, then toggle reflections. Both mirrors follow the same GPU-deformed geometry.","Bounded mirror paths and alpha-cutout approximations limit the reflected scene.",ShowcaseTechnique::Reflections},
         {"Contact shading with SSAO","Compare indirect contact shading near the feet and nearby surfaces. AO changes lighting rather than reflected geometry.","Screen-space AO only sees captured depth; off-screen occluders are unavailable.",ShowcaseTechnique::AmbientOcclusion}
     }}},
    {"Rough reflections",
     "BRDF-weighted ray queries and geometry-guided filtering reconstruct reflections across panels with increasing roughness.",
     "assets/models/character/character.glb","Hello",true,true,false,0,0,14,{{
         {"Guided reflection filtering","Pause animation and compare raw reflection noise with the filtered result on rough panels.","Filtering trades noise for spatial detail; motion history uses conservative rejection and can lose fine detail.",ShowcaseTechnique::Denoising},
         {"Reflection sampling budget","Compare one sample with eight samples per pixel. Inspect rough surfaces and the GPU main/trace cost.","Changing sample count is a quality/cost tradeoff, not an equivalent-image optimization.",ShowcaseTechnique::SampleBudget},
         {"Indirect contact shading","Compare SSAO around visible surface contacts while keeping reflection sampling unchanged.","AO affects indirect diffuse lighting, not the rough-reflection estimator.",ShowcaseTechnique::AmbientOcclusion}
     }}},
    {"GPU visibility",
     "Multiple geometry groups share an instance array. Compute frustum and Hi-Z visibility feed indexed indirect draws.",
     "","",false,false,true,800,0,14,{{
         {"Hi-Z occlusion","Compare occlusion enabled and disabled. The visible scene should remain stable while hidden work and timing may change.","Timing depends on camera and occluder coverage; a live toggle is not a controlled benchmark.",ShowcaseTechnique::Occlusion},
         {"Frustum filtering","Compare frustum testing on and off. Watch submitted instance counts as you orbit the camera; Hi-Z remains an independent setting.","GPU compaction still runs with frustum testing off. Survivor counts are not visible-pixel counts.",ShowcaseTechnique::Culling},
         {"Shadow contribution","Compare PCSS shadows with no shadows. Inspect object grounding and soft shadow boundaries.","The existing shadow-map pass may still be recorded when shadow composition is disabled.",ShowcaseTechnique::Shadows}
     }}}
}};
}
const ShowcasePreset& GetShowcase(int id) {
    if(id<0 || id>=ShowcaseCount) throw std::out_of_range("Invalid showcase id");
    return Presets[size_t(id)];
}
const ShowcasePreset& SelectShowcase(WorkbenchState& state,int id) {
    const auto& preset=GetShowcase(id); // Validate before changing live session state.
    state=WorkbenchState{}; state.scene=id;
    return preset;
}
void RequestShowcase(WorkbenchState& state,int id) { GetShowcase(id); state.requestedScene=id; }
void RequestShowcaseReset(WorkbenchState& state) { RequestShowcase(state,state.scene); }
bool TechniqueEnabled(const WorkbenchState& s,ShowcaseTechnique technique) {
    switch(technique) {
        case ShowcaseTechnique::MirrorStyles: return s.styles;
        case ShowcaseTechnique::Reflections: return s.reflections;
        case ShowcaseTechnique::AmbientOcclusion: return s.ao;
        case ShowcaseTechnique::Denoising: return s.denoising;
        case ShowcaseTechnique::SampleBudget: return s.reflectionSamples>=8;
        case ShowcaseTechnique::Occlusion: return s.occlusion;
        case ShowcaseTechnique::Culling: return s.culling;
        case ShowcaseTechnique::Shadows: return s.shadow!=0;
    }
    return false;
}

const RoughComparisonPreset& GetRoughComparison(int id) {
    static const std::array<RoughComparisonPreset,RoughComparisonCount> presets{{
        {"Raw / 1 spp",1,false},{"Filtered / 1 spp",1,true},
        {"Raw / 8 spp",8,false},{"Filtered / 8 spp",8,true}
    }};
    if(id<0 || id>=RoughComparisonCount) throw std::out_of_range("Invalid rough comparison preset");
    return presets[size_t(id)];
}
