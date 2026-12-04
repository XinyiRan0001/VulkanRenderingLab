#include "Workbench/Showcase.h"
#include <iostream>
#include <stdexcept>
#include <cmath>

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
        Check(std::abs(GetShowcase(4).walkLoopStart-10.f/24.f)<1e-6f && GetShowcase(4).walkLoopEnd==1.875f,"character showcase lost pose-matched cycle");
        Check(GetShowcase(5).asset[0] && GetShowcase(5).walkLoopEnd==1.875f,"stairs showcase lost character/cycle");
        SelectShowcase(state,4);
        state.legIk=false;state.skeleton=true;
        RequestShowcaseReset(state);SelectShowcase(state,state.requestedScene);
        Check(state.scene==4 && state.legIk && !state.skeleton,"character reset leaked debug/IK state");
        Check(!TechniqueEnabled(state,ShowcaseTechnique::LegIk),"authored mode incorrectly advertises contact IK");
        state.authoredWalk=false;Check(TechniqueEnabled(state,ShowcaseTechnique::LegIk),"procedural IK baseline missing");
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
        const auto& lab=SelectShowcase(state,3);
        Check(lab.rayQuery && lab.roughReflections && !lab.asset[0] && state.reflectionSamples==2 && state.reflectionTemporal && state.labPolicy==0,
              "reflection lab needs a rigid scene and bounded fixed baseline");
        Check(ReflectionLabOffset(0,10)==0 && ReflectionLabOffset(2,.999)==-2 && ReflectionLabOffset(2,1)==.5,
              "stationary/visibility-step motion contract changed");
        Check(std::abs(ReflectionLabOffset(1,.75)-.7)<1e-6,"continuous motion amplitude changed");
        state.labPolicy=2;state.labTime=2;state.labPlaying=false;state.labRevision=20;
        SelectShowcase(state,3);
        Check(state.labPolicy==0 && state.labTime==0 && state.labPlaying && state.labRevision==1,"lab reset leaked experiment state");
        std::cout << "Showcase session transition checks passed\n";
        return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
