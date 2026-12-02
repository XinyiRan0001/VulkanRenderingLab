#include "Showcase.h"
#include "../Core/VulkanContext.h"
#include <stdexcept>

void ApplyShowcaseTechnique(VulkanContext& context,WorkbenchState& s,ShowcaseTechnique technique,bool enabled) {
    // Guided comparisons always show the final result rather than an unrelated
    // diagnostic attachment. Ensure prerequisite features are active as well.
    if(s.view!=0) { s.view=0; context.ConfigurePrepass(s.ao?7:0,10.f); }
    if(technique==ShowcaseTechnique::MirrorStyles || technique==ShowcaseTechnique::Denoising ||
       technique==ShowcaseTechnique::SampleBudget) {
        s.reflections=true; context.SetRayReflections(true);
    }
    if(technique==ShowcaseTechnique::Occlusion) { s.culling=true; context.SetCulling(true,false); }
    if(s.scene==1 && (technique==ShowcaseTechnique::Denoising || technique==ShowcaseTechnique::SampleBudget))
        SetRoughComparisonPose(context,s,true);
    switch(technique) {
        case ShowcaseTechnique::MirrorStyles:
            s.styles=enabled; context.SetMirrorStyles(enabled); break;
        case ShowcaseTechnique::Reflections:
            s.reflections=enabled; context.SetRayReflections(enabled); break;
        case ShowcaseTechnique::AmbientOcclusion:
            s.ao=enabled; s.view=0; context.ConfigurePrepass(enabled?7:0,10.f); break;
        case ShowcaseTechnique::Denoising:
            s.denoising=enabled; context.SetReflectionDenoise(enabled); break;
        case ShowcaseTechnique::SampleBudget:
            s.reflectionSamples=enabled?8:1; context.ConfigureReflectionSampling(s.reflectionSamples); break;
        case ShowcaseTechnique::Occlusion:
            s.occlusion=enabled; context.SetOcclusion(enabled); break;
        case ShowcaseTechnique::Culling:
            s.culling=enabled; context.SetCulling(enabled,false); break;
        case ShowcaseTechnique::Shadows:
            s.shadow=enabled?3:0; context.SetWorkbenchShadow(s.shadow); break;
    }
}

void SetRoughComparisonPose(VulkanContext& context,WorkbenchState& state,bool locked) {
    if(state.scene!=1) throw std::runtime_error("Reference reflection pose requires the rough showcase");
    if(locked) {context.SetReflectionDisplay(0);state.reflectionTemporal=false;context.SetReflectionTemporal(false);}
    if(state.roughPoseLocked==locked) return;
    if(locked) {
        context.SetAnimationClip(GetShowcase(state.scene).animation);
        context.SetAnimationTime(.5f);
        context.ResetWorkbenchCamera();
    } else if(auto* playback=context.Playback()) playback->playing=true;
    state.roughPoseLocked=locked;
}
void ApplyRoughComparison(VulkanContext& context,WorkbenchState& state,int id) {
    const auto& preset=GetRoughComparison(id); // Validate before changing renderer/session state.
    SetRoughComparisonPose(context,state,true);
    state.reflections=true; state.denoising=preset.filtered; state.reflectionSamples=preset.samples;
    state.view=0;
    context.SetRayReflections(true);
    context.SetReflectionDenoise(preset.filtered);
    context.ConfigureReflectionSampling(preset.samples);
    context.ConfigurePrepass(state.ao?7:0,10.f);
}
