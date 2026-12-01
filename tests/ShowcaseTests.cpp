#include "Workbench/Showcase.h"
#include <iostream>
#include <stdexcept>

void Check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
int main() {
    try {
        WorkbenchState state;
        SelectShowcase(state,1);
        state.halfAo=true; state.styles=false; state.reflections=false;
        state.shadow=0; state.tourStep=2; state.reflectionSamples=1; state.roughPoseLocked=true;
        RequestShowcaseReset(state);
        Check(state.requestedScene==1 && state.halfAo,"reset must defer resource changes until the frame boundary");
        SelectShowcase(state,state.requestedScene);
        Check(state.scene==1 && state.requestedScene==-1 && state.tourStep==0 && !state.halfAo &&
              state.styles && state.reflections && state.shadow==3 && state.reflectionSamples==8 && !state.roughPoseLocked,
              "showcase reset did not restore session defaults");
        RequestShowcase(state,2);
        bool rejected=false;
        try { SelectShowcase(state,-1); } catch(const std::out_of_range&) { rejected=true; }
        Check(rejected && state.scene==1 && state.requestedScene==2,"invalid selection mutated live state");
        const auto& visibility=SelectShowcase(state,2);
        Check(visibility.mixedGeometry && !visibility.rayQuery && visibility.instances>=2,
              "mixed showcase must provide a valid non-ray instance configuration");
        for(int scene=0;scene<ShowcaseCount;++scene) {
            const auto& preset=GetShowcase(scene);
            for(const auto& step:preset.steps)
                Check(step.title[0] && step.observation[0] && step.limitation[0],"incomplete demonstration step");
            Check(!preset.roughReflections || preset.rayQuery,"rough reflections require the ray scene");
        }
        state.reflectionSamples=1;
        Check(!TechniqueEnabled(state,ShowcaseTechnique::SampleBudget),"one-sample baseline not recognized");
        state.reflectionSamples=8;
        Check(TechniqueEnabled(state,ShowcaseTechnique::SampleBudget),"technique budget not recognized");
        bool combinations[2][2]{};
        for(int i=0;i<RoughComparisonCount;++i) {
            const auto& comparison=GetRoughComparison(i);
            Check(comparison.samples==1 || comparison.samples==8,"comparison sample count outside its contract");
            auto& seen=combinations[comparison.samples==8][comparison.filtered];
            Check(!seen,"duplicate rough comparison configuration"); seen=true;
        }
        for(const auto& row:combinations) for(bool seen:row) Check(seen,"missing raw/filtered sampling combination");
        rejected=false;
        try { GetRoughComparison(RoughComparisonCount); } catch(const std::out_of_range&) { rejected=true; }
        Check(rejected,"invalid rough comparison preset accepted");
        std::cout << "Showcase session transition checks passed\n";
        return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
