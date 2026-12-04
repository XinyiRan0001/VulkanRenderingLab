#include "CharacterLocomotion.h"
#include <iostream>
#include <stdexcept>
void Check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
float Difference(const RigPose& a,const RigPose& b){float result=0;for(size_t n=0;n<a.world.size();++n)for(int c=0;c<4;++c)for(int r=0;r<4;++r)result=std::max(result,std::abs(a.world[n][c][r]-b.world[n][c][r]));return result;}
int main(int argc,char** argv){try{
    Check(argc>=2,"asset required");const auto rig=AnimationRig::Load(argv[1]);using P=CharacterLocomotion::State::PhaseStop;
    bool landing[2]={};float worstError=0;
    size_t walk=0;for(size_t clip=0;clip<rig.clips.size();++clip)if(rig.clips[clip].name=="walking")walk=clip;
    for(int fps:{30,60,120})for(float release:{1.5f,1.8f,2.1f,2.4f}){
        LegIK legs(rig,"both"),copyLegs(rig,"both");CharacterLocomotion c(legs),copy(copyLegs);
        c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);c.SetPhaseStopping(true);c.SetGatherFeet(false);c.SetContactSkinning(false);copy.SetContactSkinning(false);
        for(int i=0;i<int(release*fps);++i)c.Update(1.f/fps,{1,0,0});
        float speed=c.Current().speed;bool began=false,restored=false;
        for(int i=0;i<fps*3;++i){c.Update(1.f/fps,{});const auto& s=c.Current();const auto& d=c.PhaseStopDiagnostics();
            Check(s.speed<=speed+1e-5f,"release accelerated root");speed=s.speed;
            Check(s.start.stage==CharacterLocomotion::State::StartPlan::None && s.stop.stage==CharacterLocomotion::State::StopPlan::None,"used old full gait planner");
            if(s.phaseStop.stage==P::FinishStep){began=true;landing[s.phaseStop.landingSide]=true;}
            for(size_t side=0;side<2;++side){Check(d.ankleCorrection[side]<=s.stopAnkleLimit+.0001f,"ankle budget exceeded");Check(d.jointCorrection[side]<=s.stopJointLimit+.1f,"joint budget exceeded");Check(std::isfinite(d.contactError[side]),"invalid contact diagnostics");worstError=std::max(worstError,d.contactError[side]);
                const auto& leg=legs.Leg(side);const auto& pose=c.Pose();
                Check(glm::length(glm::vec3(pose.world[leg.Hip()][3]-pose.world[leg.Knee()][3]))>.01f,"collapsed upper leg");}
            if(!restored && i==3){copy.Restore(c.Snapshot());Check(Difference(copy.Pose(),c.Pose())<.0001f,"snapshot changed stop pose");restored=true;}
            else if(restored){copy.Update(1.f/fps,{});Check(Difference(copy.Pose(),c.Pose())<.0002f,"snapshot changed continuation");}
        }
        Check(began && c.Current().phaseStop.stage==P::Stand && c.Current().speed==0,"did not finish step and stand");
        const auto authored=rig.Sample(walk,c.Current().loopStart+c.Current().walkTime,false);
        for(size_t side=0;side<2;++side){const auto& leg=legs.Leg(side);const auto& actual=c.Pose();
            Check(glm::length(glm::vec3(actual.world[leg.Foot()][3])-c.Current().position-glm::vec3(authored.world[leg.Foot()][3]))<=c.Current().stopAnkleLimit+.0002f,"standing ankle left authored correction budget");
            for(auto pair:{std::pair<int,int>{leg.Hip(),leg.Knee()},{leg.Knee(),leg.Foot()}}){
                const float original=glm::length(glm::vec3(authored.world[pair.first][3]-authored.world[pair.second][3]));
                const float current=glm::length(glm::vec3(actual.world[pair.first][3]-actual.world[pair.second][3]));
                Check(std::abs(original-current)<.0001f,"contact correction changed bone length");}
        }
        const auto stand=c.Pose();c.Update(.1f,{});Check(Difference(stand,c.Pose())<1e-5f,"standing pose drifted");
        c.Update(1.f/fps,{0,0,-1});copy.Restore(c.Snapshot());Check(Difference(copy.Pose(),c.Pose())<.0002f,"resume snapshot changed pose");
        for(int i=0;i<fps/3;++i)c.Update(1.f/fps,{0,0,-1});Check(c.Current().phaseStop.stage==P::None && c.Current().speed>0,"could not resume and turn");
        c.Update(1.f/fps,{});c.Update(1.f/fps,{1,0,0});c.Update(1.f/fps,{});
        for(int i=0;i<fps*3;++i)c.Update(1.f/fps,{});
        Check(c.Current().speed==0,"repeated release did not stop");
        auto invalid=c.Snapshot();invalid.stopAnkleLimit=100;bool rejected=false;try{c.Restore(invalid);}catch(...){rejected=true;}Check(rejected,"accepted invalid budget");
        c.StartSourcePreview();Check(!c.Current().phaseStopping && c.Current().phaseStop.stage==P::None,"source preview retained procedural stop");
    }
    Check(landing[0] && landing[1],"fixtures did not cover both landing sides");
    LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);c.SetPhaseStopping(true);c.SetGatherFeet(false);c.SetStopCorrectionLimits(0,0);
    for(int i=0;i<6;++i)c.Update(1.f/60,{1,0,0});for(int i=0;i<120;++i)c.Update(1.f/60,{});Check(c.Current().phaseStop.stage==P::None && c.Current().speed==0,"short tap forced a full step");
    for(int i=0;i<120;++i)c.Update(1.f/60,{1,0,0});
    for(int i=0;i<180;++i){c.Update(1.f/60,{});for(size_t side=0;side<2;++side){const auto& d=c.PhaseStopDiagnostics();Check(d.ankleCorrection[side]<1e-6f && d.jointCorrection[side]<.1f,"zero budget altered authored legs");}}
    std::cout<<"Phase stop verified at 30/60/120 Hz; both landing sides, budgets, snapshots, resume, short taps. Maximum residual contact error="<<worstError<<"\n";
    for(int fps:{30,60,120})for(float release:{1.8f,2.4f}){
        LegIK gaitLegs(rig,"both"),savedLegs(rig,"both");CharacterLocomotion gait(gaitLegs),saved(savedLegs);
        gait.SetAuthoredWalking(true);gait.SetLoopRange(10.f/24.f,1.875f);gait.SetPhaseStopping(true);gait.SetContactSkinning(false);saved.SetContactSkinning(false);
        for(int i=0;i<int(release*fps);++i)gait.Update(1.f/fps,{1,0,0});
        bool shift=false,gather=false,balance=false,restored=false;float peakLift=0,maxPlacement=0,maxSlip=0;CharacterLocomotion::State midStep;
        for(int i=0;i<fps*4;++i){gait.Update(1.f/fps,{});const auto& s=gait.Current();const auto& d=gait.PhaseStopDiagnostics();
            shift|=s.phaseStop.stage==P::WeightShift;gather|=s.phaseStop.stage==P::Gather;balance|=s.phaseStop.stage==P::Balance;
            if(s.phaseStop.gatherPlanned){const size_t swing=s.phaseStop.gatherSide,support=1-swing;
                peakLift=std::max(peakLift,d.clearance[swing]);maxPlacement=std::max({maxPlacement,d.placementError[0],d.placementError[1]});maxSlip=std::max(maxSlip,d.contactError[support]);
                for(size_t side=0;side<2;++side){Check(std::isfinite(d.clearance[side]),"nonfinite gather pose");Check(d.clearance[side]>-.005f,"gather penetrated floor");}
                if(!restored && s.phaseStop.stage==P::Gather && s.phaseStop.elapsed>s.phaseStop.gatherDuration*.4f){midStep=gait.Snapshot();saved.Restore(midStep);Check(Difference(saved.Pose(),gait.Pose())<.0001f,"gather snapshot changed pose");restored=true;}
                else if(restored){saved.Update(1.f/fps,{});Check(Difference(saved.Pose(),gait.Pose())<.0002f,"gather snapshot continuation diverged");}
            }
        }
        std::cout<<"Gather fps="<<fps<<" release="<<release<<" gap="<<gait.PhaseStopDiagnostics().stanceGap<<" lift="<<peakLift<<" placement="<<maxPlacement<<" support error="<<maxSlip<<'\n';
        Check(shift && gather && balance && restored && gait.Current().phaseStop.stage==P::Stand,"missing gather stages");
        Check(gait.PhaseStopDiagnostics().stanceGap<.10f,"gather did not close fore-aft stance");Check(peakLift>.025f,"gather dragged the swinging shoe");Check(maxPlacement<.01f,"gather target unreachable");Check(maxSlip<.015f,"gather lost support contact");
        const auto stand=gait.Pose();gait.Update(.1f,{});Check(Difference(stand,gait.Pose())<.0001f,"gather standing pose drifted");
        gait.Update(1.f/fps,{0,0,-1});Check(gait.Current().phaseStop.stage==P::Resume,"gather could not be interrupted");
        for(int i=0;i<fps;++i)gait.Update(1.f/fps,{0,0,-1});Check(gait.Current().phaseStop.stage==P::None,"gather resume did not finish");
        gait.Restore(midStep);gait.Update(1.f/fps,{0,0,-1});Check(gait.Current().phaseStop.stage==P::Resume,"input did not interrupt mid-step");
        auto previous=gait.Pose();
        for(int i=0;i<fps;++i){gait.Update(1.f/fps,{});for(size_t side=0;side<2;++side){const int foot=gaitLegs.Leg(side).Foot();Check(glm::length(glm::vec3(gait.Pose().world[foot][3]-previous.world[foot][3]))<.16f,"re-release popped the foot");}previous=gait.Pose();}
        Check(gait.Current().phaseStop.stage==P::Stand,"interrupted gather did not settle");
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
