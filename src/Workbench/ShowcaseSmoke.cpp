#include "ShowcaseSmoke.h"
#include "../Core/VulkanContext.h"
#include <stdexcept>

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
