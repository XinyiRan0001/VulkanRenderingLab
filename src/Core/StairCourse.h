#pragma once
#include <algorithm>
#include <cmath>

// Shared by procedural geometry and the deterministic ascent controller.
namespace StairCourse {
constexpr int Count=4;
constexpr float Start=.45f,Run=.56f,Rise=.16f,HalfWidth=1.2f;
constexpr float TopStart=Start+(Count-1)*Run,TopEnd=Start+Count*Run+3.f,TurnCenter=Start+Count*Run+.55f;
constexpr float PlatformHeight=Count*Rise,GroundBound=8.f;
constexpr float SourceCycle=1.875f-10.f/24.f;
constexpr float StepSeconds=SourceCycle*.5f,Delay=.35f,Duration=Delay+(Count+1)*StepSeconds+.5f;
enum class Phase {Ready,Lift,Advance,Land,Transfer,Settle,Finished};
inline Phase Stage(float time){
    if(time<Delay)return Phase::Ready;
    if(time>=Duration)return Phase::Finished;
    const float elapsed=(time-Delay)/StepSeconds;
    if(elapsed>=Count+1)return Phase::Settle;
    const float phase=elapsed-std::floor(elapsed);
    return phase<.144f?Phase::Lift:phase<.576f?Phase::Advance:phase<.72f?Phase::Land:Phase::Transfer;
}
inline const char* StageName(float time){switch(Stage(time)){
    case Phase::Ready:return "Ready / both feet planted";
    case Phase::Lift:return "Lift / opposite leg supports";
    case Phase::Advance:return "Advance / clear the riser";
    case Phase::Land:return "Land / lower the foot";
    case Phase::Transfer:return "Transfer / both feet planted";
    case Phase::Settle:return "Settle / return to standing";
    default:return "Finished";
}}
inline float Center(int tread){return Start+(tread-.5f)*Run;}
inline float Height(float x,float z){
    if(std::abs(z)>HalfWidth || x<Start)return 0;
    if(x>TopEnd)return 0;
    return std::min(Count,int((x-Start)/Run)+1)*Rise;
}
inline float Smooth(float t){t=std::clamp(t,0.f,1.f);return std::clamp(t*t*t*(10+t*(-15+6*t)),0.f,1.f);}
inline float HeelRollDegrees(float time,int side){
    if(time<=Delay || time>=Duration)return 0;
    const float stepTime=(time-Delay)/StepSeconds;
    const int step=int(stepTime);if(step>Count)return 0;
    const float phase=stepTime-step;
    if(side==step%2)return step>0?24.f*(1-Smooth((phase-.14f)/.18f)):0;
    return step<Count?24.f*Smooth((phase-.72f)/.28f):0;
}

}
