#include "CharacterLocomotion.h"
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <cmath>
#include <limits>
void Check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
float Difference(const RigPose& a,const RigPose& b){float d=0;for(size_t i=0;i<a.world.size();++i)for(int c=0;c<4;++c)for(int r=0;r<4;++r)d=std::max(d,std::abs(a.world[i][c][r]-b.world[i][c][r]));return d;}
int main(int argc,char** argv){try{
    Check(argc>=2,"asset required");const auto rig=AnimationRig::Load(argv[1]);
    size_t walk=0,idle=0;for(size_t i=0;i<rig.clips.size();++i){if(rig.clips[i].name=="walking")walk=i;if(rig.clips[i].name=="Idle")idle=i;}
    Check(rig.clips[walk].name=="walking","missing walking");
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
        Check(std::abs(control.Current().distance-.613958f)<.01f,"frame rate changed travel distance");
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
            if(d.weight[side]>.999f && !d.clamped[side]){++fullLocks[side];maxSourceError=std::max(maxSourceError,d.sourceError[side]);maxLockedError=std::max(maxLockedError,d.error[side]);Check(d.error[side]<.0005f,"reachable planted vertex missed anchor");}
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
    route.StartRoute(true);baseline.StartRoute(false);
    bool releaseSnapshotChecked=false;
    int routeFull=0,routeClamps=0;float routeError=0,weightDelta=0,footStep=0,kneeStep=0,kneeRotation=0,baselineStep=0;
    for(int frame=0;frame<780;++frame){
        const auto previous=route.Current();
        std::array<glm::vec3,2> previousFoot,previousKnee,baselinePreviousFoot;std::array<glm::quat,2> previousRotation;
        auto rotationOf=[](glm::mat4 m){for(int c=0;c<3;++c)m[c]/=glm::length(glm::vec3(m[c]));return glm::normalize(glm::quat_cast(glm::mat3(m)));};
        for(size_t side=0;side<2;++side){const auto& leg=routeLegs.Leg(side);previousFoot[side]=glm::vec3(route.Pose().world[leg.Foot()][3]);previousKnee[side]=glm::vec3(route.Pose().world[leg.Knee()][3]);previousRotation[side]=rotationOf(route.Pose().world[leg.Knee()]);baselinePreviousFoot[side]=glm::vec3(baseline.Pose().world[baselineLegs.Leg(side).Foot()][3]);}
        route.Update(1.f/60,{});baseline.Update(1.f/60,{1,0,0});
        const auto& now=route.Current();const auto d=route.FootLockDiagnostics();
        if(now.turnReleases!=previous.turnReleases)std::cout<<"Turn release time="<<now.routeTime<<" frame="<<frame<<'\n';
        Check(glm::length(now.position-baseline.Current().position)<1e-5f && std::abs(now.yaw-baseline.Current().yaw)<1e-5f,"IK changed replay movement path");
        Check(std::abs(now.position.x)<1.9f && std::abs(now.position.z)<1.9f,"route hit movement boundary");
        for(size_t side=0;side<2;++side){
            const auto& leg=routeLegs.Leg(side);
            baselineStep=std::max(baselineStep,glm::length(glm::vec3(baseline.Pose().world[baselineLegs.Leg(side).Foot()][3])-baselinePreviousFoot[side]));
            footStep=std::max(footStep,glm::length(glm::vec3(route.Pose().world[leg.Foot()][3])-previousFoot[side]));
            kneeStep=std::max(kneeStep,glm::length(glm::vec3(route.Pose().world[leg.Knee()][3])-previousKnee[side]));
            kneeRotation=std::max(kneeRotation,glm::degrees(2*std::acos(glm::clamp(std::abs(glm::dot(previousRotation[side],rotationOf(route.Pose().world[leg.Knee()]))),0.f,1.f))));
            const auto& lock=now.locks[side];weightDelta=std::max(weightDelta,std::abs(lock.weight-previous.locks[side].weight));
            if(lock.support && previous.locks[side].support)Check(lock.anchor==previous.locks[side].anchor,"turn recaptured support anchor");
            if(lock.blocked && lock.weight>previous.locks[side].weight+1e-5f)throw std::runtime_error("blocked lock increased influence");
            routeClamps+=d.clamped[side]?1:0;
            if(d.weight[side]>.999f && !d.clamped[side]){++routeFull;routeError=std::max(routeError,d.error[side]);Check(d.error[side]<.0005f,"turning reachable anchor drifted");}
            Check(std::isfinite(d.error[side]),"turning IK became nonfinite");
        }
        if(!releaseSnapshotChecked && ((now.locks[0].blocked && now.locks[0].weight>0) || (now.locks[1].blocked && now.locks[1].weight>0))){const auto state=route.Snapshot();restored.Restore(state);Check(Difference(restored.Pose(),route.Pose())<1e-5f && restored.Current().routeTime==state.routeTime,"rebuild lost replay or turning release state");releaseSnapshotChecked=true;}
    }
    Check(releaseSnapshotChecked && route.Current().turnReleases>0 && route.Current().stopReleases>0 && routeFull>20,"route did not exercise turning/stopping locks");
    Check(footStep<baselineStep+.04f,"locking introduced a large additional ankle step");
    Check(footStep<.12f && kneeStep<.18f && kneeRotation<45.f,"route contains a large foot/knee discontinuity");
    Check(weightDelta<.15f,"IK influence jumped during route");
    Check(route.Current().routeTime==CharacterLocomotion::RouteDuration && route.Current().speed==0 && route.Current().walkBlend==0 && route.Current().locks[0].weight==0 && route.Current().locks[1].weight==0 && route.Current().lockPelvisY==0,"route did not settle completely");
    const auto routeRevision=route.Current().poseRevision;route.Update(1.f/60,{});Check(route.Current().poseRevision==routeRevision,"finished route invalidated static history");
    std::cout<<"Route full="<<routeFull<<" error="<<routeError<<" clamped="<<routeClamps<<" turn_release="<<route.Current().turnReleases<<" stop_release="<<route.Current().stopReleases<<" weight_delta="<<weightDelta<<" foot_step="<<footStep<<" knee_step="<<kneeStep<<" knee_rotation="<<kneeRotation<<" baseline_step="<<baselineStep<<'\n';
    LegIK rejectedLegs(rig,"both");CharacterLocomotion rejectedRestore(rejectedLegs);const auto beforeRejected=rejectedRestore.Pose();
    auto invalidState=route.Snapshot();invalidState.locks[0].weight=std::numeric_limits<float>::quiet_NaN();
    rejected=false;try{rejectedRestore.Restore(invalidState);}catch(const std::exception&){rejected=true;}
    Check(rejected && !rejectedRestore.Current().authored && Difference(beforeRejected,rejectedRestore.Pose())==0,"rejected snapshot mutated gait mode or pose");
    const auto routeEnd=route.Current().position;
    for(int fps:{30,120}){
        route.StartRoute(true);int lockedSamples=0;
        for(int frame=0;frame<fps*13;++frame){route.Update(1.f/fps,{});const auto d=route.FootLockDiagnostics();for(size_t side=0;side<2;++side)if(d.weight[side]>.999f && !d.clamped[side]){++lockedSamples;Check(d.error[side]<.0005f,"frame rate changed reachable lock precision");}}
        Check(glm::length(route.Current().position-routeEnd)<.002f && lockedSamples>10 && route.Current().walkBlend==0,"frame rate changed replay path or stopping");
    }
    if(argc>2){
        std::ofstream csv(argv[2]);csv<<"time,left_x,left_y,left_z,right_x,right_y,right_z\n";
        LegIK analysisLegs(rig,"both");
        const auto base=rig.Sample(idle,0);glm::vec3 local[2];
        for(size_t side=0;side<2;++side)local[side]=glm::vec3(glm::inverse(base.world[analysisLegs.Leg(side).Foot()])*glm::vec4(analysisLegs.Leg(side).ContactPosition(),1));
        for(int n=0;n<=120;++n){float t=duration*n/120;const auto pose=rig.Sample(walk,t,false);csv<<t;
            for(size_t side=0;side<2;++side){const auto p=glm::vec3(pose.world[analysisLegs.Leg(side).Foot()]*glm::vec4(local[side],1));csv<<','<<p.x<<','<<p.y<<','<<p.z;}csv<<'\n';}
    }
    std::cout<<"Authored walk blending, distance phase, turn, stop, snapshot and frame-rate checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
