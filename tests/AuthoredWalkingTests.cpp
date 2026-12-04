#include "CharacterLocomotion.h"
#include "StairCourse.h"
#include <iostream>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <cmath>
#include <limits>
void Check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
float Difference(const RigPose& a,const RigPose& b){float d=0;for(size_t i=0;i<a.world.size();++i)for(int c=0;c<4;++c)for(int r=0;r<4;++r)d=std::max(d,std::abs(a.world[i][c][r]-b.world[i][c][r]));return d;}
void ExportAuthoredAcceptance(const AnimationRig& rig,const char* path){
    size_t walk=0,idle=0;for(size_t i=0;i<rig.clips.size();++i){if(rig.clips[i].name=="walking")walk=i;if(rig.clips[i].name=="Idle")idle=i;}
    LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);
    std::ofstream out(path);Check(bool(out),"cannot write acceptance measurements");out<<std::setprecision(9);
    out<<"frame,time,clip_time,blend,root_x,speed,blend_matrix_error,leg_deviation_deg,arm_deviation_deg,body_deviation_deg,left_x,left_y,left_z,right_x,right_y,right_z,source_left_x,source_left_y,source_left_z,source_right_x,source_right_y,source_right_z\n";
    auto rotation=[](glm::mat4 m){for(int col=0;col<3;++col)m[col]/=glm::length(glm::vec3(m[col]));return glm::normalize(glm::quat_cast(glm::mat3(m)));};
    for(int frame=0;frame<360;++frame){
        c.Update(frame?1.f/60:0.f,frame<240?glm::vec3(1,0,0):glm::vec3(0));const auto& s=c.Current();
        const auto source=rig.Sample(walk,s.loopStart+s.walkTime,false),expected=rig.Blend(idle,0,walk,s.loopStart+s.walkTime,s.walkBlend,false);
        float error=0,legAngle=0,armAngle=0,bodyAngle=0;
        for(size_t node=0;node<rig.nodes.size();++node){const int parent=rig.nodes[node].parent;if(parent<0)continue;
            const auto actual=glm::inverse(c.Pose().world[parent])*c.Pose().world[node];
            const auto local=glm::inverse(expected.world[parent])*expected.world[node],raw=glm::inverse(source.world[parent])*source.world[node];
            for(int col=0;col<4;++col)for(int row=0;row<4;++row)error=std::max(error,std::abs(actual[col][row]-local[col][row]));
            const auto delta=rotation(actual)*glm::conjugate(rotation(raw));
            const float angle=glm::degrees(2*std::atan2(glm::length(glm::vec3(delta.x,delta.y,delta.z)),std::abs(delta.w)));
            const auto& name=rig.nodes[node].name;
            if(name.find("Leg")!=std::string::npos || name.find("Foot")!=std::string::npos || name.find("Toes")!=std::string::npos)legAngle=std::max(legAngle,angle);
            if(name.find("Arm")!=std::string::npos || name.find("Hand")!=std::string::npos)armAngle=std::max(armAngle,angle);
            if(name=="Hips" || name.find("Spine")!=std::string::npos || name.find("Chest")!=std::string::npos || name=="Head")bodyAngle=std::max(bodyAngle,angle);
        }
        Check(error<.0001f,"acceptance fixture found extra local-pose correction");
        out<<frame<<','<<frame/60.f<<','<<s.loopStart+s.walkTime<<','<<s.walkBlend<<','<<s.position.x<<','<<s.speed<<','<<error<<','<<legAngle<<','<<armAngle<<','<<bodyAngle;
        for(size_t side=0;side<2;++side){const auto p=glm::vec3(c.Pose().world[legs.Leg(side).Foot()][3]);out<<','<<p.x<<','<<p.y<<','<<p.z;}
        for(size_t side=0;side<2;++side){const auto p=glm::vec3(source.world[legs.Leg(side).Foot()][3])+s.position;out<<','<<p.x<<','<<p.y<<','<<p.z;}
        out<<'\n';
    }
    std::ofstream stride(std::string(path)+".stride.csv");stride<<"side,draft_backward_proxy_median,reference_speed,samples\n";
    const auto& track=c.WalkTrajectory(240);
    for(size_t side=0;side<2;++side){std::vector<float> speeds;
        for(size_t i=0;i+1<track.size();++i){const float phase=(i+.5f)/240.f,dt=track[i+1].time-track[i].time;
            const float speed=-(track[i+1].feet[side].x-track[i].feet[side].x)/dt;
            if(CharacterLocomotion::InContactWindow(phase,c.Current().supportWindows[side]) && speed>.05f)speeds.push_back(speed);
        }
        std::sort(speeds.begin(),speeds.end());Check(!speeds.empty(),"no backward samples in draft window");
        const size_t mid=speeds.size()/2;const float median=speeds.size()%2?speeds[mid]:(speeds[mid-1]+speeds[mid])*.5f;
        stride<<side<<','<<median<<','<<c.Current().referenceSpeed<<','<<speeds.size()<<'\n';
    }
    std::cout<<"Exported authored pose/Idle-blend acceptance and draft stride proxies\n";
}
void VerifyAuthoredFidelity(const AnimationRig& rig){
    size_t walk=0,idle=0;for(size_t i=0;i<rig.clips.size();++i){if(rig.clips[i].name=="walking")walk=i;if(rig.clips[i].name=="Idle")idle=i;}
    for(int fps:{30,60,120}){
        LegIK legs(rig,"both"),copyLegs(rig,"both");CharacterLocomotion c(legs),copy(copyLegs);
        c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);c.SetAuthoredFootLock(true);
        for(int i=0;i<12;++i)c.Update(1.f/60,{1,0,0});
        c.StartSourcePreview();Check(!c.Current().authoredFootLock && c.Current().sourcePreview && c.Current().loopStart==0,"source preview retained gait adaptation");
        Check(Difference(c.Pose(),rig.Sample(walk,0,false))<1e-5f,"original preview changed first pose");
        for(int frame=0;frame<fps*3;++frame){
            c.Update(1.f/fps,{0,0,-1});const auto& s=c.Current();
            const auto source=rig.Sample(walk,s.walkTime,false);
            Check(Difference(c.Pose(),source)<1e-5f,"original clip preview changed authored bone transforms");
            for(size_t node=0;node<source.morphWeights.size();++node)for(size_t k=0;k<source.morphWeights[node].size();++k)
                Check(std::abs(c.Pose().morphWeights[node][k]-source.morphWeights[node][k])<1e-6f,"original clip preview changed morph weights");
            Check(glm::length(s.position)==0 && s.speed==0 && s.start.stage==CharacterLocomotion::State::StartPlan::None && s.stop.stage==CharacterLocomotion::State::StopPlan::None,"original preview moved or planned the actor");
            Check(std::abs(s.walkTime-std::min((frame+1)/float(fps),c.WalkDuration()))<.0001f,"original preview changed authored timing");
            if(frame==fps/2){copy.Restore(c.Snapshot());Check(Difference(copy.Pose(),c.Pose())<1e-6f,"original preview snapshot changed pose");copy.Update(1.f/fps,{});}
            if(frame==fps/2+1)Check(Difference(copy.Pose(),c.Pose())<1e-5f,"original preview restoration changed timing");
        }
        Check(c.Current().walkTime==c.WalkDuration(),"original preview wrapped the mismatched clip seam");
        const auto revision=c.Current().poseRevision;c.Update(1.f/fps,{});Check(c.Current().poseRevision==revision,"held original endpoint changed pose");
        bool rejected=false;try{c.SetAuthoredFootLock(true);}catch(const std::exception&){rejected=true;}Check(rejected && !c.Current().authoredFootLock,"original preview silently enabled adaptation");
        c.SetLoopRange(10.f/24.f,1.875f);c.SetLoopPreview(false);
        Check(!c.Current().sourcePreview && !c.Current().authoredFootLock,"return to authored movement enabled adaptation");
        for(int frame=0;frame<fps*2;++frame){
            c.Update(1.f/fps,frame<fps?glm::vec3(1,0,0):glm::vec3(0,0,-1));const auto& s=c.Current();
            const auto source=rig.Blend(idle,0,walk,s.loopStart+s.walkTime,s.walkBlend,false);
            for(size_t node=0;node<rig.nodes.size();++node){const int parent=rig.nodes[node].parent;if(parent<0)continue;
                const auto a=glm::inverse(c.Pose().world[parent])*c.Pose().world[node],b=glm::inverse(source.world[parent])*source.world[node];
                for(int col=0;col<4;++col)for(int row=0;row<4;++row)Check(std::abs(a[col][row]-b[col][row])<1e-4f,"authored movement overwrote local joint animation");
            }
        }
        Check(std::abs(c.Current().walkTime-std::fmod(c.Current().distance/c.Current().referenceSpeed,c.LoopEnd()-c.Current().loopStart))<.0001f,"authored movement lost stride/distance phase");
        for(int frame=0;frame<fps*2;++frame){
            c.Update(1.f/fps,{});const auto& state=c.Current();
            const auto expected=rig.Blend(idle,0,walk,state.loopStart+state.walkTime,state.walkBlend,false);
            for(size_t node=0;node<rig.nodes.size();++node){const int parent=rig.nodes[node].parent;if(parent<0)continue;
                const auto a=glm::inverse(c.Pose().world[parent])*c.Pose().world[node],b=glm::inverse(expected.world[parent])*expected.world[node];
                for(int col=0;col<4;++col)for(int row=0;row<4;++row)Check(std::abs(a[col][row]-b[col][row])<1e-4f,"interactive stop entered a non-locomotion pose");
            }
        }
        Check(c.Current().speed==0 && c.Current().walkBlend==0,"interactive stop failed to settle without ending clips");
        c.StartSourcePreview();c.StartStairs();Check(!c.Current().sourcePreview && c.Current().stairs,"source preview leaked into stairs");
    }
    std::cout<<"Original clip bone/morph fidelity, native timing, endpoint, restoration and authored movement phase passed\n";
}
void VerifyStarts(const AnimationRig& rig,const char* output=nullptr){
    std::ofstream csv;if(output){csv.open(output);csv<<"fps,side,direction,frame,start_stage,root_x,root_z,speed,phase,left_x,left_y,left_z,right_x,right_y,right_z,left_clearance,right_clearance\n";}
    float maxDrift=0,maxStep=0,maxKnee=0;
    for(int fps:{30,60,120})for(int first:{0,1})for(int heading:{0,1}){
        LegIK legs(rig,"both"),copyLegs(rig,"both");CharacterLocomotion c(legs),copy(copyLegs);
        c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);c.SetAuthoredFootLock(true);
        const float standingWidth=std::abs(c.Pose().world[legs.Leg(0).Foot()][3].z-c.Pose().world[legs.Leg(1).Foot()][3].z);
        Check(standingWidth>.28f && standingWidth<.4f,"grounded standing stance does not match walking width");
        auto initial=c.Snapshot();initial.next=first;c.Restore(initial);
        const auto direction=heading?glm::vec3(0,0,-1):glm::vec3(1,0,0);
        const float separation=glm::dot(glm::vec3(c.Pose().world[legs.Leg(0).Foot()][3]-c.Pose().world[legs.Leg(1).Foot()][3]),direction);
        const int expectedSwing=std::abs(separation)>.03f?(separation<0?0:1):first;
        auto prior=c.Pose();bool nextCopy=false,sawStep=false,sawHandoff=false;
        for(int frame=0;frame<int(fps*1.2f);++frame){
            const auto before=c.Current();c.Update(1.f/fps,direction);const auto& s=c.Current();
            if(nextCopy){copy.Update(1.f/fps,direction);Check(Difference(copy.Pose(),c.Pose())<1e-5f,"start snapshot continuation diverged");nextCopy=false;}
            if(s.start.stage==CharacterLocomotion::State::StartPlan::Step){sawStep=true;Check(s.start.swing==expectedSwing,"starting foot disagrees with current stance");}
            if(s.start.stage==CharacterLocomotion::State::StartPlan::Handoff)sawHandoff=true;
            const auto heights=c.AuthoredShoeHeights();
            if(csv)csv<<fps<<','<<first<<','<<heading<<','<<frame<<','<<int(s.start.stage)<<','<<s.position.x<<','<<s.position.z<<','<<s.speed<<','<<c.WalkPhase();
            for(size_t side=0;side<2;++side){const auto& leg=legs.Leg(side);
                const auto ankle=glm::vec3(c.Pose().world[leg.Foot()][3]),knee=glm::vec3(c.Pose().world[leg.Knee()][3]);
                const float delta=glm::length(ankle-glm::vec3(prior.world[leg.Foot()][3]));
                if(s.start.stage!=CharacterLocomotion::State::StartPlan::None || before.start.stage!=CharacterLocomotion::State::StartPlan::None){
                    maxStep=std::max(maxStep,delta*fps/60.f);const float kneeDelta=glm::length(knee-glm::vec3(prior.world[leg.Knee()][3]))*fps/60.f;
                    if(kneeDelta>maxKnee && kneeDelta>.08f)std::cerr<<"Start knee peak fps="<<fps<<" first="<<first<<" heading="<<heading<<" frame="<<frame<<" side="<<side<<" stage="<<int(s.start.stage)<<" delta="<<kneeDelta<<'\n';maxKnee=std::max(maxKnee,kneeDelta);
                    if(delta*fps/60.f>=.09f)std::cerr<<"Start jump fps="<<fps<<" first="<<first<<" heading="<<heading<<" frame="<<frame<<" side="<<side<<" delta="<<delta<<'\n';
                    Check(delta*fps/60.f<.09f,"first-step handoff snapped an ankle");
                    Check(kneeDelta<.085f,"first-step knee continuity regressed");
                    Check(heights[side]>=c.ContactGround()-.0005f,"first step penetrated floor");
                    Check(leg.Error()<.001f,"first step exceeded leg reach");
                }
                if(s.start.stage==CharacterLocomotion::State::StartPlan::Step && int(side)!=s.start.swing){
                    const float drift=glm::length(ankle-glm::vec3(s.start.start[side][3]));maxDrift=std::max(maxDrift,drift);Check(drift<.0005f,"starting support ankle drifted");
                }
                if(csv)csv<<','<<ankle.x<<','<<ankle.y<<','<<ankle.z;
            }
            if(csv)csv<<','<<heights[0]-c.ContactGround()<<','<<heights[1]-c.ContactGround()<<'\n';
            if(frame==int(fps*.2f) || frame==int(fps*.6f)){
                copy.Restore(c.Snapshot());Check(Difference(c.Pose(),copy.Pose())<1e-5f,"start snapshot changed pose");
                const auto paused=c.Pose();c.Update(0,{});Check(Difference(paused,c.Pose())<1e-6f,"paused first step changed pose");nextCopy=true;
            }
            prior=c.Pose();
        }
        Check(sawStep && sawHandoff && c.Current().start.stage==CharacterLocomotion::State::StartPlan::None && c.Current().speed>1,"first step failed to enter walking cycle");
    }
    for(float tap:{.05f,.15f,.3f}){
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);c.SetAuthoredFootLock(true);
        for(int repeat=0;repeat<2;++repeat){
            for(int i=0;i<int(tap*60);++i)c.Update(1.f/60,repeat?glm::vec3(0,0,-1):glm::vec3(1,0,0));
            const int swing=c.Current().start.swing;const auto prior=c.Pose();c.Update(1.f/60,{});
            Check(c.Current().start.stage==CharacterLocomotion::State::StartPlan::None && c.Current().stop.swing==swing,"short tap switched the landing foot");
            for(size_t side=0;side<2;++side){Check(glm::length(glm::vec3(c.Pose().world[legs.Leg(side).Foot()][3]-prior.world[legs.Leg(side).Foot()][3]))<.04f,"short tap release snapped a foot");Check(glm::length(glm::vec3(c.Pose().world[legs.Leg(side).Knee()][3]-prior.world[legs.Leg(side).Knee()][3]))<.085f,"short tap release snapped a knee");}
            for(int i=0;i<120;++i){c.Update(1.f/60,{});for(float y:c.AuthoredShoeHeights())Check(y>=c.ContactGround()-.0005f,"short tap sole penetrated floor");}
            Check(c.Current().stop.stage==CharacterLocomotion::State::StopPlan::Standing && c.Current().speed==0,"short tap failed to settle");
            const auto lateral=glm::vec3(std::sin(c.Current().yaw),0,std::cos(c.Current().yaw));
            const float width=std::abs(glm::dot(glm::vec3(c.Pose().world[legs.Leg(0).Foot()][3]-c.Pose().world[legs.Leg(1).Foot()][3]),lateral));
            Check(width>.28f && width<.4f,"stop returned to the wide source Idle stance");
        }
    }
    std::cout<<"Start support drift="<<maxDrift<<" max ankle step at 60Hz="<<maxStep<<" max knee step="<<maxKnee<<'\n';
}
void VerifyStops(const AnimationRig& rig,const char* output=nullptr,bool restartOnly=false){
    std::ofstream csv;if(output){csv.open(output);csv<<"case,fps,frame,time,stage,swing,root_x,speed,blend,left_x,left_y,left_z,right_x,right_y,right_z,left_clearance,right_clearance\n";}
    bool left=false,right=false;float worstDrift=0,worstStep=0;
    if(!restartOnly)for(int fps:{30,60,120})for(int release=0;release<4;++release){
        LegIK legs(rig,"both"),copyLegs(rig,"both");CharacterLocomotion c(legs),copy(copyLegs);
        c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);c.SetAuthoredFootLock(true);
        for(int i=0;i<int(fps*(1.5f+release*.25f*c.WalkDuration()));++i)c.Update(1.f/fps,{1,0,0});
        std::array<glm::vec3,2> prior;for(size_t side=0;side<2;++side)prior[side]=glm::vec3(c.Pose().world[legs.Leg(side).Foot()][3]);
        bool compareNext=false;
        for(int frame=0;frame<fps*2;++frame){
            const auto before=c.Current();c.Update(1.f/fps,{});
            if(compareNext){copy.Update(1.f/fps,{});Check(Difference(c.Pose(),copy.Pose())<1e-5f,"stop diverged after snapshot");compareNext=false;}
            const auto& s=c.Current();const auto& stop=s.stop;
            Check(s.speed<=before.speed+1e-5f,"stop accelerated body");
            if(stop.stage==CharacterLocomotion::State::StopPlan::Closing && stop.elapsed<stop.landingDuration+.33f)Check(s.speed>0,"body froze before the gathering foot landed");
            if(stop.stage==CharacterLocomotion::State::StopPlan::Landing){left|=stop.swing==0;right|=stop.swing==1;}
            const auto heights=c.AuthoredShoeHeights();
            if(csv)csv<<release<<','<<fps<<','<<frame<<','<<frame/float(fps)<<','<<int(stop.stage)<<','<<stop.swing<<','<<s.position.x<<','<<s.speed<<','<<s.walkBlend;
            for(size_t side=0;side<2;++side){
                const auto& leg=legs.Leg(side);const auto ankle=glm::vec3(c.Pose().world[leg.Foot()][3]);
                const float step=glm::length(ankle-prior[side]);worstStep=std::max(worstStep,step*fps/60.f);
                Check(step*fps/60.f<.09f,"stop contains an ankle jump");
                if(before.stop.stage==stop.stage && (stop.stage==CharacterLocomotion::State::StopPlan::Settling || stop.stage==CharacterLocomotion::State::StopPlan::Standing || (stop.stage==CharacterLocomotion::State::StopPlan::Landing && int(side)!=stop.swing) || (stop.stage==CharacterLocomotion::State::StopPlan::Closing && int(side)==stop.swing))){worstDrift=std::max(worstDrift,step);Check(step<.0005f,"support foot moved during stop");}
                Check(heights[side]>=c.ContactGround()-.0005f,"stop sole penetrated ground");
                Check(leg.Error()<.001f,"stop target was unreachable");
                prior[side]=ankle;if(csv)csv<<','<<ankle.x<<','<<ankle.y<<','<<ankle.z;
            }
            if(csv)csv<<','<<heights[0]-c.ContactGround()<<','<<heights[1]-c.ContactGround()<<'\n';
            if(frame%(fps/2)==3){copy.Restore(c.Snapshot());Check(Difference(c.Pose(),copy.Pose())<1e-5f,"stop snapshot changed pose");const auto pose=c.Pose();c.Update(0,{});Check(Difference(pose,c.Pose())<1e-6f,"paused stop changed pose");compareNext=true;}
        }
        Check(c.Current().speed==0 && c.Current().walkBlend==0 && c.Current().stop.stage==CharacterLocomotion::State::StopPlan::Standing,"stop did not reach stable idle");
        const auto revision=c.Current().poseRevision;c.Update(1.f/fps,{});Check(revision==c.Current().poseRevision,"standing stop invalidated history");
        const auto pose=c.Pose();c.Update(1.f/fps,{1,0,0});
        for(size_t side=0;side<2;++side)Check(glm::length(glm::vec3(c.Pose().world[legs.Leg(side).Foot()][3]-pose.world[legs.Leg(side).Foot()][3]))<.04f,"restart snapped a planted foot");
        for(int i=0;i<fps;++i)c.Update(1.f/fps,{1,0,0});
        Check(c.Current().stop.stage==CharacterLocomotion::State::StopPlan::None && c.Current().speed>1,"restart did not return to walking");
    }
    if(!restartOnly)Check(left && right,"stop checks missed one swing side");
    for(float resumeAt:{.1f,.4f,.8f}){
        LegIK legs(rig,"both"),copyLegs(rig,"both");CharacterLocomotion c(legs),copy(copyLegs);
        c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);c.SetAuthoredFootLock(true);
        for(int i=0;i<100;++i)c.Update(1.f/60,{0,0,-1});
        for(int i=0;i<int(resumeAt*60);++i)c.Update(1.f/60,{});
        auto previous=c.Pose();
        for(int i=0;i<60;++i){
            const bool wasResuming=c.Current().stop.stage==CharacterLocomotion::State::StopPlan::Restarting;
            c.Update(1.f/60,{0,0,-1});
            for(size_t side=0;side<2;++side){const float delta=glm::length(glm::vec3(c.Pose().world[legs.Leg(side).Foot()][3]-previous.world[legs.Leg(side).Foot()][3]));
                // Transition continuity is separate from the source clip's
                // faster swing later in uninterrupted walking.
                if(wasResuming || c.Current().stop.stage==CharacterLocomotion::State::StopPlan::Restarting){if(delta>=.09f)std::cerr<<"Restart jump resume="<<resumeAt<<" frame="<<i<<" side="<<side<<" delta="<<delta<<'\n';Check(delta<.09f,"interrupted stop snapped a foot");}
            }
            if(i==3){copy.Restore(c.Snapshot());Check(Difference(c.Pose(),copy.Pose())<1e-5f,"restart snapshot changed pose");copy.Update(1.f/60,{0,0,-1});}
            if(i==4)Check(Difference(c.Pose(),copy.Pose())<1e-5f,"restart snapshot diverged");
            previous=c.Pose();
        }
        Check(c.Current().stop.stage==CharacterLocomotion::State::StopPlan::None,"interrupted stop failed to resume");
        const auto good=c.Snapshot();auto bad=good;bad.stop.stage=CharacterLocomotion::State::StopPlan::Landing;bad.stop.locals.clear();
        bool rejected=false;try{copy.Restore(bad);}catch(const std::exception&){rejected=true;}
        Check(rejected,"invalid stop snapshot accepted");
    }
    std::cout<<"Stop support drift="<<worstDrift<<" max ankle step at 60Hz="<<worstStep<<'\n';
}
void VerifyGroundedTurns(const AnimationRig& rig){
    float peakAcceleration=0;
    for(int fps:{30,60,120}){
        LegIK legs(rig,"both"),restoredLegs(rig,"both");CharacterLocomotion c(legs),copy(restoredLegs);
        c.SetAuthoredWalking(true);c.SetLoopRange(10.f/24.f,1.875f);c.SetAuthoredFootLock(true);
        float releaseRate=0;bool checkedRestore=false;
        for(int frame=0;frame<fps*3;++frame){
            const float time=frame/float(fps);const auto input=time<1?glm::vec3(1,0,0):time<1.5f?glm::vec3(0,0,-1):glm::vec3(0);
            const auto before=c.Current();c.Update(1.f/fps,input);
            const auto& state=c.Current();const float acceleration=std::abs(state.yawRate-before.yawRate)*fps;
            peakAcceleration=std::max(peakAcceleration,acceleration);Check(acceleration<3.61f,"grounded turn angular speed jumped");
            Check(std::abs(state.yawRate)<=1.201f,"grounded turn exceeded rate limit");
            for(float y:c.AuthoredShoeHeights())Check(y>=c.ContactGround()-.0005f,"turn-stop penetrated floor");
            if(frame==fps+fps/2){releaseRate=state.yawRate;Check(releaseRate>.5f,"turn stopped rotating immediately on release");copy.Restore(c.Snapshot());Check(Difference(copy.Pose(),c.Pose())<1e-5f,"turn-stop snapshot changed pose");copy.Update(1.f/fps,{});checkedRestore=true;}
            if(frame==fps+fps/2+1)Check(Difference(copy.Pose(),c.Pose())<1e-5f,"turn-stop snapshot diverged");
        }
        Check(checkedRestore && releaseRate>0 && c.Current().yawRate==0 && c.Current().speed==0 && c.Current().stop.stage==CharacterLocomotion::State::StopPlan::Standing,"turn-stop failed to settle");
    }
    std::cout<<"Grounded turn maximum angular acceleration="<<peakAcceleration<<'\n';
}
int main(int argc,char** argv){try{
    Check(argc>=2,"asset required");const auto rig=AnimationRig::Load(argv[1]);
    size_t walk=0,idle=0;for(size_t i=0;i<rig.clips.size();++i){if(rig.clips[i].name=="walking")walk=i;if(rig.clips[i].name=="Idle")idle=i;}
    Check(rig.clips[walk].name=="walking","missing walking");
    if(argc>3 && std::string(argv[2])=="--acceptance-probe"){ExportAuthoredAcceptance(rig,argv[3]);return 0;}
    if(argc>2 && std::string(argv[2])=="--fidelity-probe"){VerifyAuthoredFidelity(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--turn-probe"){VerifyGroundedTurns(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--start-probe"){VerifyStarts(rig,argc>3?argv[3]:nullptr);return 0;}
    if(argc>2 && std::string(argv[2])=="--restart-probe"){VerifyStops(rig,nullptr,true);return 0;}
    if(argc>3 && std::string(argv[2])=="--stop-probe"){VerifyStops(rig,argv[3]);return 0;}
    if(argc>3 && std::string(argv[2])=="--phase-probe"){
        auto node=[&](const char* name){for(size_t n=0;n<rig.nodes.size();++n)if(rig.nodes[n].name==name)return int(n);throw std::runtime_error("probe joint missing");};
        const int sl=node("UpperArm.L"),sr=node("UpperArm.R");
        auto hand=[&](int arm){for(size_t n=0;n<rig.nodes.size();++n)if(rig.nodes[n].name.rfind("Hand.",0)==0)for(int p=int(n);p>=0;p=rig.nodes[p].parent)if(p==arm)return int(n);throw std::runtime_error("missing hand chain");};
        const int hl=hand(sl),hr=hand(sr);
        const auto base=rig.Sample(idle,0);auto forward=glm::vec3(base.world[node("Toes.L")][3]-base.world[node("Foot.L")][3])+glm::vec3(base.world[node("Toes.R")][3]-base.world[node("Foot.R")][3]);forward.y=0;forward=glm::normalize(forward);
        LegIK rawLegs(rig,"both"),fixedLegs(rig,"both");CharacterLocomotion raw(rawLegs),fixed(fixedLegs);
        for(auto* c:{&raw,&fixed}){c->SetAuthoredWalking(true);c->SetLoopRange(10.f/24.f,1.875f);}fixed.SetAuthoredFootLock(true);
        LegIK stairLegs(rig,"both");CharacterLocomotion stairs(stairLegs);stairs.StartStairs();
        std::ofstream out(argv[3]);out<<"phase,leg_lead,opposite_arm_lead,raw_left_bend,fixed_left_bend,raw_right_bend,fixed_right_bend,left_weight,right_weight,left_lift,right_lift,stair_leg_lead,stair_opposite_arm\n";
        for(int i=0;i<=240;++i){
            const float phase=i/240.f;const auto pose=rig.Sample(walk,10.f/24.f+phase*(1.875f-10.f/24.f),false);
            const float legLead=glm::dot(glm::vec3(pose.world[node("Foot.L")][3]-pose.world[node("UpperLeg.L")][3]-pose.world[node("Foot.R")][3]+pose.world[node("UpperLeg.R")][3]),forward);
            const float armLead=glm::dot(glm::vec3(pose.world[hr][3]-pose.world[sr][3]-pose.world[hl][3]+pose.world[sl][3]),forward);
            raw.Update(1.f/60,{1,0,0});fixed.Update(1.f/60,{1,0,0});
            auto bend=[&](const RigPose& p,const LegIK& leg){const auto hip=glm::vec3(p.world[leg.Hip()][3]),knee=glm::vec3(p.world[leg.Knee()][3]),ankle=glm::vec3(p.world[leg.Foot()][3]);const auto axis=glm::normalize(ankle-hip);return (knee-hip-axis*glm::dot(knee-hip,axis)).x;};
            const auto d=fixed.FootLockDiagnostics();out<<phase<<','<<legLead<<','<<armLead;
            for(size_t side=0;side<2;++side)out<<','<<bend(raw.Pose(),rawLegs.Leg(side))<<','<<bend(fixed.Pose(),fixedLegs.Leg(side));
            out<<','<<d.weight[0]<<','<<d.weight[1]<<','<<d.groundLift[0]<<','<<d.groundLift[1];
            stairs.SeekStairs(StairCourse::Delay+(1+2*phase)*StairCourse::StepSeconds);const auto& w=stairs.Pose().world;
            out<<','<<(w[node("Foot.L")][3].x-w[node("UpperLeg.L")][3].x-w[node("Foot.R")][3].x+w[node("UpperLeg.R")][3].x)<<','<<(w[hr][3].x-w[sr][3].x-w[hl][3].x+w[sl][3].x)<<'\n';
        }
        return 0;
    }

    LegIK legs(rig,"both");CharacterLocomotion control(legs);control.SetAuthoredWalking(true);control.SetReferenceSpeed(.35f);
    Check(Difference(control.Pose(),rig.Sample(idle,0))<1e-5f,"authored idle changed source pose");
    Check(Difference(rig.Blend(idle,0,walk,.7f,1),rig.Sample(walk,.7f))<1e-5f,"full blend differs from authored pose");
    Check(Difference(rig.Blend(idle,0,walk,.7f,0),rig.Sample(idle,0))<1e-5f,"zero blend differs from idle");
    for(int i=0;i<200;++i)control.Update(1.f/60,{1,0,0});
    const auto moving=control.Current();
    Check(moving.authored && moving.distance>.8f && moving.walkBlend>.99f,"authored walking failed to advance");
    const auto expectedLocal=rig.Blend(idle,0,walk,moving.walkTime,moving.walkBlend);
    for(size_t n=0;n<rig.nodes.size();++n)if(rig.nodes[n].parent>=0){
        const size_t parent=size_t(rig.nodes[n].parent);
        const auto a=glm::inverse(control.Pose().world[parent])*control.Pose().world[n];
        const auto b=glm::inverse(expectedLocal.world[parent])*expectedLocal.world[n];
        for(int c=0;c<4;++c)for(int r=0;r<4;++r)Check(std::abs(a[c][r]-b[c][r])<1e-4f,"procedural correction overwrote authored local pose");
    }
    const float duration=rig.clips[walk].end-rig.clips[walk].start;
    Check(std::abs(moving.walkTime-std::fmod(moving.distance/moving.referenceSpeed,duration))<.0001f,"walk phase does not track distance");
    LegIK restoredLegs(rig,"both");CharacterLocomotion restored(restoredLegs);restored.Restore(moving);
    Check(Difference(control.Pose(),restored.Pose())<1e-6f,"snapshot changed authored pose");
    for(int i=0;i<30;++i){control.Update(1.f/60,{0,0,-1});restored.Update(1.f/60,{0,0,-1});}
    Check(Difference(control.Pose(),restored.Pose())<1e-6f,"restored walk diverged");
    const auto paused=control.Pose();control.Update(0,{});Check(Difference(paused,control.Pose())<1e-6f,"zero dt changed pose");
    for(int i=0;i<200;++i)control.Update(1.f/60,{});
    Check(control.Current().speed==0 && control.Current().walkBlend==0,"stop failed to settle to idle");
    const auto revision=control.Current().poseRevision;control.Update(1.f/60,{});
    Check(control.Current().poseRevision==revision,"settled idle invalidates history");
    control.SetReferenceSpeed(.5f);control.Reset();Check(control.Current().authored && control.Current().referenceSpeed==.5f && control.Current().walkTime==0,"reset lost mode/calibration");
    for(int fps:{30,60,120}){
        control.Reset();for(int i=0;i<fps*2;++i)control.Update(1.f/fps,{1,0,0});
        Check(std::abs(control.Current().distance-.879f)<.02f,"frame rate changed travel distance");
    }
    control.SetLoopRange(.4f,1.6f);control.SetLoopPreview(true);control.SeekWalk(1.6f);
    Check(Difference(control.Pose(),rig.Sample(walk,1.6f,false))<1e-5f,"trim end does not show source endpoint");
    const auto tracks=control.WalkTrajectory(60);
    Check(tracks.size()==61 && tracks.front().time==.4f && tracks.back().time==1.6f,"trajectory does not cover trimmed endpoints");
    const auto previewState=control.Snapshot();restored.Restore(previewState);
    Check(Difference(restored.Pose(),control.Pose())<1e-6f && restored.Current().loopPreview && restored.Current().loopStart==.4f,"preview snapshot lost range or pose");
    for(int i=0;i<100;++i)control.Update(.05f,{1,0,0});
    Check(glm::length(control.Current().position)==0 && control.Current().walkTime<1.2f,"preview moved body or escaped loop");
    const auto beforeInvalid=control.Pose();bool rejected=false;
    try{control.SetLoopRange(.8f,.8f);}catch(const std::exception&){rejected=true;}
    Check(rejected && Difference(beforeInvalid,control.Pose())==0,"invalid loop changed pose");
    control.Reset();Check(control.Current().loopStart==.4f && control.LoopEnd()==1.6f && control.Current().loopPreview,"reset lost loop settings");
    control.SetLoopRange(0,duration);control.SeekWalk(duration);
    Check(Difference(control.Pose(),rig.Sample(walk,duration,false))<1e-5f,"full clip endpoint wrapped to start");
    Check(Difference(control.Pose(),rig.Sample(walk,0))>.01f,"endpoint test failed to distinguish seam");
    control.SetLoopRange(10.f/24.f,1.875f);control.SeekWalk(10.f/24.f);const auto cycleStart=control.Pose();control.SeekWalk(1.875f);
    Check(Difference(cycleStart,control.Pose())<1e-4f,"recommended cycle does not close full-body pose");
    const auto& cycleTracks=control.WalkTrajectory();
    for(size_t side=0;side<2;++side)Check(glm::length(cycleTracks.front().feet[side]-cycleTracks.back().feet[side])<1e-4f,"recommended foot cycle does not close");
    control.SetLoopPreview(false);Check(!control.Current().loopPreview && control.Current().walkTime==0,"leaving preview did not restart movement");
    for(int i=0;i<200;++i)control.Update(1.f/60,{1,0,0});
    Check(std::abs(control.Current().walkTime-std::fmod(control.Current().distance/control.Current().referenceSpeed,control.LoopEnd()-control.Current().loopStart))<1e-4f,"trimmed movement phase failed to wrap by travel distance");
    Check(CharacterLocomotion::InContactWindow(0,{.6f,.2f}) && CharacterLocomotion::InContactWindow(1,{.6f,.2f}),"contact window failed across seam");
    Check(CharacterLocomotion::InContactWindow(.6f,{.6f,.2f}) && !CharacterLocomotion::InContactWindow(.2f,{.6f,.2f}),"contact window endpoints are not half-open");
    const auto beforeCalibration=control.Pose();const auto calibrationRevision=control.Current().poseRevision;
    control.SetContactWindow(0,.6f,.2f);control.SetContactWindow(1,.1f,.7f);control.SetContactGround(-.05f);control.SetContactLabels(true);
    Check(Difference(beforeCalibration,control.Pose())==0 && control.Current().poseRevision==calibrationRevision,"contact metadata modified authored animation");
    const auto contactState=control.Snapshot();restored.Restore(contactState);
    Check(restored.Current().contactLabels && restored.Current().groundOffset==-.05f && restored.Current().supportWindows[0]==glm::vec2(.6f,.2f),"snapshot lost contact calibration");
    rejected=false;try{control.SetContactWindow(0,.2f,.2f);}catch(const std::exception&){rejected=true;}
    Check(rejected && control.Current().supportWindows[0]==glm::vec2(.6f,.2f),"empty contact window mutated calibration");
    control.Reset();Check(control.Current().contactLabels && control.Current().groundOffset==-.05f,"reset lost contact metadata");
    Check(!control.ContactLabelsActive(),"Idle pose advertised walking support labels");
    control.SetLoopPreview(true);control.SeekWalk(control.Current().loopStart);
    Check(control.ContactLabelsActive(),"preview did not enable draft labels");
    const auto sourceHeight=control.AuthoredShoeHeights();const auto& checkedTrack=control.WalkTrajectory();
    for(size_t side=0;side<2;++side)Check(std::abs(sourceHeight[side]-checkedTrack.front().shoeMinY[side])<1e-5f,"sampled shoe minimum differs from displayed pose");
    const auto anchors=control.AuthoredFeet();
    for(size_t side=0;side<2;++side)Check(std::abs(anchors[side].y-sourceHeight[side])<1e-6f,"shoe marker does not identify sampled minimum vertex");
    control.SetContactSkinning(false);const auto linearHeight=control.AuthoredShoeHeights();const auto& linearTrack=control.WalkTrajectory();
    for(size_t side=0;side<2;++side)Check(std::abs(linearHeight[side]-linearTrack.front().shoeMinY[side])<1e-5f,"linear skinning contact cache is stale");
    control.SetContactSkinning(true);
    control.SetLoopRange(.4f,1.6f);Check(!control.Current().contactLabels,"range edit retained stale support labels");
    control.SetLoopRange(10.f/24.f,1.875f);control.SetLoopPreview(false);
    const auto& shoeTracks=control.WalkTrajectory();
    for(size_t side=0;side<2;++side){float minHeight=1e6f,maxHeight=-1e6f;for(const auto& s:shoeTracks){minHeight=std::min(minHeight,s.shoeMinY[side]);maxHeight=std::max(maxHeight,s.shoeMinY[side]);}std::cout<<"Shoe height "<<side<<" "<<minHeight<<" "<<maxHeight<<" idle ground "<<control.WalkGround()<<'\n';}
    if(argc>3){std::ofstream out(argv[3]);out<<"phase,left_x,left_y,left_shoe,right_x,right_y,right_shoe\n";for(size_t i=0;i<shoeTracks.size();++i){const auto& s=shoeTracks[i];out<<float(i)/(shoeTracks.size()-1)<<','<<s.feet[0].x<<','<<s.feet[0].y<<','<<s.shoeMinY[0]<<','<<s.feet[1].x<<','<<s.feet[1].y<<','<<s.shoeMinY[1]<<'\n';}}
    control.Reset();control.SetLoopRange(10.f/24.f,1.875f);control.SetContactGround(0);control.SetContactWindow(0,.62f,.22f);control.SetContactWindow(1,.12f,.66f);control.SetReferenceSpeed(1.25f);control.SetAuthoredFootLock(true);
    int fullLocks[2]={0,0},clamps=0,maxPelvisFrame=0;float maxLockedError=0,maxPelvis=0,maxSourceError=0;
    for(int frame=0;frame<600;++frame){
        const auto prior=control.Current();control.Update(1.f/60,frame<400?glm::vec3(1,0,0):glm::vec3(0));
        const auto state=control.Current();const auto d=control.FootLockDiagnostics();
        if(std::abs(d.pelvis)>maxPelvis){maxPelvis=std::abs(d.pelvis);maxPelvisFrame=frame;}
        for(size_t side=0;side<2;++side){
            if(state.locks[side].support && prior.locks[side].support)Check(state.locks[side].anchor==prior.locks[side].anchor,"support anchor drifted");
            clamps+=d.clamped[side]?1:0;
            if(d.weight[side]==0 && d.pelvis!=0)Check(legs.Leg(side).Error()<.0005f,"pelvis correction displaced authored swing ankle");
            if(d.weight[side]>.999f && !d.clamped[side]){Check(control.AuthoredShoeHeights()[side]>=control.ContactGround()-.0005f,"reachable straight-walk sole penetrates ground");++fullLocks[side];maxSourceError=std::max(maxSourceError,d.sourceError[side]);maxLockedError=std::max(maxLockedError,d.error[side]);Check(d.error[side]<.0005f,"reachable planted vertex missed anchor");}
            Check(std::isfinite(d.error[side]) && std::isfinite(d.reach[side]),"nonfinite authored IK diagnostics");
        }
        if(frame==170){const auto stateCopy=control.Snapshot();restored.Restore(stateCopy);Check(Difference(control.Pose(),restored.Pose())<1e-5f,"snapshot lost planted-foot solution");const auto pose=control.Pose();control.Update(0,{});Check(Difference(pose,control.Pose())<1e-6f,"zero dt changed planted pose");}
    }
    Check(fullLocks[0]>10 && fullLocks[1]>10,"both authored feet did not lock");
    const auto& finalPose=control.Pose();
    const float legLength=glm::length(glm::vec3(finalPose.world[legs.Hip()][3]-finalPose.world[legs.Knee()][3]))+glm::length(glm::vec3(finalPose.world[legs.Knee()][3]-finalPose.world[legs.Foot()][3]));
    Check(maxSourceError>.05f,"lock test did not exercise source anchor drift");
    const auto settledRevision=control.Current().poseRevision;control.Update(1.f/60,{});Check(control.Current().poseRevision==settledRevision,"settled foot locks invalidated history");
    Check(maxPelvis<=legLength*.1201f && control.Current().lockPelvisY==0 && control.Current().locks[0].weight==0 && control.Current().locks[1].weight==0,"stopped locks failed to release");
    std::cout<<"Authored foot locks full="<<fullLocks[0]<<","<<fullLocks[1]<<" clamped="<<clamps<<" source_error="<<maxSourceError<<" max_error="<<maxLockedError<<" pelvis="<<maxPelvis<<" pelvis_frame="<<maxPelvisFrame<<'\n';
    control.SetAuthoredFootLock(false);Check(!control.Current().authoredFootLock && control.Current().lockPelvisY==0,"disabling lock retained correction");
    LegIK routeLegs(rig,"both"),baselineLegs(rig,"both");CharacterLocomotion route(routeLegs),baseline(baselineLegs);
    route.SetAuthoredWalking(true);baseline.SetAuthoredWalking(true);route.SetLoopRange(10.f/24.f,1.875f);baseline.SetLoopRange(10.f/24.f,1.875f);
    route.SetReferenceSpeed(1.25f);baseline.SetReferenceSpeed(1.25f);route.StartRoute(true,false);baseline.StartRoute(false,false);
    // Optional paired measurements use the same replay clock and movement path.
    std::ofstream routeCsv;
    if(argc>4){routeCsv.open(argv[4]);Check(bool(routeCsv),"cannot open route measurements");routeCsv<<"frame,time,stage,side,phase,weight,clamped,target_error,source_error,locked_min_y,baseline_min_y,ground,pelvis,release\n";}
    bool releaseSnapshotChecked=false;
    int routeFull=0,routeClamps=0;float routeError=0,weightDelta=0,footStep=0,kneeStep=0,kneeRotation=0,baselineStep=0;
    for(int frame=0;frame<780;++frame){
        const auto previous=route.Current();
        std::array<glm::vec3,2> previousFoot,previousKnee,baselinePreviousFoot;std::array<glm::quat,2> previousRotation,previousBaselineRotation;
        auto rotationOf=[](glm::mat4 m){for(int c=0;c<3;++c)m[c]/=glm::length(glm::vec3(m[c]));return glm::normalize(glm::quat_cast(glm::mat3(m)));};
        for(size_t side=0;side<2;++side){const auto& leg=routeLegs.Leg(side);previousFoot[side]=glm::vec3(route.Pose().world[leg.Foot()][3]);previousKnee[side]=glm::vec3(route.Pose().world[leg.Knee()][3]);previousRotation[side]=rotationOf(route.Pose().world[leg.Knee()]);previousBaselineRotation[side]=rotationOf(baseline.Pose().world[baselineLegs.Leg(side).Knee()]);baselinePreviousFoot[side]=glm::vec3(baseline.Pose().world[baselineLegs.Leg(side).Foot()][3]);}
        route.Update(1.f/60,{});baseline.Update(1.f/60,{1,0,0});
        const auto& now=route.Current();const auto d=route.FootLockDiagnostics();
        for(size_t side=0;side<2;++side)Check(route.AuthoredShoeHeights()[side]>=route.ContactGround()-.0005f,"route plane guard left sole penetration");
        if(routeCsv){
            const auto lockedHeights=route.AuthoredShoeHeights(),baselineHeights=baseline.AuthoredShoeHeights();
            for(size_t side=0;side<2;++side)routeCsv<<frame<<','<<now.routeTime<<','<<CharacterLocomotion::RouteStage(now.routeTime)<<','<<side<<','<<route.WalkPhase()<<','<<d.weight[side]<<','<<d.clamped[side]<<','<<d.error[side]<<','<<d.sourceError[side]<<','<<lockedHeights[side]<<','<<baselineHeights[side]<<','<<route.ContactGround()<<','<<d.pelvis<<','<<CharacterLocomotion::ReleaseName(now.locks[side].reason)<<'\n';
        }
        if(now.turnReleases!=previous.turnReleases)std::cout<<"Turn release time="<<now.routeTime<<" frame="<<frame<<'\n';
        Check(glm::length(now.position-baseline.Current().position)<1e-5f && std::abs(now.yaw-baseline.Current().yaw)<1e-5f,"IK changed replay movement path");
        Check(std::abs(now.position.x)<1.9f && std::abs(now.position.z)<1.9f,"route hit movement boundary");
        for(size_t side=0;side<2;++side){
            const auto& leg=routeLegs.Leg(side);
            if(d.weight[side]==0){const auto a=glm::vec3(route.Pose().world[leg.Foot()][3]),b=glm::vec3(baseline.Pose().world[baselineLegs.Leg(side).Foot()][3]);Check(glm::length(glm::vec2(a.x-b.x,a.z-b.z))<.0005f,"plane guard pinned horizontal swing motion");}
            baselineStep=std::max(baselineStep,glm::length(glm::vec3(baseline.Pose().world[baselineLegs.Leg(side).Foot()][3])-baselinePreviousFoot[side]));
            footStep=std::max(footStep,glm::length(glm::vec3(route.Pose().world[leg.Foot()][3])-previousFoot[side]));
            kneeStep=std::max(kneeStep,glm::length(glm::vec3(route.Pose().world[leg.Knee()][3])-previousKnee[side]));
            const float angleStep=glm::degrees(2*std::acos(glm::clamp(std::abs(glm::dot(previousRotation[side],rotationOf(route.Pose().world[leg.Knee()]))),0.f,1.f)));
            if(angleStep>kneeRotation){kneeRotation=angleStep;std::cout<<"[Knee Peak] frame="<<frame<<" side="<<side<<" stage="<<CharacterLocomotion::RouteStage(now.routeTime)<<" angle="<<angleStep<<" source_angle="<<glm::degrees(2*std::acos(glm::clamp(std::abs(glm::dot(previousBaselineRotation[side],rotationOf(baseline.Pose().world[baselineLegs.Leg(side).Knee()]))),0.f,1.f)))<<" previous_lift="<<previous.locks[side].groundLift<<" ground_lift="<<d.groundLift[side]<<" weight="<<d.weight[side]<<'\n';}
            const auto& lock=now.locks[side];weightDelta=std::max(weightDelta,std::abs(lock.weight-previous.locks[side].weight));
            if(lock.support && previous.locks[side].support)Check(lock.anchor==previous.locks[side].anchor,"turn recaptured support anchor");
            if(lock.blocked && lock.weight>previous.locks[side].weight+1e-5f)throw std::runtime_error("blocked lock increased influence");
            routeClamps+=d.clamped[side]?1:0;
            if(d.weight[side]>.999f && !d.clamped[side]){Check(route.AuthoredShoeHeights()[side]>=route.ContactGround()-.0005f,"fully weighted reachable sole penetrates ground");++routeFull;routeError=std::max(routeError,d.error[side]);Check(d.error[side]<.0005f,"turning reachable anchor drifted");}
            Check(std::isfinite(d.error[side]),"turning IK became nonfinite");
        }
        if(frame==364){const auto snapshot=route.Snapshot();restored.Restore(snapshot);Check(Difference(restored.Pose(),route.Pose())<1e-5f,"smoothing snapshot changed pose");const auto paused=route.Pose();route.Update(0,{});Check(Difference(paused,route.Pose())<1e-6f,"paused smoothing changed pose");restored.Update(1.f/60,{});}
        if(frame==365)Check(Difference(restored.Pose(),route.Pose())<1e-5f,"smoothing diverged after restoring snapshot");
        if(!releaseSnapshotChecked && ((now.locks[0].blocked && now.locks[0].weight>0) || (now.locks[1].blocked && now.locks[1].weight>0))){const auto state=route.Snapshot();restored.Restore(state);Check(Difference(restored.Pose(),route.Pose())<1e-5f && restored.Current().routeTime==state.routeTime,"rebuild lost replay or turning release state");releaseSnapshotChecked=true;}
    }
    Check(releaseSnapshotChecked && route.Current().turnReleases>0 && route.Current().stopReleases>0 && routeFull>20,"route did not exercise turning/stopping locks");
    Check(footStep<baselineStep+.04f,"locking introduced a large additional ankle step");
    Check(footStep<.12f && kneeStep<.18f && kneeRotation<45.f,"route contains a large foot/knee discontinuity");
    Check(kneeStep<.08f && kneeRotation<6.8f,"contact smoothing regressed on the 60 Hz reference replay");
    Check(weightDelta<.15f,"IK influence jumped during route");
    Check(route.Current().routeTime==CharacterLocomotion::RouteDuration && route.Current().speed==0 && route.Current().walkBlend==0 && route.Current().locks[0].weight==0 && route.Current().locks[1].weight==0 && route.Current().lockPelvisY==0,"route did not settle completely");
    const auto routeRevision=route.Current().poseRevision;route.Update(1.f/60,{});Check(route.Current().poseRevision==routeRevision,"finished route invalidated static history");
    std::cout<<"Route full="<<routeFull<<" error="<<routeError<<" clamped="<<routeClamps<<" turn_release="<<route.Current().turnReleases<<" stop_release="<<route.Current().stopReleases<<" weight_delta="<<weightDelta<<" foot_step="<<footStep<<" knee_step="<<kneeStep<<" knee_rotation="<<kneeRotation<<" baseline_step="<<baselineStep<<'\n';
    LegIK rejectedLegs(rig,"both");CharacterLocomotion rejectedRestore(rejectedLegs);const auto beforeRejected=rejectedRestore.Pose();
    auto invalidState=route.Snapshot();invalidState.locks[0].weight=std::numeric_limits<float>::quiet_NaN();
    rejected=false;try{rejectedRestore.Restore(invalidState);}catch(const std::exception&){rejected=true;}
    Check(rejected && !rejectedRestore.Current().authored && Difference(beforeRejected,rejectedRestore.Pose())==0,"rejected snapshot mutated gait mode or pose");
    for(int field=0;field<2;++field){auto invalid=route.Snapshot();if(field==0)invalid.locks[0].groundLift=-1;else{invalid.locks[0].bendValid=true;invalid.locks[0].bendDirection={0,0,0};}rejected=false;try{rejectedRestore.Restore(invalid);}catch(const std::exception&){rejected=true;}Check(rejected && !rejectedRestore.Current().authored && Difference(beforeRejected,rejectedRestore.Pose())==0,"invalid smoothing snapshot mutated pose");}
    const auto routeEnd=route.Current().position;
    for(int fps:{30,120}){
        route.StartRoute(true,false);int lockedSamples=0;
        for(int frame=0;frame<fps*13;++frame){route.Update(1.f/fps,{});const auto d=route.FootLockDiagnostics();for(size_t side=0;side<2;++side){Check(route.AuthoredShoeHeights()[side]>=route.ContactGround()-.0005f,"frame rate changed release plane protection");if(d.weight[side]>.999f && !d.clamped[side]){Check(route.AuthoredShoeHeights()[side]>=route.ContactGround()-.0005f,"frame rate changed sole clearance");++lockedSamples;Check(d.error[side]<.0005f,"frame rate changed reachable lock precision");}}}
        Check(glm::length(route.Current().position-routeEnd)<.002f && lockedSamples>10 && route.Current().walkBlend==0,"frame rate changed replay path or stopping");
    }
    LegIK flatStairLegs(rig,"both"),rollStairLegs(rig,"both");CharacterLocomotion flatStairs(flatStairLegs),rollStairs(rollStairLegs);
    flatStairs.StartStairs();flatStairs.SetStairToeOff(false);rollStairs.StartStairs();
    const float lateTransfer=StairCourse::Delay+2.98f*StairCourse::StepSeconds;
    flatStairs.SeekStairs(lateTransfer);rollStairs.SeekStairs(lateTransfer);
    std::cout<<"[Toe-off Comparison] flat_knee="<<flatStairs.Stairs().kneeFlex[0]<<" roll_knee="<<rollStairs.Stairs().kneeFlex[0]<<" pelvis_gain="<<rollStairs.Current().position.y-flatStairs.Current().position.y<<'\n';
    Check(rollStairs.Current().position.y>flatStairs.Current().position.y+.01f && rollStairs.Stairs().kneeFlex[0]<flatStairs.Stairs().kneeFlex[0]-5.f,"toe-off did not release pelvis rise and leading-leg extension");
    const auto beforeToggle=flatStairs.Current().stairTime;flatStairs.SetStairToeOff(true);Check(flatStairs.Current().stairTime==beforeToggle && Difference(flatStairs.Pose(),rollStairs.Pose())<1e-5f,"toe-off comparison changed playback time or pose determinism");
    LegIK naturalLegs(rig,"both");CharacterLocomotion natural(naturalLegs);natural.SetAuthoredWalking(true);natural.SetLoopRange(10.f/24.f,1.875f);
    const float fittedSpeed=natural.Current().referenceSpeed;
    natural.SetLoopRange(.8f,.821f);Check(!natural.Current().autoStride && natural.Current().referenceSpeed==fittedSpeed,"short trim should retain the reference instead of failing fitting");
    natural.SetLoopRange(10.f/24.f,1.875f);Check(natural.CalibrateWalkStride(),"normal source cycle failed stride fitting");
    Check(fittedSpeed>1.f && fittedSpeed<1.7f,"source backward stroke produced an implausible cruise speed");
    for(int fps:{30,60,120}){
        natural.Reset();for(int frame=0;frame<fps;++frame)natural.Update(1.f/fps,{1,0,0});
        const auto begin=natural.Current();const auto hipBefore=glm::vec3(natural.Pose().world[naturalLegs.Pelvis()][3]);const float cycle=natural.LoopEnd()-begin.loopStart;float left=cycle;
        while(left>1e-6f){const float dt=std::min(left,1.f/fps);natural.Update(dt,{1,0,0});left-=dt;}
        const auto end=natural.Current();
        const auto hipTravel=glm::vec3(natural.Pose().world[naturalLegs.Pelvis()][3])-hipBefore;
        Check(std::abs(glm::length(end.position-begin.position)-natural.WalkCycleDistance())<.001f && std::abs(hipTravel.x-natural.WalkCycleDistance())<.002f && std::abs(hipTravel.y)<.002f,"world-space body travel did not match the source cycle");
        Check(std::abs((end.distance-begin.distance)-natural.WalkCycleDistance())<.001f,"one source cycle did not cover its fitted stride");
        Check(std::abs(std::remainder(end.walkTime-begin.walkTime,cycle))<.001f && std::abs(end.speed-fittedSpeed)<1e-5f,"normal input did not play the source clip at native cadence");
        natural.StartRoute(true);for(int frame=0;frame<fps*13;++frame)natural.Update(1.f/fps,{});
        Check(natural.Current().routeTime==CharacterLocomotion::RouteDuration && natural.Current().walkBlend==0,"native-pace route failed to settle");
    }
    std::cout<<"[Stride Fit] speed="<<fittedSpeed<<" cycle_distance="<<natural.WalkCycleDistance()<<" stair_step_seconds="<<StairCourse::StepSeconds<<'\n';
    // A near-straight authored left knee must not select the reverse IK branch.
    for(int fps:{30,60,120}){
        LegIK hingeLegs(rig,"both");CharacterLocomotion hinge(hingeLegs);hinge.SetAuthoredWalking(true);hinge.SetLoopRange(10.f/24.f,1.875f);hinge.SetAuthoredFootLock(true);
        for(int frame=0;frame<fps*4;++frame){hinge.Update(1.f/fps,{1,0,0});if(hinge.Current().walkBlend<.01f)continue;
            for(size_t side=0;side<2;++side){const auto& l=hingeLegs.Leg(side);const auto& w=hinge.Pose().world;const auto h=glm::vec3(w[l.Hip()][3]),k=glm::vec3(w[l.Knee()][3]),a=glm::vec3(w[l.Foot()][3]);const auto axis=glm::normalize(a-h);Check((k-h-axis*glm::dot(k-h,axis)).x>=-.001f,"grounded walking chose a reverse knee branch");}
        }
    }
    {
        auto joint=[&](const char* name){for(size_t i=0;i<rig.nodes.size();++i)if(rig.nodes[i].name==name)return int(i);throw std::runtime_error("arm test joint missing");};
        auto endpoint=[&](int root){for(size_t i=0;i<rig.nodes.size();++i)if(rig.nodes[i].name.rfind("Hand.",0)==0)for(int p=int(i);p>=0;p=rig.nodes[p].parent)if(p==root)return int(i);throw std::runtime_error("arm test endpoint missing");};
        const int la=joint("UpperArm.L"),ra=joint("UpperArm.R"),lh=endpoint(la),rh=endpoint(ra);
        LegIK armLegs(rig,"both");CharacterLocomotion arms(armLegs);arms.StartStairs();
        for(int move=1;move<=3;++move)for(float phase:{.45f,.65f,.86f}){
            arms.SeekStairs(StairCourse::Delay+(move+phase)*StairCourse::StepSeconds);const auto& w=arms.Pose().world;
            const float legs=w[armLegs.Leg(0).Foot()][3].x-w[armLegs.Leg(0).Hip()][3].x-w[armLegs.Leg(1).Foot()][3].x+w[armLegs.Leg(1).Hip()][3].x;
            const float opposite=w[rh][3].x-w[ra][3].x-w[lh][3].x+w[la][3].x;
            Check(std::abs(legs)>.08f && legs*opposite>0,"stairs produced ipsilateral arm/leg lead");
        }
    }
    const auto restStairPose=rig.Sample(idle,0);
    for(int fps:{30,60,120}){
        LegIK stairLegs(rig,"both");CharacterLocomotion stairs(stairLegs);stairs.StartStairs();
        LegIK stairBaselineLegs(rig,"both");CharacterLocomotion stairBaseline(stairBaselineLegs);stairBaseline.StartStairs(false);
        float minimum=1e6f,maxError=0,baselinePenetration=0,maxPelvisDownSpeed=0;int clamps=0;
        for(int frame=0;frame<fps*9;++frame){
            const float previousHeight=stairs.Current().position.y;
            stairs.Update(1.f/fps,{});maxPelvisDownSpeed=std::max(maxPelvisDownSpeed,(previousHeight-stairs.Current().position.y)*fps);stairBaseline.Update(1.f/fps,{});Check(glm::length(stairs.Current().position-stairBaseline.Current().position)<1e-6f,"stair IK changed baseline body path");const auto d=stairs.Stairs();clamps+=d.clamped?1:0;
            for(size_t side=0;side<2;++side){
                const auto& leg=stairLegs.Leg(side);const auto& world=stairs.Pose().world;const auto& reference=restStairPose;
                for(auto pair:{std::pair<int,int>{leg.Hip(),stairLegs.Pelvis()},{leg.Knee(),leg.Hip()},{leg.Foot(),leg.Knee()}}){
                    const float expected=glm::length(glm::vec3(reference.world[pair.first][3]-reference.world[pair.second][3]));
                    const float actual=glm::length(glm::vec3(world[pair.first][3]-world[pair.second][3]));
                    Check(std::abs(actual-expected)<.0001f,"stairs detached hip or stretched leg bones");
                }
                const auto hip=glm::vec3(world[leg.Hip()][3]),knee=glm::vec3(world[leg.Knee()][3]),ankle=glm::vec3(world[leg.Foot()][3]);
                const auto axis=glm::normalize(ankle-hip);const auto bend=knee-hip-axis*glm::dot(knee-hip,axis);
                Check(bend.x>-.0001f,"stair knee bent behind the target axis");
                Check(d.pivotError[side]<.001f,"forefoot missed its rotated contact target");
                Check(std::isfinite(d.kneeFlex[side]) && d.kneeFlex[side]>=0 && d.kneeFlex[side]<150,"stairs knee flex outside reference envelope");
                baselinePenetration=std::max(baselinePenetration,-stairBaseline.Stairs().clearance[side]);minimum=std::min(minimum,d.clearance[side]);maxError=std::max(maxError,d.error[side]);}
            if(frame==fps*3){restored.Restore(stairs.Snapshot());Check(Difference(restored.Pose(),stairs.Pose())<1e-5f,"stairs snapshot changed pose");const auto paused=stairs.Pose();stairs.Update(0,{});Check(Difference(paused,stairs.Pose())<1e-6f,"paused stair pose changed");}
        }
        std::cout<<"[Stair CPU] fps="<<fps<<" minimum="<<minimum<<" error="<<maxError<<" clamped="<<clamps<<" pelvis_down_speed="<<maxPelvisDownSpeed<<" body_y="<<stairs.Current().position.y<<'\n';
        Check(maxPelvisDownSpeed<.5f,"reference ascent contains an abrupt pelvis descent at toe-off");
        Check(baselinePenetration>.02f,"stair comparison did not exercise IK correction");
        Check(minimum>-.0005f && maxError<.001f && clamps==0,"stair ascent missed clearance/contact/reach limits");
        Check(stairs.Current().stairTime==StairCourse::Duration && std::abs(stairs.Stairs().contacts[0].y-stairs.WalkGround()-StairCourse::Count*StairCourse::Rise)<1e-5f && std::abs(stairs.Stairs().contacts[1].y-stairs.WalkGround()-StairCourse::Count*StairCourse::Rise)<1e-5f,"stair ascent did not finish on the top tread");
        const auto revision=stairs.Current().poseRevision;stairs.Update(1.f/fps,{});Check(stairs.Current().poseRevision==revision,"completed stairs invalidated static pose");
        for(float phase:{.08f,.65f,.86f}){
            const float target=StairCourse::Delay+(2+phase)*StairCourse::StepSeconds;
            stairs.SeekStairs(target);
            if(fps==60){const auto d=stairs.Stairs();std::cout<<"[Stair Phase] phase="<<phase<<" knee="<<d.kneeFlex[0]<<","<<d.kneeFlex[1]<<" pelvis="<<stairs.Current().position.y<<" roll="<<d.heelRoll[0]<<","<<d.heelRoll[1]<<" heel="<<d.heelClearance[0]<<","<<d.heelClearance[1]<<" pivot_error="<<d.pivotError[1]<<'\n';}
            stairBaseline.StartStairs(true);
            while(stairBaseline.Current().stairTime+1.f/fps<target)stairBaseline.Update(1.f/fps,{});
            stairBaseline.Update(target-stairBaseline.Current().stairTime,{});
            Check(Difference(stairs.Pose(),stairBaseline.Pose())<.0001f,"stair seek differs from sequential playback");
            const auto pose=stairs.Pose();stairs.SeekStairs(std::min(StairCourse::Duration,target+1.f/60));stairs.SeekStairs(target);Check(Difference(pose,stairs.Pose())<1e-6f,"forward/back frame-step accumulated error");
        }
        for(int step=0;step<StairCourse::Count;++step){
            const size_t trailing=size_t(1-step%2);
            stairs.SeekStairs(StairCourse::Delay+(step+.75f)*StairCourse::StepSeconds);
            const auto start=stairs.Stairs();
            const auto startBody=stairs.Current().position.y;
            stairs.SeekStairs(StairCourse::Delay+(step+.95f)*StairCourse::StepSeconds);
            const auto end=stairs.Stairs();const auto delta=end.forefootActual[trailing]-start.forefootActual[trailing];
            Check(glm::length(glm::vec2(delta.x,delta.z))<.0005f,"planted forefoot slid horizontally during heel rise");
            std::cout<<"[Toe Roll] step="<<step<<" heel_world_y="<<start.heelPosition[trailing].y<<" -> "<<end.heelPosition[trailing].y<<" roll="<<start.heelRoll[trailing]<<" -> "<<end.heelRoll[trailing]<<" pivot="<<end.pivotError[trailing]<<'\n';
            Check(stairs.Current().position.y>=startBody-.0001f,"pelvis sank during heel-rise transfer");
            Check(end.heelPosition[trailing].y>start.heelPosition[trailing].y+.02f,"heel did not rise around forefoot support");
        }
        for(int step=1;step<=StairCourse::Count;++step){
            const float boundary=StairCourse::Delay+step*StairCourse::StepSeconds;
            stairs.SeekStairs(boundary-.0001f);const auto before=stairs.Pose();
            stairs.SeekStairs(boundary+.0001f);
            for(size_t side=0;side<2;++side){const int foot=stairLegs.Leg(side).Foot();for(int c=0;c<4;++c)for(int r=0;r<4;++r)Check(std::abs(before.world[foot][c][r]-stairs.Pose().world[foot][c][r])<.002f,"toe-off to swing snapped ankle transform");}
        }
        const auto seekPose=stairs.Pose();const auto seekTime=stairs.Current().stairTime;
        rejected=false;try{stairs.SeekStairs(-1);}catch(const std::exception&){rejected=true;}
        Check(rejected && stairs.Current().stairTime==seekTime && Difference(seekPose,stairs.Pose())==0,"invalid stair seek mutated state");

    }
    if(argc>2){
        std::ofstream csv(argv[2]);csv<<"time,left_x,left_y,left_z,right_x,right_y,right_z\n";
        LegIK analysisLegs(rig,"both");
        const auto base=rig.Sample(idle,0);glm::vec3 local[2];
        for(size_t side=0;side<2;++side)local[side]=glm::vec3(glm::inverse(base.world[analysisLegs.Leg(side).Foot()])*glm::vec4(analysisLegs.Leg(side).ContactPosition(),1));
        for(int n=0;n<=120;++n){float t=duration*n/120;const auto pose=rig.Sample(walk,t,false);csv<<t;
            for(size_t side=0;side<2;++side){const auto p=glm::vec3(pose.world[analysisLegs.Leg(side).Foot()]*glm::vec4(local[side],1));csv<<','<<p.x<<','<<p.y<<','<<p.z;}csv<<'\n';}
    }
    VerifyStops(rig);VerifyStarts(rig);VerifyGroundedTurns(rig);VerifyAuthoredFidelity(rig);
    std::cout<<"Authored walk blending, distance phase, turn, stop, snapshot and frame-rate checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
