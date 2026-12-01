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
