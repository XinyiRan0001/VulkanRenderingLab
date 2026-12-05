#include "CharacterLocomotion.h"
#include "StairCourse.h"
#include "SkinningMath.h"
#include <iostream>
#include <stdexcept>
#include <limits>
#include <fstream>
void Check(bool value,const char* message);
float FullShoeClearance(const AnimationRig& rig,const RigPose& pose,float ground,bool dual=false,float* platformOutside=nullptr){
    float clearance=1e9f;
    for(const auto& primitive:rig.primitives)if(rig.nodes[primitive.node].name=="shoes"){
      std::vector<glm::vec3> points;points.reserve(primitive.vertices.size());
      for(size_t i=0;i<primitive.vertices.size();++i){
        const auto& v=primitive.vertices[i];auto position=v.position;
        for(size_t m=0;m<primitive.morphs.size();++m)if(m<pose.morphWeights[primitive.node].size() && !primitive.morphs[m].positions.empty())position+=primitive.morphs[m].positions[i]*pose.morphWeights[primitive.node][m];
        glm::mat4 transform(0);std::array<SkinningMath::DualQuaternion,4> bones;for(int k=0;k<4;++k){const auto matrix=pose.world[primitive.node]*pose.palettes[primitive.node][v.joints[k]];transform+=matrix*v.weights[k];if(dual)bones[k]=SkinningMath::FromRigid(matrix);}
        SkinningMath::DualQuaternion blend;const auto p=dual && SkinningMath::Blend(bones,v.weights,blend)?SkinningMath::Transform(blend,position):glm::vec3(transform*glm::vec4(position,1));clearance=std::min(clearance,p.y-ground-StairCourse::Height(p.x,p.z));
        points.push_back(p);
        if(platformOutside)*platformOutside=std::max(*platformOutside,std::max({StairCourse::TopStart-p.x,p.x-StairCourse::TopEnd,std::abs(p.z)-StairCourse::HalfWidth}));
      }
      for(size_t triangle=0;triangle<primitive.indices.size();triangle+=3)for(int level=1;level<=StairCourse::Count;++level){
        std::vector<glm::vec3> polygon{points[primitive.indices[triangle]],points[primitive.indices[triangle+1]],points[primitive.indices[triangle+2]]};
        const float left=StairCourse::Start+(level-1)*StairCourse::Run+.00001f,right=(level==StairCourse::Count?StairCourse::TopEnd:StairCourse::Start+level*StairCourse::Run)-.00001f;
        if(std::max({polygon[0].x,polygon[1].x,polygon[2].x})<left || std::min({polygon[0].x,polygon[1].x,polygon[2].x})>right || std::min({polygon[0].y,polygon[1].y,polygon[2].y})>=ground+level*StairCourse::Rise)continue;
        auto clip=[&](int axis,float boundary,bool greater){std::vector<glm::vec3> result;if(polygon.empty())return;auto previous=polygon.back();float old=greater?previous[axis]-boundary:boundary-previous[axis];for(auto current:polygon){const float value=greater?current[axis]-boundary:boundary-current[axis];if((value>=0)!=(old>=0))result.push_back(glm::mix(previous,current,old/(old-value)));if(value>=0)result.push_back(current);previous=current;old=value;}polygon=std::move(result);};
        clip(0,left,true);clip(0,right,false);clip(2,-StairCourse::HalfWidth,true);clip(2,StairCourse::HalfWidth,false);
        for(const auto p:polygon)clearance=std::min(clearance,p.y-ground-level*StairCourse::Rise);
      }
    }
    return clearance;
}
void ProbeDescent(const AnimationRig& rig,const char* path=nullptr,bool dual=false){
    LegIK legs(rig,"both"),restoredLegs(rig,"both");CharacterLocomotion c(legs),restored(restoredLegs);c.SetContactSkinning(dual);restored.SetContactSkinning(dual);c.StartManualStairs();
    auto node=[&](const char* name){for(size_t n=0;n<rig.nodes.size();++n)if(rig.nodes[n].name==name)return int(n);throw std::runtime_error("Missing anatomical side reference");};
    const auto& initial=c.Pose().world;
    {std::array<float,2> lo{{1e9f,1e9f}},hi{{-1e9f,-1e9f}};
     const auto& pose=c.Pose();for(const auto& primitive:rig.primitives)if(rig.nodes[primitive.node].name=="shoes")for(const auto& v:primitive.vertices){glm::mat4 transform(0);for(int k=0;k<4;++k)transform+=(pose.world[primitive.node]*pose.palettes[primitive.node][v.joints[k]])*v.weights[k];const auto p=glm::vec3(transform*glm::vec4(v.position,1));const int side=p.z<0?0:1;lo[side]=std::min(lo[side],p.x);hi[side]=std::max(hi[side],p.x);}
     std::cout<<"Complete shoe lengths "<<hi[0]-lo[0]<<" / "<<hi[1]-lo[1]<<" course run "<<StairCourse::Run<<'\n';}
    Check(glm::dot(glm::vec3(initial[node("UpperArm.L")][3]-initial[node("UpperArm.R")][3]),glm::vec3(initial[node("UpperLeg.L")][3]-initial[node("UpperLeg.R")][3]))>0,"shoulder and hip side labels disagree");
    for(int i=0;i<360;++i)c.Update(1.f/60,{1,0,0});for(int i=0;i<300;++i)c.Update(1.f/60,{0,0,-1});
    std::ofstream out;if(path){out.open(path);Check(bool(out),"cannot open descent probe");out<<"frame,side,active,kind,phase,left_level,right_level,left_gap,right_gap,left_coverage,right_coverage,leg_lead,arm_lead,body_y,left_y,right_y\n";}
    int samples=0,opposite=0,landings=0;float gap=0,coverage=1,hover=0,fullShoe=1;bool saved=false;
    for(int i=0;i<400;++i){c.Update(1.f/60,{1,0,0});const auto& s=c.Current().stairControl;const auto& d=c.Stairs();
        const float t=s.active?s.elapsed/s.stepDuration:1;
        fullShoe=std::min(fullShoe,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual));
        if(out.is_open())out<<i<<','<<s.side<<','<<s.active<<','<<s.kind<<','<<t<<','<<s.levels[0]<<','<<s.levels[1]<<','<<d.supportGap[0]<<','<<d.supportGap[1]<<','<<d.supportCoverage[0]<<','<<d.supportCoverage[1]<<','<<d.legLead<<','<<d.oppositeArmLead<<','<<c.Current().position.y<<','<<c.AuthoredShoeHeights()[0]<<','<<c.AuthoredShoeHeights()[1]<<'\n';
        for(int side=0;side<2;++side)if(!s.active || side!=s.side || (s.descentDrops && t>=.8f)){gap=std::max(gap,d.supportGap[side]);coverage=std::min(coverage,d.supportCoverage[side]);}
        if(s.active && s.descentDrops){hover=std::max(hover,c.AuthoredShoeHeights()[s.side]-s.start.y);if(t>=.8f)++landings;}
        if(s.active && s.kind==0 && std::abs(d.legLead)>.15f){++samples;if(d.legLead*d.oppositeArmLead>0)++opposite;}
        if(!saved && s.active && s.descentDrops && t>.3f){restored.Restore(c.Snapshot());saved=true;}
        else if(saved)restored.Update(1.f/60,{1,0,0});
        if(saved){const auto& a=c.Pose().world;const auto& b=restored.Pose().world;for(size_t n=0;n<a.size();++n)for(int column=0;column<4;++column)for(int row=0;row<4;++row)Check(std::abs(a[n][column][row]-b[n][column][row])<.0002f,"descent snapshot lost contacts or arm phase");}
    }
    std::cout<<"Descent dual="<<dual<<" planted gap="<<gap<<" coverage="<<coverage<<" opposite arms="<<opposite<<'/'<<samples<<" hover="<<hover<<" landed samples="<<landings<<" complete shoe clearance="<<fullShoe<<'\n';
    Check(fullShoe>-.0002f,"complete shoe mesh penetrated stair geometry");Check(gap<.005f && coverage>=.18f,"descent did not plant shoes on selected treads");Check(landings>12 && hover<.035f,"descent hovered too high or landed too late");Check(samples>100 && opposite>=samples*.98f,"descent arms moved with same-side leg");
}
void Check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
float Difference(const RigPose& a,const RigPose& b){float d=0;for(size_t n=0;n<a.world.size();++n)for(int c=0;c<4;++c)for(int r=0;r<4;++r)d=std::max(d,std::abs(a.world[n][c][r]-b.world[n][c][r]));return d;}
void AuditInterruptions(const AnimationRig& rig,const char* report=nullptr){
    LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(false);c.StartManualStairs();
    struct Case{std::string name;CharacterLocomotion::State state;};std::vector<Case> cases;
    for(int i=0;i<360;++i)c.Update(1.f/60,{1,0,0});
    bool turnSaved[2]={};
    for(int i=0;i<300;++i){c.Update(1.f/60,{0,0,-1});const auto& s=c.Current().stairControl;if(s.active && s.kind==2 && !turnSaved[s.side] && s.elapsed/s.stepDuration>.4f){cases.push_back({"turn-"+std::to_string(s.side),c.Snapshot()});turnSaved[s.side]=true;}}
    bool saved[2][3]={};const float phases[3]={.15f,.45f,.82f};
    for(int i=0;i<330;++i){c.Update(1.f/60,{1,0,0});const auto& s=c.Current().stairControl;if(s.active && s.descentDrops)for(int phase=0;phase<3;++phase)if(!saved[s.side][phase] && s.elapsed/s.stepDuration>=phases[phase]){cases.push_back({"down-"+std::to_string(s.side)+"-"+std::to_string(phase),c.Snapshot()});saved[s.side][phase]=true;}}
    Check(cases.size()==8,"acceptance did not cover both feet and all interruption phases");
    std::ofstream out;if(report){out.open(report);Check(bool(out),"cannot write stair acceptance report");out<<"case,action,min_triangle_clearance,max_foot_frame_delta,max_body_frame_delta,final_left,final_right,final_sector\n";}
    for(const auto& test:cases)for(bool reverse:{false,true}){
        c.Restore(test.state);auto previous=c.Pose();auto root=c.Current().position;float minClearance=1,maxFoot=0,maxRoot=0;
        for(int frame=0;frame<180;++frame){
            const auto input=reverse && frame<30?(test.name.rfind("turn",0)==0?glm::vec3(0,0,1):glm::vec3(-1,0,0)):glm::vec3(0);
            c.Update(1.f/60,input);minClearance=std::min(minClearance,FullShoeClearance(rig,c.Pose(),c.WalkGround()));
            for(size_t side=0;side<2;++side){const int foot=legs.Leg(side).Foot();maxFoot=std::max(maxFoot,glm::length(glm::vec3(c.Pose().world[foot][3]-previous.world[foot][3])));}
            maxRoot=std::max(maxRoot,glm::length(c.Current().position-root));previous=c.Pose();root=c.Current().position;
        }
        const auto& final=c.Current().stairControl;
        std::cout<<"Acceptance "<<test.name<<" reverse="<<reverse<<" clearance="<<minClearance<<" foot_delta="<<maxFoot<<" root_delta="<<maxRoot<<" levels="<<final.levels[0]<<","<<final.levels[1]<<'\n';
        if(out.is_open())out<<test.name<<','<<(reverse?"reverse":"release")<<','<<minClearance<<','<<maxFoot<<','<<maxRoot<<','<<final.levels[0]<<','<<final.levels[1]<<','<<final.sector<<'\n';
        Check(minClearance>-.0002f,"interrupted stair motion penetrated shoe triangles");Check(maxFoot<.18f && maxRoot<.10f,"interrupted stair motion teleported the foot or body");
        Check(!final.active && !final.turnPair && final.levels[0]==final.levels[1],"interrupted stair motion did not reach stable support");
        const auto settled=c.Pose();c.Update(.1f,{});Check(Difference(settled,c.Pose())<.003f,"settled stair pose drifted after interruption");
    }
}
void AuditContinuous(const AnimationRig& rig){
    using Travel=CharacterLocomotion::State::StairTravel;
    for(int sample=0;sample<4;++sample){const int fps=sample==0?30:sample==2?120:60;const bool dual=sample==3;
        std::cout<<"Continuous route start fps="<<fps<<" dual="<<dual<<std::endl;
        LegIK legs(rig,"both"),otherLegs(rig,"both");CharacterLocomotion c(legs),other(otherLegs);c.SetContactSkinning(dual);other.SetContactSkinning(dual);c.StartContinuousStairs();
        std::array<bool,7> seen{};float clearance=1,maxFoot=0,maxBody=0;auto previous=c.Pose();auto body=c.Current().position;
        int stage=0;bool restored=false;int groundFrames=0;
        std::vector<std::pair<CharacterLocomotion::State,glm::vec3>> interruptions;std::array<bool,6> saved{};
        for(int frame=0;frame<fps*45;++frame){
            const auto& state=c.Current();const auto& s=state.stairControl;
            if(stage==0 && state.stairs && s.levels[0]==StairCourse::Count && s.levels[1]==StairCourse::Count && !s.active)stage=1;
            if(stage==1 && std::abs(s.sector)==4 && !s.active && !s.turnPair)stage=2;
            const auto input=stage==0?glm::vec3(1,0,0):glm::vec3(-1,0,0);
            c.Update(1.f/fps,input);seen[c.Current().stairTravel.stage]=true;
            if(fps==60 && !dual){const auto& t=c.Current().stairTravel;const auto& control=c.Current().stairControl;
                const int checkpoint=t.stage==Travel::Approach?0:t.stage==Travel::Entry?1:t.stage==Travel::Exit?4:t.stage==Travel::Steps && control.active && control.kind==3?(stage==0?2:3):t.stage==Travel::Ground && t.exits && c.Current().start.stage==CharacterLocomotion::State::StartPlan::Step?5:-1;
                if(checkpoint>=0 && !saved[checkpoint]){interruptions.push_back({c.Snapshot(),input});saved[checkpoint]=true;}
            }
            const float currentClearance=FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual);
            clearance=std::min(clearance,currentClearance);
            for(size_t side=0;side<2;++side)maxFoot=std::max(maxFoot,glm::length(glm::vec3(c.Pose().world[legs.Leg(side).Foot()][3]-previous.world[legs.Leg(side).Foot()][3])));
            maxBody=std::max(maxBody,glm::length(c.Current().position-body));previous=c.Pose();body=c.Current().position;
            if(c.Current().stairTravel.stage==Travel::Entry && !restored){other.Restore(c.Snapshot());Check(Difference(c.Pose(),other.Pose())<.0002f,"entry restore changed pose");restored=true;}
            else if(restored){other.Update(1.f/fps,input);Check(Difference(c.Pose(),other.Pose())<.0002f,"continuous stair snapshot diverged");}
            if(stage==2 && c.Current().stairTravel.exits && c.Current().stairTravel.stage==Travel::Ground && ++groundFrames>fps*2)break;
        }
        std::cout<<"Continuous fps="<<fps<<" dual="<<dual<<" clearance="<<clearance<<" max_foot="<<maxFoot<<" max_body="<<maxBody<<" position="<<c.Current().position.x<<" entries="<<c.Current().stairTravel.entries<<" exits="<<c.Current().stairTravel.exits<<'\n';
        for(bool value:seen)Check(value,"continuous route missed a transfer stage");
        Check(c.Current().stairTravel.entries==1 && c.Current().stairTravel.exits==1 && groundFrames>fps*2,"continuous route did not resume walking after descent");
        Check(clearance>-.0002f,"continuous route shoe triangles penetrated stairs");
        Check(maxFoot<9.f/fps && maxBody<3.f/fps,"continuous route snapped feet or body");
        c.Update(0,{});const auto frozen=c.Pose();c.Update(0,{});Check(Difference(frozen,c.Pose())<1e-6f,"zero time changed continuous route");
        for(int i=0;i<fps*3;++i)c.Update(1.f/fps,{});
        Check(c.Current().speed<.001f && c.Current().stop.stage==CharacterLocomotion::State::StopPlan::Standing,"ground exit failed to stop");
        if(fps==60 && !dual){
            Check(interruptions.size()==6,"continuous interruption checkpoints missing");
            for(const auto& checkpoint:interruptions)for(bool reverse:{false,true}){
                std::cout<<"Transfer interruption stage="<<checkpoint.first.stairTravel.stage<<" reverse="<<reverse<<std::endl;
                c.Restore(checkpoint.first);other.Restore(checkpoint.first);Check(Difference(c.Pose(),other.Pose())<.0002f,"transfer snapshot restore diverged");
                float minimum=1;for(int frame=0;frame<360;++frame){const auto command=reverse && frame<30?-checkpoint.second:glm::vec3(0);c.Update(1.f/60,command);minimum=std::min(minimum,FullShoeClearance(rig,c.Pose(),c.WalkGround()));}
                const auto& result=c.Current();Check(minimum>-.0002f,"interrupted continuous transfer penetrated shoe mesh");
                Check(!result.stairControl.active && result.stairTravel.stage!=Travel::Entry && result.stairTravel.stage!=Travel::Exit && result.speed<.001f,"interrupted transfer failed to settle");
                const auto stopped=c.Pose();for(int frame=0;frame<30;++frame)c.Update(1.f/60,{});Check(Difference(stopped,c.Pose())<.003f,"interrupted continuous transfer drifted after settling");
            }
            auto invalid=c.Snapshot();invalid.stairTravel.elapsed=std::numeric_limits<float>::quiet_NaN();bool rejected=false;try{c.Restore(invalid);}catch(const std::runtime_error&){rejected=true;}Check(rejected,"invalid transfer snapshot accepted");
            std::cout<<"Continuous interruption cases: 12 passed\n";
            c.Reset();Check(c.Current().stairTravel.enabled && c.Current().stairTravel.stage==Travel::Ground && std::abs(c.Current().position.x+1.8f)<1e-5f,"reset lost continuous course mode");
            c.StartManualStairs();Check(!c.Current().stairTravel.enabled && c.Current().manualStairs,"isolated stairs retained automatic travel");
        }
    }
}
void AuditFreeNavigation(const AnimationRig& rig){
    using Travel=CharacterLocomotion::State::StairTravel;
    struct Scenario {const char* name;glm::vec3 position,direction;float yaw;bool blocked;};
    const Scenario scenarios[]={
        {"left bypass",{-1.8f,0,2.7f},{1,0,0},0,false},
        {"right bypass",{-1.8f,0,-2.7f},{1,0,0},0,false},
        {"left wall",{1.8f,0,3.2f},{0,0,-1},1.5707963f,true},
        {"right wall",{1.8f,0,-3.2f},{0,0,1},-1.5707963f,true},
        {"back wall",{StairCourse::TopEnd+2.f,0,0},{-1,0,0},3.1415927f,true},
        {"off-center entrance",{-1.8f,0,.95f},{1,0,0},0,true},
        {"diagonal corner",{-1.8f,0,2.7f},{1,0,-1},.7853982f,true}
    };
    for(bool dual:{false,true})for(const auto& scenario:scenarios){
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(dual);c.StartContinuousStairs();
        auto initial=c.Snapshot();initial.position=scenario.position;initial.yaw=scenario.yaw;c.Restore(initial);
        float clearance=1;bool blocked=false;
        for(int frame=0;frame<360;++frame){c.Update(1.f/60,scenario.direction);blocked|=c.Current().stairTravel.blocked;clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual));}
        std::cout<<"Free navigation "<<scenario.name<<" dual="<<dual<<" clearance="<<clearance<<" position="<<c.Current().position.x<<","<<c.Current().position.z<<" blocked="<<blocked<<'\n';
        Check(c.Current().stairTravel.entries==0 && c.Current().stairTravel.stage==Travel::Ground,"ground bypass or wall approach entered stairs");
        Check(clearance>-.0002f,"free navigation penetrated the stair mesh");
        if(scenario.blocked){Check(blocked && c.Current().speed<.001f,"stair wall did not stop ground travel");
            const auto wallPosition=c.Current().position;
            for(int frame=0;frame<240;++frame){c.Update(1.f/60,-scenario.direction);clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual));}
            Check(glm::dot(c.Current().position-wallPosition,glm::normalize(-scenario.direction))>.3f,"blocked ground character could not walk away");
            Check(clearance>-.0002f,"walking away from stair wall penetrated shoe mesh");
        }else Check(c.Current().position.x>3.f && std::abs(c.Current().position.z-scenario.position.z)<.05f,"bypass failed to move freely along staircase");
    }
    for(float offset:{-.35f,.35f}){
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(false);c.StartContinuousStairs();auto spawn=c.Snapshot();spawn.position.z=offset;c.Restore(spawn);
        bool entered=false;float clearance=1;
        for(int frame=0;frame<600;++frame){c.Update(1.f/60,{1,0,0});clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround()));
            if(c.Current().stairControl.levels[0]>=1 && c.Current().stairControl.levels[1]>=1){entered=true;break;}}
        Check(entered && c.Current().stairTravel.entries==1,"valid offset approach did not enter stairs");
        Check(std::abs(c.Current().position.z-offset)<.08f,"entry pulled lateral position to the route center");
        Check(clearance>-.0002f,"offset stair entry penetrated shoe triangles");
    }
    std::cout<<"Free navigation: 14 obstacle/bypass routes and 2 offset entries passed\n";
}
void AuditPlatform(const AnimationRig& rig){
    using Travel=CharacterLocomotion::State::StairTravel;
    for(bool dual:{false,true}){
        LegIK legs(rig,"both"),copyLegs(rig,"both");CharacterLocomotion c(legs),copy(copyLegs);c.SetContactSkinning(dual);copy.SetContactSkinning(dual);c.StartContinuousStairs();
        float clearance=1,outside=0;bool reached=false;
        std::vector<std::pair<CharacterLocomotion::State,glm::vec3>> interruptions;bool savedTop=false,savedApproach=false,savedEntry=false;
        for(int frame=0;frame<900;++frame){c.Update(1.f/60,{1,0,0});clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual));
            if(!savedTop && c.Current().stairTravel.stage==Travel::Exit && c.Current().stairTravel.platform && c.Current().stairTravel.elapsed>.1f){interruptions.push_back({c.Snapshot(),{1,0,0}});savedTop=true;}
            if(c.Current().stairTravel.stage==Travel::Platform){reached=true;break;}}
        Check(reached,"ascent did not transfer to platform walking");Check(c.Current().stairTravel.platformVisits==1,"platform transfer counter incorrect");
        Check(std::abs(c.Current().groundOffset-StairCourse::PlatformHeight)<1e-6f,"platform contact plane is not at tread height");
        auto home=c.Snapshot();home.position={(StairCourse::TopStart+StairCourse::TopEnd)*.5f,StairCourse::PlatformHeight,0};home.yaw=0;home.speed=0;home.walkBlend=0;home.stop={};home.start={};home.locks={};home.lockPelvisY=0;c.Restore(home);home=c.Snapshot();
        for(auto direction:{glm::vec3(1,0,0),glm::vec3(0,0,1),glm::vec3(0,0,-1),glm::vec3(-1,0,1)}){
            c.Restore(home);bool blocked=false;float edgeOutside=0;auto previous=c.Pose();float jump=0;
            for(int frame=0;frame<240;++frame){c.Update(1.f/60,direction);blocked|=c.Current().stairTravel.blocked;clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual,&edgeOutside));
                for(size_t side=0;side<2;++side)jump=std::max(jump,glm::length(glm::vec3(c.Pose().world[legs.Leg(side).Foot()][3]-previous.world[legs.Leg(side).Foot()][3])));previous=c.Pose();}
            std::cout<<"Platform edge dual="<<dual<<" direction="<<direction.x<<","<<direction.z<<" outside="<<edgeOutside<<" clearance="<<clearance<<" foot_delta="<<jump<<std::endl;
            Check(blocked && c.Current().stairTravel.platform,"platform edge did not block free travel");Check(edgeOutside<.0002f && clearance>-.0002f,"platform walking crossed a shoe edge or surface");Check(jump<.18f,"platform edge correction teleported a foot");
            for(int frame=0;frame<120;++frame)c.Update(1.f/60,{});const auto stopped=c.Pose();copy.Restore(c.Snapshot());Check(Difference(stopped,copy.Pose())<.0002f,"platform snapshot changed contact pose");
            c.Update(0,{1,0,0});Check(Difference(stopped,c.Pose())<1e-6f,"paused platform walk advanced");
        }
        c.Restore(home);
        // Turn and approach the descending corridor using world-space input.
        bool descended=false;for(int frame=0;frame<1200;++frame){c.Update(1.f/60,{-1,0,0});clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual));
            const auto& t=c.Current().stairTravel;
            if(!savedApproach && t.stage==Travel::DescentApproach){interruptions.push_back({c.Snapshot(),{-1,0,0}});savedApproach=true;}
            if(!savedEntry && t.stage==Travel::Entry && c.Current().stairControl.levels[0]==StairCourse::Count && t.elapsed>.1f){interruptions.push_back({c.Snapshot(),{-1,0,0}});savedEntry=true;}
            if(c.Current().stairTravel.stage==Travel::Ground && c.Current().stairTravel.exits){descended=true;break;}}
        std::cout<<"Platform descent dual="<<dual<<" clearance="<<clearance<<" descents="<<c.Current().stairTravel.descents<<" exits="<<c.Current().stairTravel.exits<<std::endl;
        Check(descended && c.Current().stairTravel.descents==1 && c.Current().groundOffset==0,"platform did not reconnect to descent and ground walking");Check(clearance>-.0002f,"platform descent penetrated shoes");
        Check(interruptions.size()==3,"platform interruption snapshots missing");
        for(const auto& checkpoint:interruptions)for(bool reverse:{false,true}){
            c.Restore(checkpoint.first);copy.Restore(checkpoint.first);Check(Difference(c.Pose(),copy.Pose())<.0002f,"platform transfer snapshot changed pose");
            float minimum=1,maxOutside=0;for(int frame=0;frame<240;++frame){c.Update(1.f/60,reverse && frame<30?-checkpoint.second:glm::vec3(0));minimum=std::min(minimum,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual,c.Current().stairTravel.platform?&maxOutside:nullptr));}
            std::cout<<"Platform interruption dual="<<dual<<" stage="<<checkpoint.first.stairTravel.stage<<" reverse="<<reverse<<" clearance="<<minimum<<" outside="<<maxOutside<<std::endl;
            Check(minimum>-.0002f && maxOutside<.0002f,"platform interruption crossed shoe geometry");
            Check(c.Current().stairTravel.stage==Travel::Platform && c.Current().speed<.001f,"canceled platform transfer did not settle on platform");
        }
        c.Reset();Check(!c.Current().stairTravel.platform && c.Current().groundOffset==0,"reset retained platform support height");
    }
}
void AuditHandling(const AnimationRig& rig,bool baseline=false,const char* reportPath=nullptr){
    int failures=0;auto require=[&](bool value,const char* text){if(!value){++failures;std::cout<<"Handling FAIL: "<<text<<std::endl;}};
    std::ofstream report;if(reportPath){report.open(reportPath);Check(report.is_open(),"cannot write handling report");report<<"case,overshoot,heading_seconds,stop_distance,entry_seconds,clearance,stationary_foot_travel,restarts,departure\n";}
    auto spawn=[&](CharacterLocomotion& c,glm::vec3 position,float yaw){c.StartContinuousStairs();auto s=c.Snapshot();s.position=position;s.yaw=yaw;c.Restore(s);};
    for(int angle:{90,180}){
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(false);spawn(c,{-4,0,-4},0);
        for(int frame=0;frame<90;++frame)c.Update(1.f/60,{1,0,0});const auto origin=c.Current().position;
        const auto direction=angle==90?glm::vec3(0,0,1):glm::vec3(-1,0,0);float overshoot=0,heading=-1,clearance=1;
        for(int frame=0;frame<210;++frame){c.Update(1.f/60,direction);overshoot=std::max(overshoot,c.Current().position.x-origin.x);clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround()));
            if(heading<0 && glm::dot(glm::vec3(std::cos(c.Current().yaw),0,-std::sin(c.Current().yaw)),direction)>.966f)heading=(frame+1)/60.f;}
        const auto released=c.Current().position;for(int frame=0;frame<150;++frame)c.Update(1.f/60,{});const float stop=glm::length(c.Current().position-released);
        std::cout<<"Handling turn="<<angle<<" overshoot="<<overshoot<<" heading_seconds="<<heading<<" stop_distance="<<stop<<std::endl;
        if(report.is_open())report<<"turn-"<<angle<<','<<overshoot<<','<<heading<<','<<stop<<",0,"<<clearance<<",0,0,0\n";
        require(overshoot<(angle==90?.9f:.6f),"sharp turn kept traveling in the old direction");require(stop<.5f && c.Current().speed<.001f,"released movement did not settle promptly");require(clearance>-.0002f,"turning penetrated shoes");
        require(heading>0 && heading<(angle==90?1.1f:1.8f),"heading response remained too slow");
    }
    for(float degrees:{10.f,22.5f,-22.5f}){
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(false);const float a=degrees*3.14159265f/180;spawn(c,{-1.45f,0,degrees>0?-.3f:.3f},-a);
        float entry=-1,clearance=1;for(int frame=0;frame<300;++frame){c.Update(1.f/60,{std::cos(a),0,std::sin(a)});clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround()));if(c.Current().stairTravel.entries){entry=(frame+1)/60.f;break;}}
        std::cout<<"Handling entry_angle="<<degrees<<" entry_seconds="<<entry<<" clearance="<<clearance<<std::endl;if(report.is_open())report<<"entry-"<<degrees<<",0,0,0,"<<entry<<','<<clearance<<",0,0,0\n";
        require(entry>0 && entry<3.f,"camera-relative keyboard direction could not enter");require(clearance>-.0002f,"angled entrance penetrated shoe mesh");
    }
    {
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(false);spawn(c,{-.55f,0,0},3.14159265f/3);
        float entry=-1,clearance=1;for(int frame=0;frame<300;++frame){c.Update(1.f/60,{1,0,0});clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround()));if(c.Current().stairTravel.entries){entry=(frame+1)/60.f;break;}}
        std::cout<<"Handling blocked_alignment entry_seconds="<<entry<<" clearance="<<clearance<<std::endl;if(report.is_open())report<<"blocked-alignment,0,0,0,"<<entry<<','<<clearance<<",0,0,0\n";require(entry>0 && entry<4.f,"front blocking froze steering before entry");require(clearance>-.0002f,"blocked steering penetrated shoe mesh");
    }
    if(!baseline)for(bool dual:{false,true}){
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(dual);c.StartContinuousStairs();auto s=c.Snapshot();s.stairTravel.platform=true;s.stairTravel.stage=CharacterLocomotion::State::StairTravel::Platform;s.groundOffset=StairCourse::PlatformHeight;s.position={StairCourse::TopEnd-1.3f,StairCourse::PlatformHeight,0};s.yaw=0;c.Restore(s);
        float outside=0,clearance=1,lateMotion=0;int restarts=0;auto previous=c.Pose();auto previousStart=c.Current().start.stage;
        for(int frame=0;frame<240;++frame){c.Update(1.f/60,{1,0,0});clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual,&outside));
            if(frame>=180){for(size_t side=0;side<2;++side)lateMotion+=glm::length(glm::vec3(c.Pose().world[legs.Leg(side).Foot()][3]-previous.world[legs.Leg(side).Foot()][3]));if(previousStart==CharacterLocomotion::State::StartPlan::None && c.Current().start.stage==CharacterLocomotion::State::StartPlan::Step)++restarts;}
            previous=c.Pose();previousStart=c.Current().start.stage;}
        const auto edge=c.Current().position;for(int frame=0;frame<150;++frame){c.Update(1.f/60,{-1,0,0});clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual,&outside));}
        std::cout<<"Handling platform dual="<<dual<<" stationary_foot_travel="<<lateMotion<<" restarts="<<restarts<<" departure="<<edge.x-c.Current().position.x<<" outside="<<outside<<std::endl;
        if(report.is_open())report<<"platform-"<<dual<<",0,0,0,0,"<<clearance<<','<<lateMotion<<','<<restarts<<','<<edge.x-c.Current().position.x<<'\n';
        require(lateMotion<.01f && restarts==0,"holding against the edge repeatedly restarted walking");require(edge.x-c.Current().position.x>.3f,"turning away from platform edge was unresponsive");require(outside<.0002f && clearance>-.0002f,"edge handling lost whole-shoe support");
    }
    if(!baseline)Check(failures==0,"handling acceptance failed");
}
std::vector<glm::vec3> DressInBodyFrame(const AnimationRig& rig,const RigPose& pose,int pelvis,float heading,bool dual,bool dressOnly=true){
    std::vector<glm::vec3> result;const auto origin=glm::vec3(pose.world[pelvis][3]);const auto rotation=glm::angleAxis(-heading,glm::vec3(0,1,0));
    for(const auto& primitive:rig.primitives)if(!dressOnly || rig.nodes[primitive.node].name=="dress")for(const auto& v:primitive.vertices){
        glm::mat4 transform(0);std::array<SkinningMath::DualQuaternion,4> bones;
        if(rig.nodes[primitive.node].skin<0)transform=pose.world[primitive.node];
        else for(int k=0;k<4;++k){const auto matrix=pose.world[primitive.node]*pose.palettes[primitive.node][v.joints[k]];transform+=matrix*v.weights[k];if(dual)bones[k]=SkinningMath::FromRigid(matrix);}
        SkinningMath::DualQuaternion blend;const auto p=dual && SkinningMath::Blend(bones,v.weights,blend)?SkinningMath::Transform(blend,v.position):glm::vec3(transform*glm::vec4(v.position,1));
        result.push_back(rotation*(p-origin));
    }
    Check(!result.empty(),"missing dress mesh for release regression");return result;
}
void AuditTerrainRelease(const AnimationRig& rig){
    float sourceStandingOffset=0;
    for(size_t clip=0;clip<rig.clips.size();++clip)if(rig.clips[clip].name=="walking"){
        const auto pose=rig.Sample(clip,0,false);int hip=-1,left=-1,right=-1;
        for(size_t n=0;n<rig.nodes.size();++n){if(rig.nodes[n].name=="Hips")hip=int(n);if(rig.nodes[n].name=="Foot.L")left=int(n);if(rig.nodes[n].name=="Foot.R")right=int(n);}
        const auto offset=glm::vec3(pose.world[hip][3])-(glm::vec3(pose.world[left][3])+glm::vec3(pose.world[right][3]))*.5f;
        sourceStandingOffset=glm::length(glm::vec2(offset.x,offset.z));
    }
    for(int fps:{30,60,120})for(bool dual:{false,true}){
        if(dual && fps!=60)continue;
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(dual);c.StartTerrainWalking();
        int slow=0;bool entered=false;float hipStep=1,previousHip=glm::vec3(c.Pose().world[legs.Pelvis()][3]).x;
        for(int i=0;i<fps*12;++i){
            const auto before=c.Current();c.Update(1.f/fps,{1,0,0});
            if(c.Current().stairTravel.entries && !entered){entered=true;Check(before.speed>.1f,"terrain entry stopped the incoming ground gait");}
            if(entered && c.Current().stairControl.steps<3 && c.Current().speed<.05f)++slow;
            const float hip=glm::vec3(c.Pose().world[legs.Pelvis()][3]).x;
            if(entered && c.Current().stairControl.steps<3)hipStep=std::min(hipStep,(hip-previousHip)*fps);previousHip=hip;
            if(c.Current().stairControl.levels[0]==4 && c.Current().stairControl.levels[1]==4 && !c.Current().stairControl.active)break;
        }
        std::cout<<"Entry flow "<<fps<<"Hz dual="<<dual<<" slow frames="<<slow<<" minimum hip speed="<<hipStep<<std::endl;
        Check(entered && slow==0,"terrain entry contains a stationary handoff");
        Check(hipStep>-.05f,"terrain entry visibly pulled the body backwards");
        for(int i=0;i<fps*2;++i)c.Update(1.f/fps,{});
        size_t walking=0;for(size_t clip=0;clip<rig.clips.size();++clip)if(rig.clips[clip].name=="walking")walking=clip;
        const auto readyDress=DressInBodyFrame(rig,rig.Sample(walking,0,false),legs.Pelvis(),0,dual,false);
        std::vector<CharacterLocomotion::State> cases;bool saved[2][3]={};const float phases[]={.15f,.5f,.85f};
        for(int i=0;i<fps*12 && cases.size()<6;++i){c.Update(1.f/fps,{-1,0,0});const auto& s=c.Current().stairControl;
            if(s.active && s.goal.y<s.start.y-.01f)for(int k=0;k<3;++k)if(!saved[s.side][k] && s.elapsed/s.stepDuration>=phases[k]){saved[s.side][k]=true;cases.push_back(c.Snapshot());}
        }
        Check(cases.size()==6,"missing left/right descent release phases");
        for(const auto& snapshot:cases){
            LegIK releasedLegs(rig,"both");CharacterLocomotion released(releasedLegs);released.SetContactSkinning(dual);released.Restore(snapshot);
            float gap=0,clearance=1;
            for(int i=0;i<fps*2;++i){released.Update(1.f/fps,{});const auto& s=released.Current().stairControl;
                clearance=std::min(clearance,FullShoeClearance(rig,released.Pose(),released.WalkGround(),dual));
                for(int side=0;side<2;++side)if(!s.active || side!=s.side)gap=std::max(gap,released.Stairs().supportGap[side]);
            }
            const auto& s=released.Current().stairControl;const auto forward=glm::vec3(std::cos(s.heading),0,-std::sin(s.heading));
            const float stride=std::abs(glm::dot(s.contacts[0]-s.contacts[1],forward));
            const auto& pose=released.Pose();const auto feet=(glm::vec3(pose.world[releasedLegs.Leg(0).Foot()][3])+glm::vec3(pose.world[releasedLegs.Leg(1).Foot()][3]))*.5f;
            const auto offset=glm::vec3(pose.world[releasedLegs.Pelvis()][3])-feet;
            const auto dress=DressInBodyFrame(rig,pose,releasedLegs.Pelvis(),s.heading,dual,false);float dressError=0;
            Check(dress.size()==readyDress.size(),"release changed dress topology");
            for(size_t v=0;v<dress.size();++v)dressError=std::max(dressError,glm::length(dress[v]-readyDress[v]));
            std::cout<<"Descent release "<<fps<<"Hz dual="<<dual<<" swing="<<snapshot.stairControl.side<<" phase="<<snapshot.stairControl.elapsed/snapshot.stairControl.stepDuration<<" levels="<<s.levels[0]<<','<<s.levels[1]<<" stride="<<stride<<" hip="<<glm::length(glm::vec2(offset.x,offset.z))<<" gap="<<gap<<" clearance="<<clearance<<std::endl;
            Check(!s.active && s.levels[0]==s.levels[1] && stride<.1f,"release held a split-level stride instead of gathering");
            Check(std::abs(glm::length(glm::vec2(offset.x,offset.z))-sourceStandingOffset)<.04f,"released stair stance departed from the authored standing offset");
            Check(gap<.005f && clearance>-.0002f,"descent gather lost shoe contact");
            std::cout<<"Authored ready whole-mesh deviation="<<dressError<<std::endl;
            Check(dressError<.05f,"released descent did not recover the original authored standing mesh");
        }
    }
}
void AuditTerrainBody(const AnimationRig& rig){
    auto node=[&](const char* name){for(size_t i=0;i<rig.nodes.size();++i)if(rig.nodes[i].name==name)return int(i);throw std::runtime_error("Missing body reference");};
    const int hip=node("Hips"),head=node("Head");size_t walking=0;float referenceOffset=0;
    for(size_t clip=0;clip<rig.clips.size();++clip)if(rig.clips[clip].name=="Idle" || rig.clips[clip].name=="walking"){
        const auto pose=rig.Sample(clip,0,false);const auto feet=(glm::vec3(pose.world[node("Foot.L")][3])+glm::vec3(pose.world[node("Foot.R")][3]))*.5f;
        const auto offset=glm::vec3(pose.world[hip][3])-feet,axis=glm::vec3(pose.world[head][3]-pose.world[hip][3]);
        std::cout<<"Reference "<<rig.clips[clip].name<<" hip offset="<<glm::length(glm::vec2(offset.x,offset.z))<<" torso tilt="<<glm::degrees(std::atan2(glm::length(glm::vec2(axis.x,axis.z)),axis.y))<<std::endl;
        if(rig.clips[clip].name=="walking"){walking=clip;referenceOffset=glm::length(glm::vec2(offset.x,offset.z));}
        if(rig.clips[clip].name=="walking"){
            auto hand=[&](int arm){for(size_t n=0;n<rig.nodes.size();++n)if(rig.nodes[n].name.rfind("Hand.",0)==0)for(int p=int(n);p>=0;p=rig.nodes[p].parent)if(p==arm)return int(n);throw std::runtime_error("Missing source hand");};
            const int left=node("UpperArm.L"),right=node("UpperArm.R");int dominant=0,opposite=0;
            for(int i=0;i<240;++i){const auto p=rig.Sample(clip,10.f/24.f+(1.875f-10.f/24.f)*i/240,false);const auto& w=p.world;
                const float lead=(w[node("Foot.L")][3]-w[node("UpperLeg.L")][3]-w[node("Foot.R")][3]+w[node("UpperLeg.R")][3]).x;
                const float arm=(w[hand(right)][3]-w[right][3]-w[hand(left)][3]+w[left][3]).x;
                if(std::abs(lead)>.15f){++dominant;if(lead*arm>0)++opposite;}}
            std::cout<<"Source walking contralateral="<<opposite<<'/'<<dominant<<std::endl;
        }
    }
    std::vector<float> low(rig.nodes.size(),1e9f),high(rig.nodes.size(),0);
    for(size_t clip=0;clip<rig.clips.size();++clip)if(rig.clips[clip].name=="Idle" || rig.clips[clip].name=="walking")for(int i=0;i<=60;++i){
        const auto pose=rig.Sample(clip,(rig.clips[clip].end-rig.clips[clip].start)*i/60.f,false);
        for(size_t n=0;n<rig.nodes.size();++n){const int p=rig.nodes[n].parent;if(p<0)continue;const float length=glm::length(glm::vec3(pose.world[n][3]-pose.world[p][3]));low[n]=std::min(low[n],length);high[n]=std::max(high[n],length);}
    }
    LegIK legs(rig,"both");CharacterLocomotion c(legs);c.StartTerrainWalking();
    std::ofstream out("terrain-body.csv");out<<"frame,stage,body_y,tilt,height,bone_error,worst_node\n";
    float worst=0,maxTilt=0,standingOffset=0,authoredLocalError=0,cadenceError=0;int stage=0,pause=0,authoredFrames=0;bool returned=false,restarted=false;
    for(int i=0;i<2100;++i){
        glm::vec3 input{};auto p=c.Current().position;
        if(stage==0 || stage==4){input={1,0,0};if(c.Current().stairControl.levels[0]==4 && c.Current().stairControl.levels[1]==4 && !c.Current().stairControl.active){++stage;pause=0;input={};}}
        else if(stage==2){input={-1,0,0};if(c.Current().stairTravel.exits && c.Current().stairTravel.stage==CharacterLocomotion::State::StairTravel::Ground){++stage;pause=0;input={};}}
        else if(stage<5){if(++pause>=180)++stage;}else ++pause;
        c.Update(1.f/60,input);const auto& pose=c.Pose();
        const auto axis=glm::vec3(pose.world[head][3]-pose.world[hip][3]);
        const float tilt=glm::degrees(std::atan2(glm::length(glm::vec2(axis.x,axis.z)),axis.y));maxTilt=std::max(maxTilt,tilt);
        float error=0;size_t bad=0;
        for(size_t n=0;n<rig.nodes.size();++n){const int parent=rig.nodes[n].parent;if(parent<0 || int(n)==hip)continue;const float length=glm::length(glm::vec3(pose.world[n][3]-pose.world[parent][3]));const float e=std::max({low[n]-length,length-high[n],0.f});if(e>error){error=e;bad=n;}}
        worst=std::max(worst,error);
        Check(error<.003f,"terrain transfer broke parent-child bone attachment");
        if(stage==3)returned=true;if(stage==4 || stage==5)restarted=true;
        if((stage==1 || stage==5) && pause>=120){const auto feet=(glm::vec3(pose.world[node("Foot.L")][3])+glm::vec3(pose.world[node("Foot.R")][3]))*.5f;const auto offset=glm::vec3(pose.world[hip][3])-feet;standingOffset=std::max(standingOffset,std::abs(glm::length(glm::vec2(offset.x,offset.z))-referenceOffset));}
        if(c.Current().stairTravel.stage==CharacterLocomotion::State::StairTravel::Steps && c.Current().stairTravel.fromLocals.empty()){
            const auto& state=c.Current();const auto expected=rig.Blend(walking,0,walking,state.loopStart+state.walkTime,state.stairControl.blend,false);
            const auto& step=state.stairControl;
            if(step.active && step.kind==0 && step.steps>=2 && step.clipSpan>.25f)cadenceError=std::max(cadenceError,std::abs(step.stepDuration-step.clipSpan*(c.LoopEnd()-state.loopStart)));
            for(size_t n=0;n<rig.nodes.size();++n){const int parent=rig.nodes[n].parent;if(parent<0)continue;bool leg=false;
                for(int p=int(n);p>=0;p=rig.nodes[p].parent)if(p==legs.Leg(0).Hip() || p==legs.Leg(1).Hip())leg=true;
                if(leg)continue;
                const auto actual=glm::inverse(pose.world[parent])*pose.world[n],source=glm::inverse(expected.world[parent])*expected.world[n];
                for(int column=0;column<4;++column)for(int row=0;row<4;++row)authoredLocalError=std::max(authoredLocalError,std::abs(actual[column][row]-source[column][row]));
            }
            ++authoredFrames;
        }
        out<<i<<','<<int(c.Current().stairTravel.stage)<<','<<c.Current().position.y<<','<<tilt<<','<<axis.y<<','<<error<<','<<rig.nodes[bad].name<<'\n';
        if(i%180==0){const auto feet=(glm::vec3(pose.world[node("Foot.L")][3])+glm::vec3(pose.world[node("Foot.R")][3]))*.5f;const auto offset=glm::vec3(pose.world[hip][3])-feet;std::cout<<"Body frame="<<i<<" tilt="<<tilt<<" hip offset="<<glm::length(glm::vec2(offset.x,offset.z))<<" bone error="<<error<<" node="<<rig.nodes[bad].name<<" stage="<<int(c.Current().stairTravel.stage)<<" plan="<<stage<<" blend="<<c.Current().stairControl.blend<<std::endl;}
    }
    std::cout<<"Body maximum tilt="<<maxTilt<<" attachment error="<<worst<<" standing offset deviation="<<standingOffset<<" authored local error="<<authoredLocalError<<" frames="<<authoredFrames<<std::endl;
    Check(returned && restarted && stage==5,"body audit did not cover descent and restart");
    Check(standingOffset<.04f,"terrain standing pose lost its authored hip offset");
    Check(authoredFrames>500 && authoredLocalError<.0003f,"terrain replaced authored pelvis, torso, arm or dress keys");
    Check(cadenceError<.001f,"terrain sped up the walking clip to chase short stair steps");
}
void AuditTerrainEdges(const AnimationRig& rig){
    for(bool dual:{false,true})for(int scenario=0;scenario<5;++scenario){
        LegIK legs(rig,"both"),other(rig,"both");CharacterLocomotion c(legs),copy(other);c.SetContactSkinning(dual);copy.SetContactSkinning(dual);c.StartTerrainWalking();
        auto spawn=c.Snapshot();const float sign=scenario==1?-1.f:1.f;
        spawn.position=scenario<2?glm::vec3(.7f,0,-sign*2.3f):scenario==2?glm::vec3(3.4f,0,-2.3f):glm::vec3(-1.3f,0,scenario==3?-.65f:.65f);
        spawn.yaw=scenario<3?-sign*3.14159265f/2:scenario==3?-.4f:.4f;c.Restore(spawn);
        int highest=0;float clearance=1,gap=0,error=0;bool saved=false;int compared=0;bool turned=false;
        // Preserve the source cadence through the complete entry/turn/descent.
        for(int i=0;i<1200;++i){
            const auto& state=c.Current();glm::vec3 direction=scenario<3?glm::vec3(0,0,sign):glm::vec3(1,0,scenario==3?.25f:-.25f);
            if(scenario>=3 && std::min(state.stairControl.levels[0],state.stairControl.levels[1])>=2)turned=true;
            if(turned)direction={-1,0,0};
            direction=glm::normalize(direction);c.Update(1.f/60,direction);
            highest=std::max(highest,std::max(c.Current().stairControl.levels[0],c.Current().stairControl.levels[1]));
            clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround(),dual));
            if(c.Current().stairTravel.stage==CharacterLocomotion::State::StairTravel::Steps){const auto& s=c.Current().stairControl;for(int side=0;side<2;++side){error=std::max(error,c.Stairs().error[side]);if(!s.active || side!=s.side)gap=std::max(gap,c.Stairs().supportGap[side]);}}
            if(saved && compared<24){copy.Update(1.f/60,direction);Check(Difference(c.Pose(),copy.Pose())<.0002f,"terrain continuation lost a footstep");++compared;}
            if(!saved && c.Current().stairControl.active && c.Current().stairControl.elapsed>.1f){copy.Restore(c.Snapshot());saved=true;}
        }
        std::cout<<"Terrain edge dual="<<dual<<" case="<<scenario<<" highest="<<highest<<" root="<<c.Current().position.x<<','<<c.Current().position.z<<" clearance="<<clearance<<" planted gap="<<gap<<" error="<<error<<std::endl;
        Check(clearance>-.0002f,"terrain edge approach penetrated the course");
        Check(gap<.005f && error<.01f,"terrain supporting foot hovered or became unreachable");
        if(scenario<2)Check(highest>0,"side approach failed to climb a reachable low tread");
        if(scenario==2)Check(highest==0 && c.Current().position.z<-StairCourse::HalfWidth,"ground climbed a high platform wall");
        if(scenario>=3)Check(turned && c.Current().position.x<0,"diagonal entry or mid-stair reversal failed");
    }
}
void AuditTerrain(const AnimationRig& rig){
    for(int fps:{30,60,120})for(float offset:{-.65f,0.f,.65f}){
        LegIK legs(rig,"both"),other(rig,"both");CharacterLocomotion c(legs),copy(other);c.StartTerrainWalking();
        auto spawn=c.Snapshot();spawn.position={-1.3f,0,offset};c.Restore(spawn);
        float clearance=1,gap=0;bool saved=false;int levels=0;
        auto tick=[&](glm::vec3 direction){c.Update(1.f/fps,direction);
            clearance=std::min(clearance,FullShoeClearance(rig,c.Pose(),c.WalkGround()));
            if(c.Current().stairTravel.stage==CharacterLocomotion::State::StairTravel::Steps){const auto& s=c.Current().stairControl;for(int side=0;side<2;++side)if(!s.active || side!=s.side)gap=std::max(gap,c.Stairs().supportGap[side]);}
            levels=std::max(levels,std::min(c.Current().stairControl.levels[0],c.Current().stairControl.levels[1]));
            if(!saved && c.Current().stairControl.active && c.Current().stairControl.elapsed>.15f){copy.Restore(c.Snapshot());Check(Difference(c.Pose(),copy.Pose())<.0002f,"terrain snapshot changed pose");saved=true;}
        };
        for(int i=0;i<fps*16;++i){const auto p=c.Current().position;auto d=glm::vec3(3.4f-p.x,0,offset-p.z);if(glm::length(d)>.1f)d=glm::normalize(d);else{d={};if(!c.Current().stairControl.active)break;}tick(d);}
        std::cout<<"Terrain "<<fps<<" offset="<<offset<<" root="<<c.Current().position.x<<','<<c.Current().position.z<<" level="<<levels<<" clearance="<<clearance<<std::endl;
        Check(saved && levels==4,"terrain route did not climb from an offset approach");
        // A committed source-timed step can last 1.2 s, then gather. Wait for
        // that bounded stop before measuring drift of a standing character.
        for(int i=0;i<fps*3;++i)tick({});
        Check(!c.Current().stairControl.active,"terrain stop did not finish its committed placement");
        const auto stopped=c.Current().position;
        for(int i=0;i<fps;++i)tick({});Check(glm::length(c.Current().position-stopped)<.001f,"terrain stopped feet kept moving");
        for(int i=0;i<fps*18;++i){const auto p=c.Current().position;auto d=glm::vec3(-1.6f-p.x,0,offset-p.z);if(glm::length(d)>.1f)d=glm::normalize(d);else{d={};if(c.Current().stairTravel.stage==CharacterLocomotion::State::StairTravel::Ground && c.Current().speed<.001f)break;}tick(d);}
        std::cout<<"Terrain return root="<<c.Current().position.x<<','<<c.Current().position.z<<" levels="<<c.Current().stairControl.levels[0]<<','<<c.Current().stairControl.levels[1]<<" clearance="<<clearance<<std::endl;
        Check(c.Current().position.x<0 && c.Current().stairControl.levels[0]==0 && c.Current().stairControl.levels[1]==0,"terrain turn and descent failed");
        Check(clearance>-.0002f,"terrain shoe penetrated rendered course");
        Check(gap<.005f,"terrain support shoe hovered above its selected tread");
    }
}
int main(int argc,char** argv){try{
    Check(argc>1,"asset required");const auto rig=AnimationRig::Load(argv[1]);
    if(argc>2 && std::string(argv[2])=="--descent-probe"){ProbeDescent(rig,"build/descent-contact-probe.csv");ProbeDescent(rig,nullptr,true);return 0;}
    if(argc>2 && std::string(argv[2])=="--acceptance"){AuditInterruptions(rig,argc>3?argv[3]:nullptr);return 0;}
    if(argc>2 && std::string(argv[2])=="--continuous"){AuditContinuous(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--free-navigation"){AuditFreeNavigation(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--terrain"){AuditTerrain(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--terrain-body"){AuditTerrainBody(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--terrain-release"){AuditTerrainRelease(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--terrain-edges"){AuditTerrainEdges(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--platform"){AuditPlatform(rig);return 0;}
    if(argc>2 && std::string(argv[2])=="--handling"){AuditHandling(rig,false,argc>3?argv[3]:nullptr);return 0;}
    if(argc>2 && std::string(argv[2])=="--handling-baseline"){AuditHandling(rig,true,argc>3?argv[3]:nullptr);return 0;}
    ProbeDescent(rig);ProbeDescent(rig,nullptr,true);
    for(int fps:{30,60,120}){
        LegIK legs(rig,"both"),other(rig,"both");CharacterLocomotion c(legs),copy(other);c.SetContactSkinning(false);copy.SetContactSkinning(false);c.StartManualStairs();
        float clearance=1,error=0;auto tick=[&](glm::vec3 input){c.Update(1.f/fps,input);const auto& d=c.Stairs();for(size_t side=0;side<2;++side){clearance=std::min(clearance,d.clearance[side]);error=std::max(error,d.error[side]);Check(std::isfinite(d.clearance[side]) && std::isfinite(d.error[side]),"nonfinite manual pose");}};
        const auto initial=c.Current().position;for(int i=0;i<fps;++i)tick({});Check(glm::length(c.Current().position-initial)<1e-5f,"idle manual stairs advanced without input");
        c.Update(0,{1,0,0});Check(!c.Current().stairControl.active,"paused update committed a new stair step");
        // A short press commits one placement, then closes onto that tread.
        for(int i=0;i<fps/5;++i)tick({1,0,0});
        auto snapshot=c.Snapshot();copy.Restore(snapshot);Check(Difference(c.Pose(),copy.Pose())<.0001f,"snapshot changed manual stair pose");
        for(int i=0;i<fps*2;++i){tick({});copy.Update(1.f/fps,{});Check(Difference(c.Pose(),copy.Pose())<.0002f,"snapshot changed manual continuation");}
        Check(!c.Current().stairControl.active && c.Current().stairControl.levels[0]==1 && c.Current().stairControl.levels[1]==1,"release did not stand on the first tread");
        for(float height:c.AuthoredShoeHeights())Check(std::abs(height-c.WalkGround()-StairCourse::Rise)<.005f,"foot standing above its selected tread");
        for(int i=0;i<fps*5;++i)tick({1,0,0});for(int i=0;i<fps;++i)tick({});
        Check(c.Current().stairControl.levels[0]==4 && c.Current().stairControl.levels[1]==4 && !c.Current().stairControl.active,"ascent did not stop at top boundary");
        const auto top=c.Current().position;for(int i=0;i<fps;++i)tick({1,0,0});Check(glm::length(c.Current().position-top)<.0001f,"held up walked beyond top landing");
        for(int i=0;i<fps*5;++i)tick({-1,0,0});for(int i=0;i<fps;++i)tick({});
        Check(c.Current().stairControl.levels[0]==0 && c.Current().stairControl.levels[1]==0 && !c.Current().stairControl.active,"descent did not return to floor");
        // Reverse during swing, rather than teleporting a foot or skipping a riser.
        c.StartManualStairs();for(int i=0;i<fps/3;++i)tick({1,0,0});for(int i=0;i<fps*3;++i)tick({-1,0,0});for(int i=0;i<fps;++i)tick({});
        Check(c.Current().stairControl.levels[0]==0 && c.Current().stairControl.levels[1]==0,"mid-step reversal did not return safely");
        auto invalid=c.Snapshot();invalid.stairControl.levels[0]=5;bool rejected=false;try{c.Restore(invalid);}catch(...){rejected=true;}Check(rejected,"accepted invalid tread snapshot");
        std::cout<<"Manual stairs "<<fps<<"Hz min clearance="<<clearance<<" max IK error="<<error<<'\n';
        Check(clearance>-.005f,"manual stairs penetrated treads");Check(error<.01f,"manual stair target unreachable");
    }
    for(int fps:{30,60,120})for(int turn:{-1,1}){
        LegIK legs(rig,"both"),other(rig,"both");CharacterLocomotion c(legs),copy(other);c.SetContactSkinning(false);copy.SetContactSkinning(false);c.StartManualStairs();
        c.Update(.1f,{0,0,float(turn)});Check(c.Current().stairControl.sector==0 && !c.Current().stairControl.active,"turned away from top platform");
        for(int i=0;i<fps*5;++i)c.Update(1.f/fps,{1,0,0});for(int i=0;i<fps;++i)c.Update(1.f/fps,{});
        bool saved=false;float clearance=1,error=0,slip=0;auto previous=c.Pose();auto previousState=c.Current().stairControl;
        for(int i=0;i<fps*5;++i){c.Update(1.f/fps,{0,0,float(turn)});const auto& s=c.Current().stairControl;
            for(size_t side=0;side<2;++side){clearance=std::min(clearance,c.Stairs().clearance[side]);error=std::max(error,c.Stairs().error[side]);}
            if(s.active && s.kind==2 && previousState.active && previousState.side==s.side){const int support=legs.Leg(1-s.side).Foot();slip=std::max(slip,glm::length(glm::vec3(c.Pose().world[support][3]-previous.world[support][3])));}
            if(!saved && s.active && s.kind==2 && s.elapsed>.1f){copy.Restore(c.Snapshot());Check(Difference(copy.Pose(),c.Pose())<.0001f,"turn snapshot changed pose");saved=true;}
            else if(saved){copy.Update(1.f/fps,{0,0,float(turn)});Check(Difference(copy.Pose(),c.Pose())<.0002f,"turn snapshot continuation diverged");}
            previous=c.Pose();previousState=s;
        }
        Check(saved && std::abs(c.Current().stairControl.sector)==4 && !c.Current().stairControl.active,"half-turn did not complete");
        Check(std::abs(std::abs(c.Current().stairControl.heading)-3.14159265f)<.0001f,"body did not face downstairs");
        Check(slip<.001f,"planted turn foot slid");
        for(int i=0;i<fps*6;++i){c.Update(1.f/fps,{1,0,0});for(size_t side=0;side<2;++side){clearance=std::min(clearance,c.Stairs().clearance[side]);error=std::max(error,c.Stairs().error[side]);}}
        for(int i=0;i<fps;++i)c.Update(1.f/fps,{});
        std::cout<<"Turn "<<turn<<" "<<fps<<"Hz sector="<<c.Current().stairControl.sector<<" clearance="<<clearance<<" error="<<error<<" support slip="<<slip<<'\n';
        Check(c.Current().stairControl.levels[0]==0 && c.Current().stairControl.levels[1]==0,"forward descent did not reach floor");
        Check(clearance>-.005f && error<.01f,"turn or forward descent lost contact/reach");
    }
    {
        LegIK legs(rig,"both");CharacterLocomotion c(legs);c.SetContactSkinning(false);c.StartManualStairs();
        for(int i=0;i<360;++i)c.Update(1.f/60,{1,0,0});
        for(int i=0;i<78;++i)c.Update(1.f/60,{0,0,-1});for(int i=0;i<120;++i)c.Update(1.f/60,{});
        const auto partial=c.Snapshot();const auto& s=partial.stairControl;
        Check(!s.active && !s.turnPair && s.sector>0 && s.sector<4,"release did not finish a partial turn sector");
        Check(std::abs(s.footYaw[0]-s.heading)<.0001f && std::abs(s.footYaw[1]-s.heading)<.0001f,"release left the feet twisted");
        for(int i=0;i<60;++i)c.Update(1.f/60,{1,0,0});Check(c.Current().stairControl.steps==s.steps,"walked off landing at an incomplete turn angle");
        for(int i=0;i<240;++i)c.Update(1.f/60,{0,0,-1});Check(c.Current().stairControl.sector==4,"could not resume a partial turn");
        auto invalid=c.Snapshot();invalid.stairControl.footYaw[0]=std::numeric_limits<float>::quiet_NaN();bool rejected=false;try{c.Restore(invalid);}catch(...){rejected=true;}Check(rejected,"accepted nonfinite turn foot heading");
    }
    AuditInterruptions(rig);return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
