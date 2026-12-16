#include "ShowcaseSmoke.h"
#include "../Core/VulkanContext.h"
#include <stdexcept>
#include <cmath>
#include <iostream>
#include <fstream>
#include <sstream>

void ExerciseMirrorToolSmokeFrame(VulkanContext& context,WorkbenchState& state,int frame,const std::string& capture){
    const std::string path="build/mirror-tool/session.vrlmirrors";
    auto text=[](const MirrorStyles::Library& p){std::ostringstream s;MirrorStyles::Write(s,p);return s.str();};
    auto custom=[](){auto p=MirrorStyles::Defaults();p[0].style=2;p[0].strength=.7f;p[0].cool={{.2f,.6f,.05f}};p[0].warm={{1.6f,.1f,.3f}};return p;};
    if(frame==0){context.SetAnimationTime(.8f);context.Playback()->playing=false;auto l=context.GetLightControls();l.orbit=false;l.position={3,3,3};context.SetLightControls(l);}
    if(frame==4){auto p=context.GetMirrorPresets();p[0].style=0;context.SetMirrorPresets(p);if(p[1].style!=2)throw std::runtime_error("Other mirror was edited");}
    if(frame==8)context.SetMirrorPresets(custom());
    if(frame==12){context.SaveMirrorPresets(path);auto p=MirrorStyles::Defaults();p[1].style=1;p[1].shadow={{.4f,.1f,.1f}};context.SetMirrorPresets(p);}
    if(frame==16)context.LoadMirrorPresets(path);
    if(frame==20)context.SetHalfAo(true);
    if(frame==24 && (text(context.GetMirrorPresets())!=text(custom()) || !context.HalfAo()))throw std::runtime_error("Mirror config lost through renderer reconstruction");
    if(frame==26){auto p=context.GetMirrorPresets();for(auto& m:p)m.strength=0;context.SetMirrorPresets(p);}
    if(frame==30){state.styles=false;context.SetMirrorStyles(false);}
    if(frame==34){state.styles=true;context.SetMirrorStyles(true);auto p=MirrorStyles::Defaults();for(auto& m:p){m.cool={0,0,0};m.warm={0,0,0};m.shadow={0,0,0};m.lit={0,0,0};}context.SetMirrorPresets(p);}
    if(frame==38){
        context.LoadMirrorPresets(path);const auto before=text(context.GetMirrorPresets());std::ofstream bad("build/mirror-tool/invalid.vrlmirrors");bad<<"bad schema";bad.close();bool rejected=false;
        try{context.LoadMirrorPresets("build/mirror-tool/invalid.vrlmirrors");}catch(const std::exception&){rejected=true;}
        if(!rejected || text(context.GetMirrorPresets())!=before)throw std::runtime_error("Failed load changed live mirror config");
        auto unknown=context.GetMirrorPresets();unknown[0].id="missing";rejected=false;try{context.SetMirrorPresets(unknown);}catch(const std::exception&){rejected=true;}
        if(!rejected || text(context.GetMirrorPresets())!=before)throw std::runtime_error("Unknown receiver changed live config");
    }
    if(frame==45 || frame==49)if(text(context.GetMirrorPresets())!=text(MirrorStyles::Defaults()))throw std::runtime_error("Showcase reset lost default mirror profiles");
    if(frame==3 || frame==7 || frame==11 || frame==15 || frame==19 || frame==25 || frame==29 || frame==33 || frame==37 || frame==41 || frame==45 || frame==49){
        std::cout<<"[Mirror Tool] frame="<<frame<<" scene="<<state.scene<<" styles="<<state.styles<<std::endl;
        if(!capture.empty())context.CaptureNextFrame(capture+".mirror-frame"+std::to_string(frame)+".png");
    }
}

void ExerciseLightSmokeFrame(VulkanContext& context,WorkbenchState& state,int frame,const std::string& capture){
    if(frame>=76){
        auto light=context.GetLightControls();
        if(frame==76){state.styles=true;context.SetMirrorStyles(true);light.orbit=false;light.position={3,3,3};light.intensity=7;light.enabled=true;light.environment=false;
            light.mirrorSoftShadows=false;light.mirrorShadowPreview=true;light.mirrorShadowRadius=.6f;light.mirrorShadowSamples=8;}
        if(frame==80)light.mirrorSoftShadows=true;
        if(frame==84)light.mirrorShadowSamples=32;
        if(frame==88)light.mirrorShadowRadius=0;
        if(frame==92){light.mirrorShadowRadius=.6f;light.mirrorShadowSamples=1;}
        if(frame==96){light.mirrorShadowRadius=.2f;light.mirrorShadowSamples=32;}
        if(frame==100){light.mirrorShadowRadius=.6f;light.mirrorShadowSamples=8;light.mirrorShadowPreview=false;}
        if(frame==104)light.mirrorSoftShadows=false;
        if(frame==108){light.mirrorSoftShadows=true;light.mirrorShadowSamples=32;}
        if(frame==112)light.enabled=false;
        if(frame==116){light.enabled=true;light.intensity=0;}
        if(frame==120){light.intensity=7;light.mirrorShadowPreview=true;context.SetHalfAo(true);}
        if(frame<126)context.SetLightControls(light);
        if(frame==125){
            const auto saved=context.GetLightControls();
            if(!context.HalfAo() || !saved.mirrorSoftShadows || !saved.mirrorShadowPreview || saved.mirrorShadowRadius!=.6f || saved.mirrorShadowSamples!=32)
                throw std::runtime_error("Mirror soft shadow settings lost through reconstruction");
        }
        if(frame==126)context.ResetLightControls();
        if(frame>=126){const auto reset=context.GetLightControls();if(reset.mirrorSoftShadows || reset.mirrorShadowPreview || reset.mirrorShadowRadius!=.25f || reset.mirrorShadowSamples!=8)
            throw std::runtime_error("Mirror shadow reset/showcase defaults failed");}
        if(frame%4==3 || frame==125){
            const auto c=context.GetLightControls();std::cout<<"[Mirror Soft Shadow] frame="<<frame<<" soft="<<c.mirrorSoftShadows<<" radius="<<c.mirrorShadowRadius<<" samples="<<c.mirrorShadowSamples<<" preview="<<c.mirrorShadowPreview<<std::endl;
            if(!capture.empty())context.CaptureNextFrame(capture+".shadow-frame"+std::to_string(frame)+".png");
        }
        return;
    }
    // A fixed pose/camera isolates each lighting input. The last PBR reference
    // supplies a mask of pixels affected by the two mirror styles.
    if(frame>=40){
        auto light=context.GetLightControls();
        if(frame==40){light.orbit=false;light.environment=false;light.enabled=true;light.intensity=7;light.softness=18;light.position={3,3,3};
            if(context.Playback()){context.SetAnimationTime(.8f);context.Playback()->playing=false;}}
        if(frame==44)light.intensity=1;
        if(frame==48)light.enabled=false;
        if(frame==52)light.environment=true;
        if(frame==56){light.environment=false;light.enabled=true;light.intensity=0;}
        if(frame==60){light.intensity=7;light.position={-3,3,2};}
        if(frame==64)light.enabled=false;
        if(frame==68){light.enabled=true;light.environment=true;light.position={3,3,3};}
        if(frame==72){state.styles=false;context.SetMirrorStyles(false);}
        context.SetLightControls(light);
        if(frame%4==3){
            std::cout<<"[Mirror Light Response] frame="<<frame<<" intensity="<<light.intensity<<" enabled="<<light.enabled<<" environment="<<light.environment<<" styles="<<state.styles<<std::endl;
            if(!capture.empty())context.CaptureNextFrame(capture+".light-frame"+std::to_string(frame)+".png");
        }
        return;
    }
    if(frame==0){
        auto light=context.GetLightControls();light.orbit=false;light.environment=false;light.position={3,3,3};light.softness=1;
        context.SetLightControls(light);if(context.Playback())context.Playback()->playing=false;
    }
    if(frame==4 || frame==8 || frame==12 || frame==21){
        auto light=context.GetLightControls();
        if(frame==4)light.softness=32;
        if(frame==8)light.position={-3,3,2};
        if(frame==12)light.position={0,4,0};
        if(frame==21)light.enabled=false;
        context.SetLightControls(light);
    }
    if(frame==16)context.SetHalfAo(true);
    if(frame==25){context.ResetLightControls();if(context.GetLightControls().orbit)throw std::runtime_error("Light reset should restore a fixed light");}
    if(frame==26){auto light=context.GetLightControls();light.orbit=true;context.SetLightControls(light);}
    if(frame==3 || frame==7 || frame==11 || frame==15 || frame==20 || frame==24 || frame==28 || frame==33 || frame==38){
        const auto light=context.GetLightControls();
        if(frame<=24){
            const glm::vec3 expected=frame<8?glm::vec3(3,3,3):frame<12?glm::vec3(-3,3,2):glm::vec3(0,4,0);
            if(light.orbit || light.environment || light.enabled!=(frame!=24) || glm::length(light.position-expected)>.001f || light.softness!=(frame==3?1.f:32.f) || light.intensity!=7.f)
                throw std::runtime_error("Manual light settings or reconstruction persistence failed");
        }else if(light.orbit!=(frame==28) || !light.enabled || !light.environment || light.intensity!=7 || light.softness!=18)
            throw std::runtime_error("Light reset/showcase defaults failed");
        if(frame==20 && !context.HalfAo())throw std::runtime_error("Light preservation check did not rebuild renderer");
        std::cout<<"[Workbench Light] frame="<<frame<<" scene="<<state.scene<<" orbit="<<light.orbit
                 <<" position="<<light.position.x<<','<<light.position.y<<','<<light.position.z<<" softness="<<light.softness<<" enabled="<<light.enabled<<std::endl;
        if(!capture.empty())context.CaptureNextFrame(capture+".light-frame"+std::to_string(frame)+".png");
    }
}

void ExerciseRayAsSmokeFrame(VulkanContext& context,WorkbenchState& state,int frame,const std::string& capture){
    if(frame==4 || frame==5 || frame==9 || frame==30){
        const bool rebuild=frame!=5;
        const auto before=context.GetRayAsReport();
        context.SetRayBlasRebuild(rebuild);
        const auto after=context.GetRayAsReport();
        if(!after.dynamic || after.rebuild!=rebuild || after.revision<=before.revision || after.timingValid)
            throw std::runtime_error("BLAS selection reused preceding strategy timestamps");
    }
    if(frame==16)context.SetHalfAo(true);
    if(frame==3 || frame==8 || frame==12 || frame==20 || frame==24 || frame==29 || frame==33 || frame==38){
        const auto r=context.GetRayAsReport();
        const bool rebuild=frame==12 || frame==20 || frame==33;
        if(!r.available || !r.dynamic || !r.updates || !r.timingValid || r.rebuild!=rebuild ||
           !std::isfinite(r.blasMs) || r.blasMs<=0 || !std::isfinite(r.tlasMs) || r.tlasMs<=0 || !std::isfinite(r.totalMs) || r.totalMs<=0)
            throw std::runtime_error("Workbench AS policy or completed GPU timing mismatch");
        if(frame==20 && !context.HalfAo())throw std::runtime_error("AS strategy rebuild check did not rebuild the renderer");
        if(frame==24 && context.HalfAo())throw std::runtime_error("Showcase reset lost defaults");
        std::cout<<"[Workbench AS] frame="<<frame<<" scene="<<state.scene<<" operation="<<(r.rebuild?"rebuild":"refit")
                 <<" revision="<<r.revision<<" blas_ms="<<r.blasMs<<" tlas_ms="<<r.tlasMs<<" total_ms="<<r.totalMs<<std::endl;
        if(!capture.empty())context.CaptureNextFrame(capture+".as-frame"+std::to_string(frame)+".png");
    }
}

void QueueReflectionLabSmokeRequest(WorkbenchState& state,int frame){
    if(frame==30)RequestShowcase(state,1);
    if(frame==32)RequestShowcase(state,3);
    if(frame==36)RequestShowcaseReset(state);
}
void ExerciseReflectionLabSmokeFrame(VulkanContext& context,WorkbenchState& state,int frame,const std::string& capture){
    if(frame==30 || frame==31){
        if(state.scene!=1 || !context.Playback() || context.GetRoughReflectionReport().samples!=8)
            throw std::runtime_error("Leaving the reflection lab did not restore the rough showcase");
        return;
    }
    if(state.scene!=3 || context.Playback())throw std::runtime_error("Reflection lab must own a rigid scene without a character");
    if(frame==0)ApplyReflectionLabPreset(context,state,0);
    if(frame==4 || frame==8){
        const auto before=context.GetRoughReflectionReport();
        ApplyReflectionLabPolicy(context,state,frame==4?1:2);
        if(before.timingValid && before.timingTag==state.labRevision)throw std::runtime_error("Old timing mislabeled as new strategy");
        if(frame==8){context.SetReflectionDisplay(5);++state.labRevision;}
    }
    if(frame==12){ApplyReflectionLabPreset(context,state,1);context.SetReflectionDisplay(4);}
    if(frame==16){ApplyReflectionLabPreset(context,state,2);state.labTime=.95;context.SetReflectionDisplay(2);}
    if(frame==21){state.labPlaying=false;++state.labRevision;}
    if(frame==22){state.halfAo=true;context.SetHalfAo(true);}
    if(frame==25){
        const auto r=context.GetRoughReflectionReport();
        if(!context.HalfAo() || state.labPlaying || state.labPreset!=2 || r.policy!=2 || r.samples!=2 || r.display!=2 || !r.hitReprojection || !r.temporal)
            throw std::runtime_error("Lab settings lost through renderer rebuilding");
    }
    if(frame==26){context.SetReflectionDisplay(5);++state.labRevision;}
    if(frame==29){
        for(const auto technique:{ShowcaseTechnique::AdaptiveSampling,ShowcaseTechnique::HitHistory,ShowcaseTechnique::TemporalHistory}){
            ApplyShowcaseTechnique(context,state,technique,false);
            if(TechniqueEnabled(state,technique))throw std::runtime_error("Lab guide baseline failed");
            ApplyShowcaseTechnique(context,state,technique,true);
            if(!TechniqueEnabled(state,technique) || state.reflectionDisplay!=0)throw std::runtime_error("Lab guide technique failed");
        }
    }
    if(frame==5 || frame==9 || frame==27){
        const auto r=context.GetRoughReflectionReport();
        if(r.timingValid && r.timingTag==state.labRevision)throw std::runtime_error("A preceding GPU interval was attributed to the newly submitted controls");
    }
    if(frame==3 || frame==7 || frame==11 || frame==15 || frame==20 || frame==28 || frame==35 || frame==39){
        const auto r=context.GetRoughReflectionReport();
        if(!r.timingValid || r.policy!=state.labPolicy || r.timedPolicy!=state.labPolicy || r.timedSamples!=state.reflectionSamples ||
           r.timingTag!=state.labRevision || !std::isfinite(r.traceMs) || r.traceMs<=0)
            throw std::runtime_error("Lab timing provenance or controls mismatch");
        std::cout<<"[Reflection Lab] frame="<<frame<<" policy="<<r.policy<<" preset="<<state.labPreset<<" budget="<<r.samples
                 <<" view="<<r.display<<" timing_tag="<<r.timingTag<<" trace_ms="<<r.traceMs<<std::endl;
        if(!capture.empty())context.CaptureNextFrame(capture+".lab-frame"+std::to_string(frame)+".png");
    }
    if(frame==35 || frame==39){
        if(state.labPolicy!=0 || state.labPreset!=1 || state.halfAo || state.reflectionDisplay || !state.labPlaying || !state.labHitHistory || !state.reflectionTemporal)
            throw std::runtime_error("Lab selection/reset did not restore defaults");
    }
}

void QueueShowcaseSmokeRequest(WorkbenchState& state,int frame) {
    if(frame==10 || frame==20 || frame==30)
        RequestShowcase(state,frame==10?1:frame==20?2:0);
    else if(frame<30 && frame%10==8) RequestShowcaseReset(state);
}
void ExerciseShowcaseSmokeFrame(VulkanContext& context,WorkbenchState& state,int frame,const std::string& capture) {
    if(frame>=30) return;
    const int phase=frame%10;
    if(phase<=5) {
        state.tourStep=phase/2;
        const auto technique=GetShowcase(state.scene).steps[phase/2].technique;
        ApplyShowcaseTechnique(context,state,technique,phase%2==1);
        if(TechniqueEnabled(state,technique)!=(phase%2==1))
            throw std::runtime_error("Workbench comparison state mismatch");
        if(!capture.empty()) context.CaptureNextFrame(capture+".scene"+std::to_string(state.scene)+
            ".step"+std::to_string(phase/2)+(phase%2?".technique.png":".baseline.png"));
    } else if(phase==6) {
        state.halfAo=true; context.SetHalfAo(true);
    } else if(phase==8) {
        if(state.halfAo || state.tourStep || state.requestedScene!=-1 || state.shadow!=3 || !state.ao)
            throw std::runtime_error("Workbench reset did not restore defaults");
    }
}

void ExerciseVisibilitySmokeFrame(VulkanContext& context,WorkbenchState& state,int frame,const std::string& capture) {
    const auto report=context.GetVisibilityReport();
    if(report.completed) {
        uint64_t total=0,submitted=0,rejected=0;
        for(const auto& group:report.groups) {
            total+=group.counts.total; submitted+=group.counts.submitted; rejected+=group.counts.Rejected();
        }
        if(total!=report.counts.total || submitted!=report.counts.submitted ||
           rejected!=report.counts.Rejected() || submitted+rejected!=total)
            throw std::runtime_error("Workbench per-group visibility totals disagree");
    }
    if(frame==2) ApplyShowcaseTechnique(context,state,ShowcaseTechnique::Occlusion,false);
    if(frame==4 && (!report.completed || report.occlusionEnabled || report.counts.occluded))
        throw std::runtime_error("Disabled Hi-Z still reports occlusion rejection");
    if(frame==5) ApplyShowcaseTechnique(context,state,ShowcaseTechnique::Culling,false);
    if(frame==7 && (!report.completed || report.frustumEnabled || report.occlusionEnabled ||
        report.counts.submitted!=report.counts.total))
        throw std::runtime_error("Bypassed visibility tests did not submit all tracked instances");
    if(frame==8) {
        ApplyShowcaseTechnique(context,state,ShowcaseTechnique::Occlusion,true);
        state.visibilityInspector=true; state.inspectorGroup=0; state.inspectorMip=-1;
        context.ConfigureVisibilityInspector(true,0,-1,-1);
        state.inspectorInstance=context.GetVisibilityReport().selectedInstance;
    }
    if(frame==10) {
        if(report.groups.size()<2) throw std::runtime_error("Visibility showcase lost its mixed groups");
        state.inspectorGroup=1; state.inspectorMip=2;
        context.ConfigureVisibilityInspector(true,1,-1,2);
        state.inspectorInstance=context.GetVisibilityReport().selectedInstance;
    }
    if(frame==12) { state.halfAo=true; context.SetHalfAo(true); }
    if(frame==15 && (!report.inspectorEnabled || report.selectedGroup!=1 || report.previewMip!=2 || !context.HalfAo()))
        throw std::runtime_error("Visibility inspector state was lost during renderer rebuild");
    if(frame==16) { state.visibilityInspector=false; context.ConfigureVisibilityInspector(false); }
    if(frame==17 && report.inspectorEnabled) throw std::runtime_error("Visibility inspector did not close");
    if(frame==22 && (!report.completed || !report.frustumEnabled || !report.occlusionEnabled ||
        report.inspectorEnabled || state.halfAo))
        throw std::runtime_error("Visibility showcase reset did not restore its default configuration");
    if(!capture.empty() && (frame==1 || frame==4 || frame==7 || frame==9 || frame==11 || frame==15 || frame==17))
        context.CaptureNextFrame(capture+".visibility-frame"+std::to_string(frame)+".png");
}

void ExerciseRoughReflectionSmokeFrame(VulkanContext& context,WorkbenchState& state,int frame,const std::string& capture) {
    if(frame<=16 && frame%4==0) ApplyRoughComparison(context,state,frame==16?0:frame/4);
    const auto report=context.GetRoughReflectionReport();
    if(frame<26) {
        const auto* playback=context.Playback();
        if(!state.roughPoseLocked || !playback || playback->playing || std::abs(playback->time-.5)>1e-6 ||
           report.temporal || !report.enabled || report.samples!=state.reflectionSamples || report.filtered!=state.denoising)
            throw std::runtime_error("Rough comparison pose or renderer controls diverged");
    }
    if(frame<=19 && frame%4==3) {
        if(!report.timingValid || !std::isfinite(report.totalMs) || report.traceMs<=0 ||
           report.spatialMs<=0 || report.temporalMs<=0 || report.totalMs<=0)
            throw std::runtime_error("Rough comparison has missing GPU timing intervals");
        std::cout << "[Rough Workbench] frame=" << frame << " samples=" << report.samples
            << " filtered=" << report.filtered << " trace_ms=" << report.traceMs
            << " spatial_ms=" << report.spatialMs << " temporal_ms=" << report.temporalMs
            << " total_ms=" << report.totalMs << std::endl;
        if(!capture.empty()) context.CaptureNextFrame(capture+".rough-case"+std::to_string(frame/4)+".png");
    }
    if(frame==20) { state.halfAo=true; context.SetHalfAo(true); }
    if(frame==21) {
        context.SetReflectionReprojection(true);context.SetReflectionTemporal(true);
        SetRoughComparisonPose(context,state,true);
        if(context.GetRoughReflectionReport().temporal || state.reflectionTemporal)
            throw std::runtime_error("Reapplying a pinned comparison must disable temporal history");
        context.SetReflectionDisplay(3);
    }
    if(frame==22)context.SetReflectionDisplay(2);
    if(frame==25 && (!context.HalfAo() || !state.roughPoseLocked || report.display!=2 || state.reflectionDisplay!=2))
        throw std::runtime_error("Pinned rough comparison did not survive renderer rebuilding");
    if(frame==26) {
        SetRoughComparisonPose(context,state,false);
        context.SetReflectionReprojection(true);context.SetReflectionTemporal(true);
        context.SetReflectionDisplay(1);
    }
    if(frame==27 && (state.roughPoseLocked || !context.Playback()->playing ||
        !report.temporal || !report.reprojection || !state.reflectionTemporal || report.display!=1))
        throw std::runtime_error("Rough comparison animation/motion history did not resume");
    if(frame==30 && (state.roughPoseLocked || state.halfAo || report.temporal || report.display!=0 || !report.filtered || report.samples!=8 ||
        !context.Playback() || !context.Playback()->playing))
            throw std::runtime_error("Rough showcase reset failed");
    if(!capture.empty() && (frame==21 || frame==23 || frame==27))
        context.CaptureNextFrame(capture+".diagnostic"+std::to_string(frame)+".png");
}
