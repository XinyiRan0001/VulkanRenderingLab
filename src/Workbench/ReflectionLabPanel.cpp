#include "Showcase.h"
#include "../Core/VulkanContext.h"
#include "imgui.h"

void DrawReflectionLab(VulkanContext& context,WorkbenchState& state){
    ImGui::TextUnformatted("MOTION PRESET");ImGui::SetNextItemWidth(-1);
    if(ImGui::BeginCombo("##lab-preset",ReflectionLabPresetName(state.labPreset))){
        for(int i=0;i<3;++i)if(ImGui::Selectable(ReflectionLabPresetName(i),state.labPreset==i))ApplyReflectionLabPreset(context,state,i);
        ImGui::EndCombo();
    }
    if(ImGui::Button(state.labPlaying?"Pause object":"Resume object")){state.labPlaying=!state.labPlaying;++state.labRevision;}
    ImGui::SameLine();if(ImGui::Button("Replay preset"))ApplyReflectionLabPreset(context,state,state.labPreset);
    ImGui::Text("Time %.2f s",state.labTime);
    if(state.labPreset==2)ImGui::TextWrapped("Object jumps at 1.0 s, then holds. Replay to repeat.");
    ImGui::Separator();ImGui::TextUnformatted("SAMPLING STRATEGY");
    for(int i=0;i<3;++i){
        ImGui::PushID(i);
        if(ImGui::RadioButton(ReflectionLabPolicyName(i),state.labPolicy==i))ApplyReflectionLabPolicy(context,state,i);
        ImGui::PopID();
    }
    ImGui::TextUnformatted("Average samples per rough pixel");ImGui::SetNextItemWidth(-1);
    if(ImGui::SliderInt("##lab-budget",&state.reflectionSamples,1,4))ApplyReflectionLabPolicy(context,state,state.labPolicy);
    ImGui::TextWrapped("Same scene and camera across strategies. Pause the object for a fixed-pose comparison; history continues.");
    ImGui::TextWrapped("Budget 1 cannot redistribute samples. Budget counts attempts, not all ray queries.");
    ImGui::Separator();ImGui::TextUnformatted("REFLECTION VIEW");ImGui::SetNextItemWidth(-1);
    if(ImGui::Combo("##lab-view",&state.reflectionDisplay,"Shaded result\0Color history age\0Color history rejection\0Raw | Spatial | Temporal\0Sample count\0Temporal variation\0")){
        state.view=0;context.ConfigurePrepass(state.ao?7:0,10.f);
        context.SetReflectionDisplay(state.reflectionDisplay);++state.labRevision;
    }
    if(state.reflectionDisplay==4)ImGui::TextWrapped("Blue: 1 sample. Red: 8 or more. Dark: outside the adaptive rough budget.");
    if(state.reflectionDisplay==5){
        ImGui::TextWrapped("Blue: low variation. Yellow: high variation. Gray: no temporal statistics.");
        if(state.labPolicy!=2)ImGui::TextWrapped("Select Temporal score to collect these statistics.");
    }
    if(state.reflectionDisplay==2)ImGui::TextWrapped("Green: reused. Blue: reset. Amber: outside. Red: receiver. Magenta: roughness. Orange: reflected hit.");
    if(state.reflectionDisplay==3)ImGui::TextWrapped("Left: raw. Center: spatial only. Right: temporal + spatial.");
    if(ImGui::Checkbox("Temporal color history",&state.reflectionTemporal)){context.SetReflectionTemporal(state.reflectionTemporal);++state.labRevision;}
    if(ImGui::Checkbox("Track translated reflected hit",&state.labHitHistory)){context.SetReflectionHitReprojection(state.labHitHistory);++state.labRevision;}
    ImGui::Separator();ImGui::TextWrapped("Research prototype: mixed quality results, no demonstrated speedup. One translated object and one flat receiver.");
}
