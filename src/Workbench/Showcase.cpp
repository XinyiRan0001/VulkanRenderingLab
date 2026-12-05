#include "Showcase.h"
#include <stdexcept>
#include <cmath>

namespace {
const std::array<ShowcasePreset,ShowcaseCount> Presets{{
    {"Animated mirrors",
     "One GPU-skinned character feeds raster rendering and dynamic ray-query mirrors. Each mirror keeps its own shading style.",
     "assets/models/character/final.glb","walking",true,false,false,0,20,14,{{
         {"Mirror-specific shading","Compare PBR mirrors with Toon and cool/warm reflections. Watch the reflected character and the reflection inside the other mirror.","Stylized mirror shading is an artistic model, not physically based transport.",ShowcaseTechnique::MirrorStyles},
         {"Dynamic ray-query reflections","Pause or play the character, then toggle reflections. Both mirrors follow the same GPU-deformed geometry.","Bounded mirror paths and alpha-cutout approximations limit the reflected scene.",ShowcaseTechnique::Reflections},
         {"Contact shading with SSAO","Compare indirect contact shading near the feet and nearby surfaces. AO changes lighting rather than reflected geometry.","Screen-space AO only sees captured depth; off-screen occluders are unavailable.",ShowcaseTechnique::AmbientOcclusion}
     }}},
    {"Rough reflections",
     "BRDF-weighted ray queries and geometry-guided filtering reconstruct reflections across panels with increasing roughness.",
     "assets/models/character/final.glb","Hello",true,true,false,0,0,14,{{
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
     }}},
    {"Reflection sampling lab",
     "Compare fixed and adaptive ray budgets in one rigid scene. Inspect sampling, temporal variation and rejected history.",
     "","",true,true,false,0,0,14,{{
         {"Equal sampling budget","Pause the object and switch Fixed, Spatial or Temporal. All use the same average rough-pixel budget.","Adaptive allocation has mixed image-quality results and has not demonstrated a speedup.",ShowcaseTechnique::AdaptiveSampling},
         {"Reflected-hit history","Compare translation-aware history with receiver-only history during motion or a visibility step.","One translated object and a flat receiver; the ideal hit approximates a rough reflection lobe.",ShowcaseTechnique::HitHistory},
         {"Temporal reconstruction","Compare temporal history enabled and disabled, then inspect rejection and variance views.","History clipping and spatial filtering trade noise against detail. Live timings are not a controlled benchmark.",ShowcaseTechnique::TemporalHistory}
     }}}
    ,{"Character locomotion",
     "Control locomotion with an authored walking base and input-driven motion. Compare procedural adaptation or inspect the original clip.",
     "assets/models/character/final.glb","Idle",true,false,false,0,20,14,{{
         {"Procedural IK reference","Use arrow keys to move. This guided toggle selects the procedural gait reference.","Authored ground-contact IK uses an editable timing preset. There is no terrain collision or support-force simulation.",ShowcaseTechnique::LegIk},
         {"Dynamic reflected geometry","Move and turn, then inspect the same deformation in the mirrors.","Flat-ground kinematics only; no obstacle collision or terrain queries.",ShowcaseTechnique::Reflections},
         {"Contact shading","Inspect the feet and shadows while moving and stopping.","The skirt uses skinning only, without cloth collision.",ShowcaseTechnique::AmbientOcclusion}
     }},10.f/24.f,1.875f}
    ,{"Stair ascent",
     "Walk in from flat ground, climb, turn and descend back into walking. Compare isolated stair control and scripted IK.",
     "assets/models/character/final.glb","Idle",true,false,false,0,-35,18,{{
         {"Foot placement IK","Walk + stairs searches for supported foot placements, including offset approaches and turns on treads. Replay compares IK on/off.","Kinematic surface queries on this course. High walls and unsafe drops are blocked; no arbitrary mesh navigation or whole-body collision.",ShowcaseTechnique::StairIk},
         {"Tread contact shading","Inspect the contacts against the matte treads.","Manual contact queries include the deformed shoe triangles on this fixed course.",ShowcaseTechnique::AmbientOcclusion},
         {"Stair shadows","Compare shadow contribution during the ascent.","No cloth or whole-body collision.",ShowcaseTechnique::Shadows}
     }},10.f/24.f,1.875f}


}};
}
const ShowcasePreset& GetShowcase(int id) {
    if(id<0 || id>=ShowcaseCount) throw std::out_of_range("Invalid showcase id");
    return Presets[size_t(id)];
}
const ShowcasePreset& SelectShowcase(WorkbenchState& state,int id) {
    const auto& preset=GetShowcase(id); // Validate before changing live session state.
    state=WorkbenchState{}; state.scene=id;
    if(id==5){state.reflections=false;}
    if(id==3){state.reflectionSamples=2;state.reflectionTemporal=true;}
    return preset;
}
void RequestShowcase(WorkbenchState& state,int id) { GetShowcase(id); state.requestedScene=id; }
void RequestShowcaseReset(WorkbenchState& state) { RequestShowcase(state,state.scene); }
bool TechniqueEnabled(const WorkbenchState& s,ShowcaseTechnique technique) {
    switch(technique) {
        case ShowcaseTechnique::StairIk: return s.stairIK;
        case ShowcaseTechnique::LegIk: return !s.authoredWalk && s.legIk;
        case ShowcaseTechnique::MirrorStyles: return s.styles;
        case ShowcaseTechnique::Reflections: return s.reflections;
        case ShowcaseTechnique::AmbientOcclusion: return s.ao;
        case ShowcaseTechnique::Denoising: return s.denoising;
        case ShowcaseTechnique::SampleBudget: return s.reflectionSamples>=8;
        case ShowcaseTechnique::Occlusion: return s.occlusion;
        case ShowcaseTechnique::Culling: return s.culling;
        case ShowcaseTechnique::Shadows: return s.shadow!=0;
        case ShowcaseTechnique::AdaptiveSampling: return s.labPolicy!=0;
        case ShowcaseTechnique::HitHistory: return s.labHitHistory;
        case ShowcaseTechnique::TemporalHistory: return s.reflectionTemporal;
    }
    return false;
}

const char* ReflectionLabPolicyName(int id){
    static const char* names[]={"Fixed","Spatial score","Temporal score"};
    if(id<0 || id>2)throw std::out_of_range("Invalid reflection sampling policy");
    return names[id];
}
const char* ReflectionLabPresetName(int id){
    static const char* names[]={"Stationary convergence","Continuous motion","Visibility step"};
    if(id<0 || id>2)throw std::out_of_range("Invalid reflection motion preset");
    return names[id];
}
double ReflectionLabOffset(int preset,double time){
    ReflectionLabPresetName(preset);
    if(preset==0)return 0;
    if(preset==2)return time<1.?-2.:.5;
    return .7*std::sin(time*2.094395102);
}

const RoughComparisonPreset& GetRoughComparison(int id) {
    static const std::array<RoughComparisonPreset,RoughComparisonCount> presets{{
        {"Raw / 1 spp",1,false},{"Filtered / 1 spp",1,true},
        {"Raw / 8 spp",8,false},{"Filtered / 8 spp",8,true}
    }};
    if(id<0 || id>=RoughComparisonCount) throw std::out_of_range("Invalid rough comparison preset");
    return presets[size_t(id)];
}
