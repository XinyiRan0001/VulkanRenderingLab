#include "Showcase.h"
#include "../Core/VulkanContext.h"
#include <stdexcept>
#include <algorithm>

void ApplyShowcaseTechnique(VulkanContext& context,WorkbenchState& s,ShowcaseTechnique technique,bool enabled) {
    if(s.scene==3){
        context.SetReflectionDisplay(0);++s.labRevision;
        s.reflections=s.denoising=true;context.SetRayReflections(true);context.SetReflectionDenoise(true);
    }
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
        case ShowcaseTechnique::StairIk:
            s.stairIK=enabled;context.StartStairCourse(enabled);break;
        case ShowcaseTechnique::LegIk:
            s.authoredWalk=false;context.SetAuthoredWalking(false);
            s.legIk=enabled;context.SetLegIkEnabled(enabled);break;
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
        case ShowcaseTechnique::AdaptiveSampling:
            ApplyReflectionLabPolicy(context,s,enabled?2:0);break;
        case ShowcaseTechnique::HitHistory:
            s.labHitHistory=enabled;context.SetReflectionHitReprojection(enabled);++s.labRevision;break;
        case ShowcaseTechnique::TemporalHistory:
            s.reflectionTemporal=enabled;context.SetReflectionTemporal(enabled);++s.labRevision;break;
    }
}

void ApplyReflectionLabPolicy(VulkanContext& context,WorkbenchState& state,int policy){
    ReflectionLabPolicyName(policy);
    if(state.scene!=3)throw std::runtime_error("Sampling policies require the reflection lab");
    state.labPolicy=policy;++state.labRevision;
    context.SetReflectionAdaptive(policy!=0);context.SetReflectionAdaptiveTemporal(policy==2);
    context.ConfigureReflectionSampling(state.reflectionSamples);
}
void ApplyReflectionLabPreset(VulkanContext& context,WorkbenchState& state,int preset){
    ReflectionLabPresetName(preset);
    if(state.scene!=3)throw std::runtime_error("Motion presets require the reflection lab");
    state.labPreset=preset;state.labTime=0;state.labPlaying=true;++state.labRevision;
    context.ResetMotionHistory();context.ResetWorkbenchCamera();
    // Apply vertex movement at the next frame boundary, before uniforms are
    // prepared. UI actions run after the current frame's uniform update.
}
void AdvanceReflectionLab(VulkanContext& context,WorkbenchState& state,double delta){
    if(state.scene!=3)return;
    if(state.labPlaying)state.labTime+=std::clamp(delta,0.,.1);
    context.SetReflectionObjectOffset(float(ReflectionLabOffset(state.labPreset,state.labTime)));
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
