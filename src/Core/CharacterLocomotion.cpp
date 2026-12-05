#include "CharacterLocomotion.h"
#include "SkinningMath.h"
#include "StairCourse.h"
#include "StairShoeCollision.h"
#include "StairNavigation.h"
#include "TerrainFootsteps.h"
#include <map>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <iostream>
#include <limits>
#include <functional>
#include <cctype>

namespace {
constexpr float Pi=3.14159265359f;
float Angle(float a){return std::remainder(a,2.f*Pi);}
float Smooth(float s){s=glm::clamp(s,0.f,1.f);return glm::clamp(s*s*s*(s*(s*6.f-15.f)+10.f),0.f,1.f);}
glm::mat4 Heading(float yaw){return glm::rotate(glm::mat4(1),yaw,glm::vec3(0,1,0));}
constexpr float ClosingSeconds=.36f,SettlingSeconds=.25f,RestartSeconds=.45f;
constexpr float StartHandoffSeconds=.25f;
constexpr float TurnAcceleration=3.6f;
float SteeringAcceleration(bool travel){return travel?7.2f:TurnAcceleration;}
constexpr float StopGatherSpeed=.08f;
float IntegratedEaseOut(float s){return s-2.5f*std::pow(s,4)+3.f*std::pow(s,5)-std::pow(s,6);}
void AdvanceGroundedHeading(float& yaw,float& rate,float desired,float dt,bool travel=false){
    const float error=Angle(desired-yaw);
    const float limit=travel?2.4f:1.2f,acceleration=SteeringAcceleration(travel);
    const float target=glm::clamp(error*(travel?6.f:4.f),-limit,limit);
    rate+=glm::clamp(target-rate,-acceleration*dt,acceleration*dt);
    yaw=Angle(yaw+rate*dt);
}
float TravelTurnSpeed(float yaw,glm::vec3 direction){
    const float desired=std::atan2(-direction.z,direction.x);
    // Brake before a sharp heading change; accelerate back into the authored
    // gait as the body aligns. Do not propel a 180-degree turn in the old heading.
    return glm::clamp((std::cos(Angle(desired-yaw))-.70710678f)/.29289322f,0.f,1.f);
}
glm::mat4 MixTransform(const glm::mat4& a,const glm::mat4& b,float t){
    glm::vec3 sa,sb;glm::mat3 ra(a),rb(b);
    for(int c=0;c<3;++c){sa[c]=glm::length(ra[c]);sb[c]=glm::length(rb[c]);ra[c]/=sa[c];rb[c]/=sb[c];}
    const auto pa=glm::vec3(a[3]),pb=glm::vec3(b[3]);const auto qa=glm::quat_cast(ra),qb=glm::quat_cast(rb);
    return glm::translate(glm::mat4(1),glm::mix(pa,pb,t))*glm::mat4_cast(glm::normalize(glm::slerp(qa,qb,t)))*glm::scale(glm::mat4(1),glm::mix(sa,sb,t));
}
}
CharacterLocomotion::CharacterLocomotion(LegIK& legs):m_Legs(legs){
    if(legs.LegCount()!=2)throw std::runtime_error("Character control requires two leg chains");
    m_BaseForward=glm::normalize(legs.m_Forward+legs.m_Other->m_Forward);
    const auto hip=glm::vec3(legs.m_Base.world[legs.m_Pelvis][3]);
    const auto support=(legs.m_HeelBase+legs.m_ToeBase+legs.m_Other->m_HeelBase+legs.m_Other->m_ToeBase)*.25f;
    m_BaseForeAft=glm::dot(support-hip,m_BaseForward);
    int top=legs.m_Chest;
    for(const auto& skin:legs.m_Rig.skins)for(int joint:skin.joints)
        if(legs.m_Rig.nodes[joint].name=="Head")top=joint;
    m_ReferenceTop=top;
    const auto axis=glm::vec3(legs.m_Base.world[top][3])-hip;
    if(axis.y>1e-5f)m_BaseTilt=glm::clamp(-std::atan2(glm::dot(axis,m_BaseForward),axis.y),-glm::radians(20.f),glm::radians(20.f));
    std::cout<<"[Rest Calibration] fore_aft="<<m_BaseForeAft<<" tilt_deg="<<glm::degrees(m_BaseTilt)
        <<" source_width="<<glm::length(legs.m_BaseContact-legs.m_Other->m_BaseContact)<<std::endl;
    for(size_t pi=0;pi<legs.m_Rig.primitives.size();++pi){
        const auto& primitive=legs.m_Rig.primitives[pi];const int si=legs.m_Rig.nodes[primitive.node].skin;if(si<0)continue;
        auto name=legs.m_Rig.nodes[primitive.node].name;for(auto& c:name)c=char(std::tolower(static_cast<unsigned char>(c)));
        const bool shoeMesh=name.find("shoe")!=std::string::npos || name.find("boot")!=std::string::npos;
        const auto& skin=legs.m_Rig.skins[si];
        for(size_t vi=0;vi<primitive.vertices.size();++vi)for(size_t side=0;side<2;++side){
            const auto& v=primitive.vertices[vi];float weight=0;
            for(int k=0;k<4;++k)for(int node=skin.joints[v.joints[k]];node>=0;node=legs.m_Rig.nodes[node].parent)
                if(node==legs.Leg(side).m_Foot){weight+=v.weights[k];break;}
            if(weight>=.999f)m_ShoeVertices[side].push_back({pi,vi});
            if(shoeMesh){float legWeight=0;
                for(int k=0;k<4;++k)for(int node=skin.joints[v.joints[k]];node>=0;node=legs.m_Rig.nodes[node].parent)if(node==legs.Leg(side).m_Hip){legWeight+=v.weights[k];break;}
                if(legWeight>.5f)m_StairShoeVertices[side].push_back({pi,vi});
            }
        }
    }
    for(size_t side=0;side<2;++side)if(m_StairShoeVertices[side].empty())m_StairShoeVertices[side]=m_ShoeVertices[side];
    for(size_t side=0;side<2;++side){
        std::map<std::pair<size_t,size_t>,size_t> lookup;
        for(size_t v=0;v<m_StairShoeVertices[side].size();++v)lookup[m_StairShoeVertices[side][v]]=v;
        for(size_t pi=0;pi<legs.m_Rig.primitives.size();++pi){const auto& indices=legs.m_Rig.primitives[pi].indices;
            for(size_t t=0;t+2<indices.size();t+=3){const auto a=lookup.find({pi,indices[t]}),b=lookup.find({pi,indices[t+1]}),c=lookup.find({pi,indices[t+2]});
                if(a!=lookup.end() && b!=lookup.end() && c!=lookup.end())m_StairShoeTriangles[side].push_back({a->second,b->second,c->second});}
        }
    }
    Reset();
}
void CharacterLocomotion::SetPoseSettings(const PoseSettings& settings){
    settings.Validate();const bool widthChanged=settings.values[PoseSettings::Width]!=m_Settings.values[PoseSettings::Width];
    m_Settings=settings;
    if(widthChanged && m_State.active<0 && m_State.speed<.001f)FitStandingPose();
    else Evaluate(true);
}
void CharacterLocomotion::FitStandingPose(){
    m_State.speed=0;m_State.blend=0;m_State.active=-1;m_State.next=0;
    for(size_t i=0;i<2;++i){
        auto& foot=m_State.feet[i];foot=Foot{};foot.contact=Ideal(i,m_State.position,m_State.yaw);
        foot.start=foot.goal=foot.contact;foot.yaw=foot.startYaw=foot.goalYaw=m_State.yaw;
    }
    Evaluate(true);
}
glm::mat4 CharacterLocomotion::Frame(glm::vec3 position,float yaw) const{
    auto pivot=glm::vec3(m_Legs.m_Base.world[m_Legs.m_Pelvis][3]);pivot.y=0;
    pivot+=m_BaseForward*m_BaseForeAft;
    return glm::translate(glm::mat4(1),position+pivot)*Heading(yaw)*glm::translate(glm::mat4(1),-pivot);
}
glm::vec3 CharacterLocomotion::Ideal(size_t side,glm::vec3 position,float yaw) const{
    const auto& leg=m_Legs.Leg(side);
    const auto center=(m_Legs.m_BaseContact+m_Legs.m_Other->m_BaseContact)*.5f;
    auto lateral=m_Legs.m_Other->m_BaseContact-m_Legs.m_BaseContact;lateral.y=0;lateral=glm::normalize(lateral);
    const auto contact=leg.m_BaseContact+lateral*((m_Settings.values[PoseSettings::Width]-1.f)*glm::dot(leg.m_BaseContact-center,lateral));
    auto result=glm::vec3(Frame(position,yaw)*glm::vec4(contact,1));
    result.y=m_Legs.GroundHeight();return result;
}
void CharacterLocomotion::Reset(){
    const auto revision=m_State.poseRevision;
    const auto saved=m_State;
    const bool authored=saved.authored;const float reference=saved.referenceSpeed;
    m_State=State{};m_State.stairs=saved.stairs;m_State.stairsIK=saved.stairsIK;m_State.stairToeOff=saved.stairToeOff;m_State.authoredFootLock=saved.authoredFootLock;m_State.contactLabels=saved.contactLabels;m_State.groundOffset=saved.groundOffset;m_State.supportWindows=saved.supportWindows;m_State.loopStart=saved.loopStart;m_State.loopEnd=saved.loopEnd;m_State.loopPreview=saved.loopPreview;m_State.authored=authored;m_State.referenceSpeed=reference;m_State.autoStride=saved.autoStride;m_State.poseRevision=(revision+1)&0xffffffu;m_ArmSwing=0;
    m_State.sourcePreview=saved.sourcePreview;
    m_State.phaseStopping=saved.phaseStopping;m_State.stopAnkleLimit=saved.stopAnkleLimit;m_State.stopJointLimit=saved.stopJointLimit;
    m_State.gatherFeet=saved.gatherFeet;
    m_State.manualStairs=saved.manualStairs;
    if(!m_State.stairs)m_State.manualStairs=false;
    if(saved.stairTravel.enabled){if(saved.stairTravel.terrain)StartTerrainWalking(saved.stairsIK);else StartContinuousStairs(saved.stairsIK);return;}
    for(size_t i=0;i<2;++i)m_State.feet[i].contact=Ideal(i,{},0);
    Evaluate(true);
}
void CharacterLocomotion::Restore(const State& state){
    const auto& travel=state.stairTravel;
    if(!std::isfinite(travel.sourceGround))throw std::runtime_error("Invalid authored terrain ground calibration");
    if((travel.terrain && (!travel.enabled || travel.platform || travel.stage>State::StairTravel::Exit)) ||
       !std::isfinite(travel.swingHeight) || std::abs(travel.swingHeight)>std::abs(WalkGround())+StairCourse::PlatformHeight+1.f)
        throw std::runtime_error("Invalid terrain swing snapshot");
    if(travel.stage<State::StairTravel::Ground || travel.stage>State::StairTravel::DescentApproach || !std::isfinite(travel.elapsed) || travel.elapsed<0 || travel.elapsed>.3501f || !std::isfinite(travel.groundHeading) || !FiniteIk(travel.fromBody) ||
       (travel.enabled && (!state.authored || state.loopPreview || state.routeMode || state.phaseStopping || state.stairs!=(travel.stage==State::StairTravel::Entry || travel.stage==State::StairTravel::Steps) || state.manualStairs!=state.stairs)) ||
       (travel.enabled && (((travel.stage==State::StairTravel::Platform || travel.stage==State::StairTravel::DescentApproach) && !travel.platform) || (travel.platform && travel.stage!=State::StairTravel::Platform && travel.stage!=State::StairTravel::DescentApproach && travel.stage!=State::StairTravel::Exit))) ||
       ((travel.stage==State::StairTravel::Entry || travel.stage==State::StairTravel::Exit) && (!travel.enabled || travel.fromLocals.size()!=m_Legs.m_Rig.nodes.size())))throw std::runtime_error("Invalid continuous stair snapshot");
    for(const auto& matrix:travel.fromLocals)for(int c=0;c<4;++c)for(int r=0;r<4;++r)if(!std::isfinite(matrix[c][r]))throw std::runtime_error("Invalid stair transfer pose");
    if(!travel.fromLocals.empty() && travel.fromLocals.size()!=m_Legs.m_Rig.nodes.size())throw std::runtime_error("Invalid moving stair transfer snapshot");
    for(const auto& matrix:travel.fromFeet)for(int c=0;c<4;++c)for(int r=0;r<4;++r)if(!std::isfinite(matrix[c][r]))throw std::runtime_error("Invalid stair transfer foot");
    if(state.manualStairs){const auto& s=state.stairControl;
        if(!std::isfinite(s.clipStart) || !std::isfinite(s.clipSpan) || s.clipStart<0 || s.clipStart>=1 || s.clipSpan<0 || s.clipSpan>1)throw std::runtime_error("Invalid authored terrain phase");
        if(!std::isfinite(s.gaitScale) || s.gaitScale<0 || s.gaitScale>1)throw std::runtime_error("Invalid authored stride scale");
        for(const auto times:s.surfaceTimes)if(!std::isfinite(times.x) || !std::isfinite(times.y) || times.x< -1 || times.y>1)throw std::runtime_error("Invalid terrain clearance interval");
        if(!FiniteIk(s.bodyVelocity) || !FiniteIk(s.bodyStartVelocity) || !FiniteIk(s.bodyGoalVelocity))throw std::runtime_error("Invalid terrain body velocity");
        if(s.descentDrops<0 || s.descentDrops>StairCourse::Count)throw std::runtime_error("Invalid descent edge plan");
        for(float t:s.descentTimes)if(!std::isfinite(t) || t<0 || t>.61f)throw std::runtime_error("Invalid descent edge time");
        if(s.sector< -4 || s.sector>4 || s.sectorGoal< -4 || s.sectorGoal>4 || s.sectorNext< -4 || s.sectorNext>4 || s.turnLatch< -1 || s.turnLatch>1 || s.turnLeg<0 || s.turnLeg>1 || s.kind<0 || s.kind>3 || !std::isfinite(s.heading) || !std::isfinite(s.headingStart) || !std::isfinite(s.headingGoal) || !std::isfinite(s.footStartYaw) || !std::isfinite(s.footGoalYaw) || !std::isfinite(s.stepDuration) || s.stepDuration<0 || s.stepDuration>(travel.terrain?1.2f:StairCourse::StepSeconds)+.0001f || (s.active && (s.stepDuration<.3f || s.elapsed>s.stepDuration+.0001f)) || (s.turnPair && (s.levels[0]!=StairCourse::Count || s.levels[1]!=StairCourse::Count)))throw std::runtime_error("Invalid stair turn plan");
        for(float yaw:s.footYaw)if(!std::isfinite(yaw) || std::abs(yaw)>Pi+.0001f)throw std::runtime_error("Invalid stair shoe heading");
        if(!state.stairs || !s.initialized || s.side<0 || s.side>1 || s.next<0 || s.next>1 || (s.direction!=1 && s.direction!=-1) || s.target<0 || s.target>StairCourse::Count || !std::isfinite(s.elapsed) || s.elapsed<0 || s.elapsed>(travel.terrain?1.2f:StairCourse::StepSeconds) || !std::isfinite(s.clock) || s.clock<0 || !std::isfinite(s.blend) || s.blend<0 || s.blend>1 || !FiniteIk(s.start) || !FiniteIk(s.goal) || !FiniteIk(s.bodyStart) || !FiniteIk(s.bodyGoal))throw std::runtime_error("Invalid manual stair snapshot");
        for(size_t side=0;side<2;++side)if(s.levels[side]<0 || s.levels[side]>StairCourse::Count || !FiniteIk(s.contacts[side]))throw std::runtime_error("Invalid manual stair contact");
    }
    const auto& phase=state.phaseStop;
    if(phase.stage>=State::PhaseStop::WeightShift && !phase.gatherPlanned)throw std::runtime_error("Gather stage requires a plan");
    if(phase.gatherPlanned){
        if(!FiniteIk(phase.gatherOrigin) || !FiniteIk(phase.gatherShift) || !FiniteIk(phase.gatherFinish) || !std::isfinite(phase.gatherDuration) || phase.gatherDuration<.3f || phase.gatherDuration>.85f || phase.gatherSide<0 || phase.gatherSide>1 || phase.gatherLocals.size()!=m_Legs.m_Rig.nodes.size())throw std::runtime_error("Invalid gather plan");
        auto matrixValid=[](const glm::mat4& m){for(int c=0;c<4;++c)for(int r=0;r<4;++r)if(!std::isfinite(m[c][r]))return false;return std::abs(glm::determinant(glm::mat3(m)))>1e-8f;};
        for(const auto& local:phase.gatherLocals)if(!matrixValid(local))throw std::runtime_error("Invalid gather pose");
        for(size_t side=0;side<2;++side)if(!matrixValid(phase.gatherStart[side]) || !matrixValid(phase.gatherGoal[side]) || !FiniteIk(phase.gatherBend[side]))throw std::runtime_error("Invalid gather target");
    }
    if(phase.stage<State::PhaseStop::None || phase.stage>State::PhaseStop::Balance || !std::isfinite(phase.elapsed) || phase.elapsed<0 || !std::isfinite(phase.duration) || phase.duration<.01f || phase.duration>10 || phase.elapsed>std::max({.25f,phase.duration,phase.gatherDuration})+.001f || !std::isfinite(phase.startTime) || !std::isfinite(phase.advance) || phase.advance<0 || !std::isfinite(phase.initialSpeed) || phase.initialSpeed<0 || !std::isfinite(phase.initialBlend) || phase.initialBlend<0 || phase.initialBlend>1 || !std::isfinite(phase.initialYaw) || !std::isfinite(phase.standingTime) || !FiniteIk(phase.origin) || phase.landingSide<0 || phase.landingSide>1 || !std::isfinite(state.stopAnkleLimit) || state.stopAnkleLimit<0 || state.stopAnkleLimit>.15f || !std::isfinite(state.stopJointLimit) || state.stopJointLimit<0 || state.stopJointLimit>25 || (phase.stage!=State::PhaseStop::None && (!state.authored || !state.phaseStopping || state.authoredFootLock || state.loopPreview || state.stairs)))throw std::runtime_error("Invalid phase stop snapshot");
    for(size_t side=0;side<2;++side)if(!FiniteIk(phase.contacts[side].anchor) || (phase.contacts[side].valid && phase.contacts[side].vertex>=m_ShoeVertices[side].size()))throw std::runtime_error("Invalid phase contact snapshot");
    if(phase.stage==State::PhaseStop::Resume){if(phase.resumeLocals.size()!=m_Legs.m_Rig.nodes.size() || phase.resumeMorphs.size()!=m_Legs.m_Rig.nodes.size())throw std::runtime_error("Invalid phase resume snapshot");for(size_t n=0;n<phase.resumeLocals.size();++n){for(int c=0;c<4;++c)for(int r=0;r<4;++r)if(!std::isfinite(phase.resumeLocals[n][c][r]))throw std::runtime_error("Invalid phase resume transform");if(phase.resumeMorphs[n].size()!=m_Legs.m_Rig.nodes[n].morphWeights.size())throw std::runtime_error("Invalid phase resume morphs");for(float value:phase.resumeMorphs[n])if(!std::isfinite(value))throw std::runtime_error("Invalid phase resume weight");}}
    if(state.sourcePreview && (!state.authored || !state.loopPreview || state.stairs || state.authoredFootLock || state.loopStart!=0))throw std::runtime_error("Invalid source preview snapshot");
    const auto& stop=state.stop;
    if(stop.stage<State::StopPlan::None || stop.stage>State::StopPlan::Restarting ||
       !std::isfinite(stop.elapsed) || stop.elapsed<0 || stop.elapsed>stop.landingDuration+ClosingSeconds+SettlingSeconds+.0001f || !std::isfinite(stop.landingDuration) || stop.landingDuration<.22f || stop.landingDuration>.5f ||
       !std::isfinite(stop.initialSpeed) || stop.initialSpeed<0 || !std::isfinite(stop.initialBlend) || stop.initialBlend<0 || stop.initialBlend>1 ||
       !std::isfinite(stop.initialYaw) || !std::isfinite(stop.initialYawRate) || std::abs(stop.initialYawRate)>(travel.enabled?2.401f:1.201f) ||
       stop.swing<0 || stop.swing>1 || !FiniteIk(stop.origin) || !FiniteIk(stop.finish) ||
       (stop.stage!=State::StopPlan::None && (!state.authored || !state.authoredFootLock || state.stairs || state.loopPreview || stop.locals.size()!=m_Legs.m_Rig.nodes.size())))throw std::runtime_error("Invalid stop snapshot");
    auto validMatrix=[](const glm::mat4& matrix){for(int c=0;c<4;++c)for(int r=0;r<4;++r)if(!std::isfinite(matrix[c][r]))return false;return std::abs(glm::determinant(glm::mat3(matrix)))>1e-8f;};
    for(const auto& matrix:stop.locals)if(!validMatrix(matrix))throw std::runtime_error("Invalid stop foot snapshot");
    for(size_t side=0;side<2;++side)if(!validMatrix(stop.start[side]) || !validMatrix(stop.goal[side]))throw std::runtime_error("Invalid stop target snapshot");
    for(const auto bend:stop.bend)if(!FiniteIk(bend) || std::abs(glm::length(bend)-1.f)>.001f)throw std::runtime_error("Invalid stopping knee snapshot");
    const auto& start=state.start;
    if(start.stage<State::StartPlan::None || start.stage>State::StartPlan::Handoff || !std::isfinite(start.elapsed) || start.elapsed<0 ||
       !std::isfinite(start.duration) || start.duration<.5f || start.duration>1.f || start.elapsed>start.duration+StartHandoffSeconds+.0001f ||
       !std::isfinite(start.landingPhase) || start.landingPhase<0 || start.landingPhase>=1 || !std::isfinite(start.initialBlend) || start.initialBlend<0 || start.initialBlend>1 ||
       start.swing<0 || start.swing>1 || !FiniteIk(start.direction) ||
       (start.stage!=State::StartPlan::None && (!state.authored || !state.authoredFootLock || state.stairs || state.loopPreview || stop.stage!=State::StopPlan::None ||
        start.locals.size()!=m_Legs.m_Rig.nodes.size() || start.landingLocals.size()!=m_Legs.m_Rig.nodes.size() || glm::length(start.direction)<.001f || glm::length(start.direction)>1.001f)))throw std::runtime_error("Invalid start snapshot");
    for(const auto& matrix:start.locals)if(!validMatrix(matrix))throw std::runtime_error("Invalid starting shoe snapshot");
    for(const auto& matrix:start.landingLocals)if(!validMatrix(matrix))throw std::runtime_error("Invalid landing shoe snapshot");
    for(size_t side=0;side<2;++side)if(!validMatrix(start.start[side]) || !validMatrix(start.goal[side]))throw std::runtime_error("Invalid start target snapshot");
    for(const auto bend:start.bend)if(!FiniteIk(bend) || std::abs(glm::length(bend)-1.f)>.001f)throw std::runtime_error("Invalid starting knee snapshot");
    if(!std::isfinite(state.stairTime) || state.stairTime<0 || state.stairTime>StairCourse::Duration || (state.stairs && !state.authored))throw std::runtime_error("Invalid stair snapshot");
    if(!FiniteIk(state.position) || !std::isfinite(state.yaw) || !std::isfinite(state.yawRate) || std::abs(state.yawRate)>(travel.enabled?2.401f:1.201f) || !std::isfinite(state.speed) ||
       !std::isfinite(state.walkTime) || state.walkTime<0 || !std::isfinite(state.walkBlend) || state.walkBlend<0 || state.walkBlend>1 ||
       !std::isfinite(state.referenceSpeed) || state.referenceSpeed<.05f || state.referenceSpeed>2 || !std::isfinite(state.blend) || !std::isfinite(state.distance) || state.active< -1 || state.active>1 || state.next<0 || state.next>1)
        throw std::runtime_error("Invalid locomotion snapshot");
    const bool platformOffset=travel.enabled && travel.platform && !state.stairs && std::abs(state.groundOffset-StairCourse::PlatformHeight)<.00001f;
    if(!std::isfinite(state.groundOffset) || (std::abs(state.groundOffset)>.5f && !platformOffset) || (travel.enabled && travel.platform!=platformOffset))throw std::runtime_error("Invalid contact ground snapshot");
    for(const auto window:state.supportWindows){
        if(!std::isfinite(window.x) || !std::isfinite(window.y) || window.x<0 || window.x>=1 || window.y<0 || window.y>=1 || window.x==window.y)throw std::runtime_error("Invalid contact window snapshot");
    }
    for(const auto& foot:state.feet)
        if(!FiniteIk(foot.contact)||!FiniteIk(foot.start)||!FiniteIk(foot.goal)||!std::isfinite(foot.yaw)||
           !std::isfinite(foot.startYaw)||!std::isfinite(foot.goalYaw)||!std::isfinite(foot.elapsed))
            throw std::runtime_error("Invalid locomotion foot snapshot");
    auto idleClip=m_IdleClip,walkClip=m_WalkClip;
    if(state.authored){
        auto find=[&](const char* name){for(size_t i=0;i<m_Legs.m_Rig.clips.size();++i)if(m_Legs.m_Rig.clips[i].name==name)return i;throw std::runtime_error(std::string("Missing locomotion clip: ")+name);};
        idleClip=find("Idle");walkClip=find("walking");
        const auto& clip=m_Legs.m_Rig.clips[walkClip];const float duration=clip.end-clip.start;
        const float end=state.loopEnd<0?duration:state.loopEnd;
        if(state.sourcePreview && end!=duration)throw std::runtime_error("Source preview must cover the full clip");
        if(!std::isfinite(state.loopStart) || !std::isfinite(state.loopEnd) || state.loopStart<0 || end>duration || end-state.loopStart<.019999f || state.walkTime>end-state.loopStart)
            throw std::runtime_error("Invalid walk loop snapshot");
    }
    if(!std::isfinite(state.routeTime) || state.routeTime<0 || state.routeTime>RouteDuration)throw std::runtime_error("Invalid route snapshot");
    if(!std::isfinite(state.lockPelvisY) || std::abs(state.lockPelvisY)>m_Legs.m_Length*.121f)throw std::runtime_error("Invalid lock pelvis snapshot");
    for(size_t side=0;side<2;++side){const auto& lock=state.locks[side];
        if(!FiniteIk(lock.bendDirection) || (lock.bendValid && std::abs(glm::length(lock.bendDirection)-1.f)>.001f) || !std::isfinite(lock.groundLift) || lock.groundLift<0 || lock.groundLift>m_Legs.m_Length*2 || !std::isfinite(lock.heading) || !FiniteIk(lock.anchor) || !std::isfinite(lock.weight) || lock.weight<0 || lock.weight>1 || (lock.valid && lock.vertex>=(state.stairTravel.enabled?m_StairShoeVertices[side]:m_ShoeVertices[side]).size()))throw std::runtime_error("Invalid foot lock snapshot");
    }
    m_IdleClip=idleClip;m_WalkClip=walkClip;m_State=state;if(state.stairs)CalibrateStairArmPhase();Evaluate(true);
    if(travel.enabled && (travel.stage==State::StairTravel::Entry || travel.stage==State::StairTravel::Exit || (travel.terrain && !travel.fromLocals.empty())))ApplyStairTransfer();
}
void CharacterLocomotion::Update(float seconds,glm::vec3 direction,bool ik){
    if(!std::isfinite(seconds) || seconds<0 || !FiniteIk(direction))throw std::runtime_error("Invalid locomotion input");
    if(m_State.stairTravel.enabled){const float total=std::min(seconds,.1f);const int count=std::max(1,int(std::ceil(total*120)));for(int i=0;i<count && total>0;++i)TickStairTravel(total/count,direction);return;}
    if(m_State.stairs){
        if(m_State.manualStairs){const float total=std::min(seconds,.1f);if(total>1e-6f){const int count=std::max(1,int(std::ceil(total*120)));for(int i=0;i<count;++i)TickManualStairs(total/count,direction);}}
        else m_State.stairTime=std::min(StairCourse::Duration,m_State.stairTime+std::min(seconds,.1f));
        EvaluateStairs();return;
    }
    direction.y=0;
    if(glm::length(direction)>1.f)direction=glm::normalize(direction);
    // Bound stalls and integrate at a fixed maximum step; key repeat is irrelevant.
    const float total=std::min(seconds,.1f);
    if(total>1e-6f){
        const int substeps=int(std::ceil(total*120.f));
        for(int i=0;i<substeps;++i)Tick(total/substeps,direction);
    }
    Evaluate(ik);
}
void CharacterLocomotion::Tick(float dt,glm::vec3 direction){
    if(m_State.routeMode){direction=RouteInput(m_State.routeTime+dt*.5);m_State.routeTime=std::min(RouteDuration,m_State.routeTime+dt);}
    m_State.moveRequested=glm::length(direction)>.001f;
    if(m_State.authored && m_State.loopPreview){
        const float duration=LoopEnd()-m_State.loopStart;
        m_State.walkTime=m_State.sourcePreview?std::min(duration,m_State.walkTime+dt):std::fmod(m_State.walkTime+dt,duration);return;
    }
    float input=glm::length(direction);const float oldYaw=m_State.yaw;
    if(TickPhaseStop(dt,direction)){EvaluateAuthored(dt);return;}
    auto& stop=m_State.stop;
    const bool plannedStop=m_State.authored && m_State.authoredFootLock && (!m_State.routeMode || m_State.routeNaturalPace);
    if(plannedStop && input>.001f && m_State.start.stage==State::StartPlan::None && m_State.speed<.001f &&
       (stop.stage==State::StopPlan::Standing || (stop.stage==State::StopPlan::None && m_State.walkBlend<.001f)))BeginStart(direction);
    if(plannedStop && input<=.001f && (stop.stage==State::StopPlan::None || stop.stage==State::StopPlan::Restarting) && (m_State.speed>.02f || m_State.start.stage!=State::StartPlan::None))BeginStop();
    if(plannedStop && input<=.001f && stop.stage!=State::StopPlan::None && stop.stage!=State::StopPlan::Restarting){TickStop(dt);EvaluateAuthored(dt);return;}
    if(stop.stage!=State::StopPlan::None){
        if(stop.stage!=State::StopPlan::Restarting){
            // Resume from the feet actually on screen, rather than discarding
            // a half-completed landing when input returns.
            for(size_t side=0;side<2;++side)stop.goal[side]=m_Legs.m_Last.world[m_Legs.Leg(side).m_Foot];
            stop.bend=CaptureKneeBends();
            for(size_t n=0;n<stop.locals.size();++n){const int p=m_Legs.m_Rig.nodes[n].parent;
                stop.locals[n]=p<0?m_Legs.m_Last.world[n]:glm::inverse(m_Legs.m_Last.world[p])*m_Legs.m_Last.world[n];}
            stop.stage=State::StopPlan::Restarting;stop.elapsed=0;
        }
        stop.elapsed+=dt;
        if(stop.elapsed>=RestartSeconds)stop=State::StopPlan{};
    }
    // Finish the committed first placement before steering the next step.
    // A release still interrupts immediately through the stop planner above.
    if(m_State.start.stage==State::StartPlan::Step){direction=m_State.start.direction;input=glm::length(direction);}
    if(input>.001f){
        const float desired=std::atan2(-direction.z,direction.x);
        if(plannedStop)AdvanceGroundedHeading(m_State.yaw,m_State.yawRate,desired,dt,m_State.stairTravel.enabled);
        else{m_State.yaw=Angle(m_State.yaw+glm::clamp(Angle(desired-m_State.yaw),-1.2f*dt,1.2f*dt));m_State.yawRate=Angle(m_State.yaw-oldYaw)/dt;}
    }else m_State.yawRate=0;
    const float cruise=m_State.authored && (!m_State.routeMode || m_State.routeNaturalPace)?m_State.referenceSpeed:MaxSpeed;
    const float turnScale=m_State.stairTravel.enabled && input>.001f?TravelTurnSpeed(m_State.yaw,direction):1.f;
    const float target=cruise*std::min(input,1.f)*turnScale;
    const float acceleration=cruise*2.f,deceleration=(m_State.routeMode && !m_State.routeNaturalPace) || !m_State.authored?.9f:cruise*(.9f/.35f);
    m_State.speed+=glm::clamp(target-m_State.speed,-deceleration*dt,acceleration*dt);
    const auto forward=glm::vec3(std::cos(m_State.yaw),0,-std::sin(m_State.yaw));
    const auto previous=m_State.position;
    m_State.position+=forward*(m_State.speed*dt);
    if(m_State.stairTravel.enabled)m_State.position=ConstrainTravel(previous,m_State.position);
    const auto attempted=m_State.position;
    const float bound=m_State.stairTravel.enabled?StairCourse::GroundBound:m_State.authored && (!m_State.routeMode || m_State.routeNaturalPace)?6.f:2.f;
    m_State.position.x=glm::clamp(m_State.position.x,-bound,bound);
    m_State.position.z=glm::clamp(m_State.position.z,-bound,bound);
    const float distance=glm::length(m_State.position-previous);
    m_State.distance+=distance;
    if(m_State.position!=attempted && distance<dt*.001f && m_State.speed>.01f)m_State.speed=0;
    if(m_State.authored){
        const float duration=LoopEnd()-m_State.loopStart;
        m_State.walkTime=std::fmod(m_State.walkTime+distance/m_State.referenceSpeed,duration);
        const float targetBlend=m_State.speed>.015f?1.f:0.f;
        m_State.walkBlend+=(targetBlend-m_State.walkBlend)*(1.f-std::exp(-dt*(targetBlend>m_State.walkBlend?10.f:6.f)));
        if(targetBlend==0 && m_State.walkBlend<.0001f)m_State.walkBlend=0;
        if(m_State.phaseStop.stage==State::PhaseStop::Resume)m_State.walkBlend=1;
        auto& start=m_State.start;
        if(start.stage!=State::StartPlan::None){
            start.elapsed=std::min(start.elapsed+dt,start.duration+StartHandoffSeconds);
            if(start.elapsed<start.duration){
                const float phase=start.landingPhase-.25f+.25f*Smooth(start.elapsed/start.duration);
                m_State.walkTime=(phase-std::floor(phase))*duration;
                m_State.walkBlend=glm::mix(start.initialBlend,1.f,Smooth(start.elapsed/start.duration));
            }else{
                if(start.stage==State::StartPlan::Step){
                    start.stage=State::StartPlan::Handoff;
                }
                // First-step phase ends with zero slope. Ramp into normal
                // clip velocity instead of suddenly advancing a full stride.
                const float s=glm::clamp((start.elapsed-start.duration)/StartHandoffSeconds,0.f,1.f);
                const float integral=2.5f*std::pow(s,4)-3.f*std::pow(s,5)+std::pow(s,6);
                m_State.walkTime=std::fmod(start.landingPhase*duration+StartHandoffSeconds*integral*m_State.speed/m_State.referenceSpeed,duration);
                m_State.walkBlend=1;
                if(start.elapsed>=start.duration+StartHandoffSeconds)start=State::StartPlan{};
            }
        }
        if(m_State.authoredFootLock)EvaluateAuthored(dt);
        return;
    }
    if(m_State.active>=0){
        auto& foot=m_State.feet[size_t(m_State.active)];
        foot.elapsed=std::min(foot.elapsed+dt,TotalStepTime());
        const float s=glm::clamp((foot.elapsed-m_Settings.values[PoseSettings::RollTime])/StepDuration,0.f,1.f);
        foot.contact=glm::mix(foot.start,foot.goal,Smooth(s));
        foot.contact.y=m_Legs.GroundHeight()+m_Legs.m_Length*.075f*16.f*s*s*(1-s)*(1-s);
        foot.yaw=Angle(foot.startYaw+Angle(foot.goalYaw-foot.startYaw)*Smooth(s));
        if(foot.elapsed>=TotalStepTime()){
            foot.contact=foot.goal;foot.yaw=foot.goalYaw;
            m_State.next=1-m_State.active;m_State.active=-1;++m_State.steps;
        }
    }
    if(m_State.active<0){
        for(int choice=0;choice<2;++choice){
            const int side=choice==0?m_State.next:1-m_State.next;
            auto& foot=m_State.feet[size_t(side)];
            const auto ideal=Ideal(size_t(side),m_State.position,m_State.yaw);
            if(glm::length(ideal-foot.contact)<.035f && std::abs(Angle(m_State.yaw-foot.yaw))<.10f)continue;
            foot.start=foot.contact;foot.startYaw=foot.yaw;foot.elapsed=0;
            const float angular=Angle(m_State.yaw-oldYaw)/dt;
            foot.goalYaw=Angle(m_State.yaw+angular*.18f);
            foot.goal=Ideal(size_t(side),m_State.position+forward*(m_State.speed*.28f),foot.goalYaw);
            m_State.active=side;break;
        }
    }
    const float activity=glm::clamp(m_State.speed/MaxSpeed+(m_State.active>=0?.2f:0.f),0.f,1.f);
    m_State.blend+=(activity-m_State.blend)*(1.f-std::exp(-dt*8.f));
}
CharacterLocomotion::FootPose CharacterLocomotion::SampleFoot(size_t side) const{
    const auto& foot=m_State.feet[side];const auto& leg=m_Legs.Leg(side);
    FootPose result;result.pivot=leg.m_BaseContact;result.contact=foot.contact;result.rotation=Heading(foot.yaw);
    if(m_State.active!=int(side))return result;
    const float duration=m_Settings.values[PoseSettings::RollTime];
    const float toe=duration>0?glm::radians(m_Settings.values[PoseSettings::Toe]):0;
    const float heel=duration>0?glm::radians(m_Settings.values[PoseSettings::Heel]):0;
    const auto axis=glm::normalize(glm::cross(leg.m_Forward,glm::vec3(0,1,0)));
    const auto rotation=[&](float yaw,float pitch){return Heading(yaw)*glm::rotate(glm::mat4(1),pitch,axis);};
    if(duration>0 && foot.elapsed<duration){
        result.phase=FootPhase::ToeOff;result.pivot=leg.m_ToeBase;
        result.pitch=-toe*Smooth(glm::clamp(foot.elapsed/duration,0.f,1.f));
        result.rotation=rotation(foot.startYaw,result.pitch);
        result.contact=foot.start+glm::mat3(Heading(foot.startYaw))*(leg.m_ToeBase-leg.m_BaseContact);
    }else if(foot.elapsed<duration+StepDuration){
        result.phase=FootPhase::Swing;
        const float s=glm::clamp((foot.elapsed-duration)/StepDuration,0.f,1.f),weight=Smooth(s);
        const auto startRotation=rotation(foot.startYaw,-toe),endRotation=rotation(foot.goalYaw,heel);
        const auto start=foot.start+glm::mat3(Heading(foot.startYaw))*(leg.m_ToeBase-leg.m_BaseContact)+glm::mat3(startRotation)*(leg.m_BaseContact-leg.m_ToeBase);
        const auto end=foot.goal+glm::mat3(Heading(foot.goalYaw))*(leg.m_HeelBase-leg.m_BaseContact)+glm::mat3(endRotation)*(leg.m_BaseContact-leg.m_HeelBase);
        result.contact=glm::mix(start,end,weight)+glm::vec3(0,leg.m_Length*.075f*16.f*s*s*(1-s)*(1-s),0);
        result.pitch=glm::mix(-toe,heel,weight);
        result.rotation=rotation(Angle(foot.startYaw+Angle(foot.goalYaw-foot.startYaw)*weight),result.pitch);
    }else if(duration>0){
        result.phase=FootPhase::HeelStrike;result.pivot=leg.m_HeelBase;
        const float s=glm::clamp((foot.elapsed-duration-StepDuration)/duration,0.f,1.f);
        result.pitch=heel*(1-Smooth(s));result.rotation=rotation(foot.goalYaw,result.pitch);
        result.contact=foot.goal+glm::mat3(Heading(foot.goalYaw))*(leg.m_HeelBase-leg.m_BaseContact);
    }else{
        result.contact=foot.goal;result.rotation=Heading(foot.goalYaw);
    }
    return result;
}
void CharacterLocomotion::Evaluate(bool ik){
    if(m_State.stairs){EvaluateStairs();return;}
    if(m_State.authored){EvaluateAuthored();return;}
    const auto previousWorld=m_Legs.m_Last.world;
    auto pose=m_Legs.m_Base;
    const auto frame=Frame(m_State.position,m_State.yaw),heading=Heading(m_State.yaw);
    for(auto& world:pose.world)world=frame*world;
    float lift=0;m_ArmSwing=0;
    if(m_State.active>=0){
        const float s=glm::clamp(m_State.feet[size_t(m_State.active)].elapsed/TotalStepTime(),0.f,1.f);
        lift=16.f*s*s*(1-s)*(1-s);
        m_ArmSwing=std::sin(Pi*s)*(m_State.active==0?1.f:-1.f);
    }
    const auto lateral=glm::normalize(glm::mat3(heading)*(m_Legs.m_Other->m_BaseContact-m_Legs.m_BaseContact));
    m_Diagnostics=Diagnostics{};
    auto pelvis=lateral*(m_Legs.m_Length*m_Settings.values[PoseSettings::Support]*lift*(m_State.active==0?1.f:-1.f));
    pelvis+=glm::mat3(heading)*m_BaseForward*(m_BaseForeAft+m_Legs.m_Length*m_Settings.values[PoseSettings::HipForward]);
    pelvis.y=-m_Legs.m_Length*(m_Settings.values[PoseSettings::Drop]+.007f*lift);
    const float requestedY=pelvis.y;
    const std::array<FootPose,2> feet={SampleFoot(0),SampleFoot(1)};
    float allowedY=std::numeric_limits<float>::max();
    // Lower hips when needed to keep both fixed support anchors reachable.
    for(size_t i=0;i<2 && m_Settings.autoReach;++i){
        const auto& leg=m_Legs.Leg(i);
        const auto ankle=feet[i].contact-glm::mat3(feet[i].rotation)*(feet[i].pivot-glm::vec3(leg.m_Base.world[leg.m_Foot][3]));
        const auto hip=glm::vec3(pose.world[leg.m_Hip][3])+glm::vec3(pelvis.x,0,pelvis.z);
        const auto delta=ankle-hip;
        // Near-straight at rest; leave slightly more room during locomotion.
        // Avoid exact full extension, where the knee bend plane is singular.
        const float radius=leg.m_Length*glm::mix(.998f,.992f,glm::clamp(m_State.blend,0.f,1.f));
        const float height=std::sqrt(std::max(.01f,radius*radius-delta.x*delta.x-delta.z*delta.z));
        allowedY=std::min(allowedY,ankle.y+height-hip.y);
    }
    if(m_Settings.autoReach){
        // Narrowing an imported bent-leg pose can require raising, not only
        // lowering, the hips. Blend toward a neutral near-straight idle height.
        const float idleWeight=1.f-glm::clamp(m_State.blend,0.f,1.f);
        pelvis.y=std::min(requestedY+allowedY*idleWeight,allowedY);
    }
    pelvis.y=std::max(pelvis.y,-m_Legs.m_Length*.18f);
    m_Diagnostics.automaticDrop=ik?std::max(0.f,requestedY-pelvis.y):0.f;
    m_Diagnostics.automaticHeight=ik?pelvis.y-requestedY:0.f;
    m_Legs.m_RootOffset=m_State.position;m_Legs.m_PelvisOffset=ik?pelvis:glm::vec3(0);
    if(ik){
        m_Legs.TransformSubtree(pose,m_Legs.m_Pelvis,glm::translate(glm::mat4(1),pelvis));
        const glm::vec3 pivot(pose.world[m_Legs.m_Pelvis][3]);
        const auto sagittal=glm::normalize(glm::cross(glm::vec3(0,1,0),glm::mat3(heading)*m_BaseForward));
        const auto rotation=glm::rotate(glm::mat4(1),m_BaseTilt+glm::radians(m_Settings.values[PoseSettings::RestTilt]),sagittal);
        m_Legs.TransformSubtree(pose,m_Legs.m_Spine,glm::translate(glm::mat4(1),pivot)*rotation*glm::translate(glm::mat4(1),-pivot));
        m_Legs.AnimateUpperBody(pose,heading,m_ArmSwing,m_State.blend,
            glm::radians(m_Settings.values[PoseSettings::Lean]),glm::radians(m_Settings.values[PoseSettings::Arm]),glm::radians(m_Settings.values[PoseSettings::Elbow]));
    }
    for(size_t i=0;i<2;++i){
        auto& leg=i==0?m_Legs:*m_Legs.m_Other;
        leg.SolveContact(pose,feet[i].contact,m_Settings.values[PoseSettings::Knee],feet[i].phase!=FootPhase::Swing,ik,heading,feet[i].rotation,&feet[i].pivot);
        m_Diagnostics.reach[i]=glm::length(leg.m_Target-glm::vec3(pose.world[leg.m_Hip][3]))/leg.m_Length;
        m_Diagnostics.phase[i]=feet[i].phase;m_Diagnostics.pitch[i]=glm::degrees(feet[i].pitch);
        const glm::vec3 hipPoint(pose.world[leg.m_Hip][3]),kneePoint(pose.world[leg.m_Knee][3]),anklePoint(pose.world[leg.m_Foot][3]);
        const float cosine=glm::clamp(glm::dot(glm::normalize(hipPoint-kneePoint),glm::normalize(anklePoint-kneePoint)),-1.f,1.f);
        m_Diagnostics.kneeFlex[i]=180.f-glm::degrees(std::acos(cosine));
    }
    m_Legs.m_Rig.RefreshPalettes(pose);
    for(size_t i=0;i<pose.world.size();++i)if(pose.world[i]!=previousWorld[i]){
        m_State.poseRevision=(m_State.poseRevision+1)&0xffffffu;break;
    }
    m_Legs.m_Last=pose;m_Legs.m_Other->m_Last=pose;
    const auto forward=glm::mat3(heading)*m_BaseForward;
    const auto center=(m_Legs.HeelPosition()+m_Legs.ToePosition()+m_Legs.m_Other->HeelPosition()+m_Legs.m_Other->ToePosition())*.25f;
    const glm::vec3 hip(pose.world[m_Legs.m_Pelvis][3]);
    const auto axis=glm::vec3(pose.world[m_ReferenceTop][3])-hip;
    m_Diagnostics.bodyForeAft=glm::dot(hip-center,forward);
    m_Diagnostics.bodyTilt=glm::degrees(std::atan2(glm::dot(axis,forward),axis.y));
    m_Diagnostics.stanceWidth=std::abs(glm::dot(m_Legs.ContactPosition()-m_Legs.m_Other->ContactPosition(),lateral));
    for(size_t i=0;i<2;++i)m_Diagnostics.clearance[i]=m_Legs.Leg(i).LowestFootHeight()-m_Legs.GroundHeight();
    m_Diagnostics.contactError=std::max(glm::length(m_Legs.ContactPosition()-m_Legs.ContactTarget()),glm::length(m_Legs.m_Other->ContactPosition()-m_Legs.m_Other->ContactTarget()));
    m_Diagnostics.clamped=m_Legs.Clamped();
}

void CharacterLocomotion::SetAuthoredWalking(bool enabled){
    if(m_State.stairTravel.enabled)m_State.groundOffset=0;
    m_State.stairTravel={};
    if(enabled){
        auto find=[&](const char* name){for(size_t i=0;i<m_Legs.m_Rig.clips.size();++i)if(m_Legs.m_Rig.clips[i].name==name)return i;throw std::runtime_error(std::string("Missing locomotion clip: ")+name);};
        m_IdleClip=find("Idle");m_WalkClip=find("walking");
        const auto& clip=m_Legs.m_Rig.clips[m_WalkClip];
        if(clip.end<=clip.start)throw std::runtime_error("Walking clip must have a positive duration");
    }
    if(m_State.authored==enabled)return;
    m_State.stairs=false;m_State.authored=enabled;m_State.loopPreview=false;m_State.sourcePreview=false;m_State.authoredFootLock=false;Reset();
    if(enabled && m_State.autoStride)CalibrateWalkStride();
}
void CharacterLocomotion::SetReferenceSpeed(float speed){
    if(!std::isfinite(speed) || speed<.05f || speed>2)throw std::runtime_error("Invalid walk reference speed");
    m_State.referenceSpeed=speed;m_State.autoStride=false;
}
std::array<glm::vec3,2> CharacterLocomotion::CaptureKneeBends() const{
    std::array<glm::vec3,2> result;
    for(size_t side=0;side<2;++side){const auto& leg=m_Legs.Leg(side);
        const auto hip=glm::vec3(m_Legs.m_Last.world[leg.m_Hip][3]),knee=glm::vec3(m_Legs.m_Last.world[leg.m_Knee][3]);
        const auto axis=glm::normalize(glm::vec3(m_Legs.m_Last.world[leg.m_Foot][3])-hip);auto bend=knee-hip-axis*glm::dot(knee-hip,axis);
        if(glm::length(bend)<1e-5f)bend=glm::vec3(std::cos(m_State.yaw),0,-std::sin(m_State.yaw));
        result[side]=glm::normalize(bend);
    }
    return result;
}
void CharacterLocomotion::ComposeLegLocals(RigPose& pose,const RigPose& source) const{
    // Keep the authored torso/Idle expression, but use a compatible stance
    // below each hip. Source and target may have different root transforms.
    std::function<void(int)> compose=[&](int node){
        const int parent=m_Legs.m_Rig.nodes[node].parent;
        pose.world[node]=pose.world[parent]*glm::inverse(source.world[parent])*source.world[node];
        for(size_t child=0;child<m_Legs.m_Rig.nodes.size();++child)
            if(m_Legs.m_Rig.nodes[child].parent==node)compose(int(child));
    };
    for(size_t side=0;side<2;++side)compose(m_Legs.Leg(side).m_Hip);
}
RigPose CharacterLocomotion::GroundedIdlePose() const{
    auto pose=m_Legs.m_Rig.Sample(m_IdleClip,0);
    // final.glb's walking frame zero is a two-foot standing pose; Idle has
    // splayed legs about twice as wide as the walking cycle. Do not force
    // every start/stop to shuffle between those incompatible stances.
    ComposeLegLocals(pose,m_Legs.m_Rig.Sample(m_WalkClip,0,false));
    m_Legs.m_Rig.RefreshPalettes(pose);return pose;
}
void CharacterLocomotion::BeginStart(glm::vec3 direction){
    auto& start=m_State.start;start=State::StartPlan{};start.stage=State::StartPlan::Step;
    start.direction=direction;start.initialBlend=m_State.walkBlend;
    start.duration=glm::clamp(.5f/std::sqrt(glm::length(direction)),.5f,1.f);
    const auto forward=glm::normalize(direction);
    for(size_t side=0;side<2;++side)start.start[side]=m_Legs.m_Last.world[m_Legs.Leg(side).m_Foot];
    start.bend=CaptureKneeBends();
    const float separation=glm::dot(glm::vec3(start.start[0][3]-start.start[1][3]),forward);
    start.swing=std::abs(separation)>.03f?(separation<0?0:1):m_State.next;
    m_State.next=1-start.swing;
    start.landingPhase=std::fmod(m_State.supportWindows[start.swing].x+.04f,1.f);
    // Predict using the same bounded acceleration and steering as Tick. The
    // first placement remains a fixed world-space goal throughout the swing.
    auto position=m_State.position;float speed=m_State.speed,yaw=m_State.yaw,rate=m_State.yawRate;
    const int steps=int(std::ceil(start.duration*120));const float dt=start.duration/steps;
    const float desired=std::atan2(-direction.z,direction.x),cruise=m_State.referenceSpeed*glm::length(direction);
    for(int i=0;i<steps;++i){
        AdvanceGroundedHeading(yaw,rate,desired,dt,m_State.stairTravel.enabled);
        const float target=cruise*(m_State.stairTravel.enabled?TravelTurnSpeed(yaw,direction):1.f);
        speed+=glm::clamp(target-speed,-m_State.referenceSpeed*2.f*dt,m_State.referenceSpeed*2.f*dt);
        position+=glm::vec3(std::cos(yaw),0,-std::sin(yaw))*(speed*dt);
        if(m_State.stairTravel.enabled)position=ConstrainTravel(m_State.position,position);
        const float bound=m_State.stairTravel.enabled?StairCourse::GroundBound:6.f;
        position.x=glm::clamp(position.x,-bound,bound);position.z=glm::clamp(position.z,-bound,bound);
    }
    auto landing=m_Legs.m_Rig.Sample(m_WalkClip,m_State.loopStart+start.landingPhase*(LoopEnd()-m_State.loopStart),false);
    const auto frame=Frame(position,yaw+std::atan2(m_BaseForward.z,m_BaseForward.x));
    for(auto& world:landing.world)world=frame*world;
    m_Legs.m_Rig.RefreshPalettes(landing);
    for(size_t side=0;side<2;++side){start.goal[side]=landing.world[m_Legs.Leg(side).m_Foot];start.goal[side][3].y+=ContactGround()-ShoeMinimum(landing,side);}
    start.locals.resize(landing.world.size());start.landingLocals.resize(landing.world.size());
    for(size_t n=0;n<landing.world.size();++n){const int p=m_Legs.m_Rig.nodes[n].parent;
        start.locals[n]=p<0?m_Legs.m_Last.world[n]:glm::inverse(m_Legs.m_Last.world[p])*m_Legs.m_Last.world[n];
        start.landingLocals[n]=p<0?landing.world[n]:glm::inverse(landing.world[p])*landing.world[n];
    }
    m_State.stop=State::StopPlan{};ClearFootLocks();
}
void CharacterLocomotion::ApplyStart(RigPose& pose){
    const auto& start=m_State.start;if(start.stage==State::StartPlan::None)return;
    const auto incoming=pose.world;std::array<glm::mat4,2> targets;
    const bool handoff=start.stage==State::StartPlan::Handoff;
    const float phase=glm::clamp(start.elapsed/start.duration,0.f,1.f);
    const float handoffWeight=Smooth(glm::clamp((start.elapsed-start.duration)/StartHandoffSeconds,0.f,1.f));
    for(size_t side=0;side<2;++side){const auto& leg=m_Legs.Leg(side);const bool swing=int(side)==start.swing;
        const auto fixed=swing?start.goal[side]:start.start[side];
        targets[side]=handoff?MixTransform(fixed,incoming[leg.m_Foot],handoffWeight):MixTransform(start.start[side],swing?start.goal[side]:start.start[side],Smooth(phase));
        if(!handoff && swing)targets[side][3].y+=.09f*16.f*phase*phase*(1-phase)*(1-phase);
        std::function<void(int)> compose=[&](int parent){
            for(size_t child=0;child<m_Legs.m_Rig.nodes.size();++child)if(m_Legs.m_Rig.nodes[child].parent==parent){
                const auto fixedLocal=swing?start.landingLocals[child]:start.locals[child];
                const auto desired=glm::inverse(incoming[parent])*incoming[child];
                const auto local=handoff?MixTransform(fixedLocal,desired,handoffWeight):MixTransform(start.locals[child],fixedLocal,Smooth(phase));
                pose.world[child]=pose.world[parent]*local;compose(child);
            }
        };compose(leg.m_Foot);
    }
    const float reachScale=handoff?.995f:glm::mix(1.f,.995f,Smooth(glm::clamp(start.elapsed/.2f,0.f,1.f)));
    SolveTransitionFeet(pose,targets,reachScale,&start.bend,Smooth(glm::clamp(start.elapsed/.2f,0.f,1.f)));
}
void CharacterLocomotion::BeginStop(){
    auto& stop=m_State.stop;stop=State::StopPlan{};stop.stage=State::StopPlan::Landing;
    stop.bend=CaptureKneeBends();
    stop.origin=m_State.position;stop.initialSpeed=m_State.speed;stop.initialBlend=m_State.walkBlend;
    stop.initialYaw=m_State.yaw;stop.initialYawRate=m_State.yawRate;
    // Pick the foot whose next support-window entrance is nearest. In a
    // double-support overlap this avoids lifting the newly landed front foot.
    float remaining=2;
    for(size_t side=0;side<2;++side){
        const float until=std::fmod(m_State.supportWindows[side].x-WalkPhase()+1.f,1.f);
        if(until<remaining){remaining=until;stop.swing=int(side);}
        stop.start[side]=m_Legs.m_Last.world[m_Legs.Leg(side).m_Foot];
    }
    stop.landingDuration=glm::clamp(remaining*(LoopEnd()-m_State.loopStart)*m_State.referenceSpeed/std::max(.15f,m_State.speed),.22f,.5f);
    if(m_State.start.stage==State::StartPlan::Step){stop.swing=m_State.start.swing;stop.landingDuration=glm::clamp(m_State.start.duration-m_State.start.elapsed,.22f,.5f);}
    m_State.start=State::StartPlan{};
    const auto forward=glm::vec3(std::cos(m_State.yaw),0,-std::sin(m_State.yaw));
    const float gatherSpeed=stop.initialSpeed*StopGatherSpeed;
    stop.finish=stop.origin+forward*((stop.initialSpeed+gatherSpeed)*stop.landingDuration*.5f+gatherSpeed*ClosingSeconds*.5f);
    const float bound=m_State.stairTravel.enabled?StairCourse::GroundBound:6.f;
    stop.finish.x=glm::clamp(stop.finish.x,-bound,bound);stop.finish.z=glm::clamp(stop.finish.z,-bound,bound);
    if(m_State.stairTravel.enabled)stop.finish=ConstrainTravel(stop.origin,stop.finish);
    auto idle=GroundedIdlePose();
    const float turnTime=std::abs(stop.initialYawRate)/SteeringAcceleration(m_State.stairTravel.enabled);
    const float finishYaw=Angle(stop.initialYaw+stop.initialYawRate*turnTime*.5f);
    const auto frame=Frame(stop.finish,finishYaw+std::atan2(m_BaseForward.z,m_BaseForward.x));
    for(auto& world:idle.world)world=frame*world;
    m_Legs.m_Rig.RefreshPalettes(idle);
    for(size_t side=0;side<2;++side){
        stop.goal[side]=idle.world[m_Legs.Leg(side).m_Foot];
        stop.goal[side][3].y+=ContactGround()-ShoeMinimum(idle,side);
    }
    stop.locals.resize(m_Legs.m_Rig.nodes.size());
    for(size_t n=0;n<stop.locals.size();++n){const int p=m_Legs.m_Rig.nodes[n].parent;
        stop.locals[n]=p<0?m_Legs.m_Last.world[n]:glm::inverse(m_Legs.m_Last.world[p])*m_Legs.m_Last.world[n];
    }
    ++m_State.stopReleases;ClearFootLocks();
}
void CharacterLocomotion::TickStop(float dt){
    auto& stop=m_State.stop;const auto prior=m_State.position;
    stop.elapsed=std::min(stop.elapsed+dt,stop.landingDuration+ClosingSeconds+SettlingSeconds);
    const float turnTime=std::abs(stop.initialYawRate)/SteeringAcceleration(m_State.stairTravel.enabled);
    const float turnPhase=turnTime>1e-6f?std::min(1.f,stop.elapsed/turnTime):1.f;
    m_State.yaw=Angle(stop.initialYaw+stop.initialYawRate*turnTime*(turnPhase-.5f*turnPhase*turnPhase));
    m_State.yawRate=stop.initialYawRate*(1-turnPhase);
    const float s=std::min(1.f,stop.elapsed/stop.landingDuration);
    // Retain a small forward drift through the gathering step instead of
    // freezing the body while the second foot still moves. Both speed
    // segments have zero endpoint slope and an exact integrated distance.
    const float gatherSpeed=stop.initialSpeed*StopGatherSpeed;
    const float q=glm::clamp((stop.elapsed-stop.landingDuration)/ClosingSeconds,0.f,1.f);
    const float first=stop.initialSpeed*stop.landingDuration*IntegratedEaseOut(s)+gatherSpeed*stop.landingDuration*(s-IntegratedEaseOut(s));
    const float second=gatherSpeed*ClosingSeconds*IntegratedEaseOut(q);
    const float total=(stop.initialSpeed+gatherSpeed)*stop.landingDuration*.5f+gatherSpeed*ClosingSeconds*.5f;
    m_State.position=glm::mix(stop.origin,stop.finish,total>1e-7f?std::clamp((first+second)/total,0.f,1.f):1.f);
    m_State.speed=stop.elapsed<stop.landingDuration?glm::mix(stop.initialSpeed,gatherSpeed,Smooth(s)):gatherSpeed*(1-Smooth(q));
    const float distance=glm::length(m_State.position-prior);m_State.distance+=distance;
    m_State.walkTime=std::fmod(m_State.walkTime+distance/m_State.referenceSpeed,LoopEnd()-m_State.loopStart);
    const float feetDone=stop.landingDuration+ClosingSeconds;
    // Keep walking weight until the feet land; only then enter idle.
    m_State.walkBlend=stop.initialBlend*(1-Smooth(glm::clamp((stop.elapsed-feetDone)/SettlingSeconds,0.f,1.f)));
    stop.stage=stop.elapsed<stop.landingDuration?State::StopPlan::Landing:
        stop.elapsed<feetDone?State::StopPlan::Closing:
        stop.elapsed<feetDone+SettlingSeconds?State::StopPlan::Settling:State::StopPlan::Standing;
}
void CharacterLocomotion::ApplyStop(RigPose& pose){
    const auto& stop=m_State.stop;if(stop.stage==State::StopPlan::None)return;
    const bool restarting=stop.stage==State::StopPlan::Restarting;
    auto idle=GroundedIdlePose();
    const auto incoming=pose.world;
    if(!restarting){
        // Transfer the pelvis toward the foot carrying the next placement.
        // Both shoe targets remain fixed independently of this body motion.
        const bool first=stop.elapsed<stop.landingDuration;
        const float phase=glm::clamp(first?stop.elapsed/stop.landingDuration:(stop.elapsed-stop.landingDuration)/ClosingSeconds,0.f,1.f);
        const int support=first?1-stop.swing:stop.swing;
        const float shift=.035f*(support==0?-1.f:1.f)*16.f*phase*phase*(1-phase)*(1-phase);
        const auto lateral=glm::vec3(std::sin(m_State.yaw),0,std::cos(m_State.yaw));
        m_Legs.TransformSubtree(pose,m_Legs.m_Pelvis,glm::translate(glm::mat4(1),lateral*shift));
    }
    std::array<glm::mat4,2> targets;
    for(size_t side=0;side<2;++side){
        const auto& leg=m_Legs.Leg(side);
        const float begin=int(side)==stop.swing?0.f:stop.landingDuration;
        const float duration=int(side)==stop.swing?stop.landingDuration:ClosingSeconds;
        const float phase=glm::clamp((stop.elapsed-begin)/duration,0.f,1.f),weight=Smooth(phase);
        targets[side]=restarting?MixTransform(stop.goal[side],pose.world[leg.m_Foot],Smooth(glm::clamp(stop.elapsed/RestartSeconds,0.f,1.f))):MixTransform(stop.start[side],stop.goal[side],weight);
        if(!restarting){
            const float travel=glm::length(glm::vec3(stop.goal[side][3]-stop.start[side][3]));
            targets[side][3].y+=std::min(.10f,travel*.3f)*16.f*phase*phase*(1-phase)*(1-phase);
        }
        // Freeze support toes as well as the ankle. On restart, blend the
        // captured shoe hierarchy back to incoming animation without a pop.
        const auto& source=restarting?incoming:idle.world;
        const float localWeight=restarting?Smooth(glm::clamp(stop.elapsed/RestartSeconds,0.f,1.f)):weight;
        std::function<void(int)> compose=[&](int parent){
            for(size_t child=0;child<m_Legs.m_Rig.nodes.size();++child)if(m_Legs.m_Rig.nodes[child].parent==parent){
                const auto desired=glm::inverse(source[parent])*source[child];
                pose.world[child]=pose.world[parent]*MixTransform(stop.locals[child],desired,localWeight);compose(child);
            }
        };compose(leg.m_Foot);
    }
    const float poleWeight=Smooth(glm::clamp(stop.elapsed/.2f,0.f,1.f));
    const float reachScale=restarting?glm::mix(.995f,1.f,Smooth(glm::clamp(stop.elapsed/RestartSeconds,0.f,1.f))):glm::mix(1.f,.995f,poleWeight);
    SolveTransitionFeet(pose,targets,reachScale,&stop.bend,poleWeight);
}
void CharacterLocomotion::SolveTransitionFeet(RigPose& pose,std::array<glm::mat4,2> targets,float reachScale,const std::array<glm::vec3,2>* initialBend,float poleWeight){
    m_Legs.m_Rig.RefreshPalettes(pose);
    float drop=0;
    for(size_t side=0;side<2;++side){const auto& leg=m_Legs.Leg(side);
        const auto hip=glm::vec3(pose.world[leg.m_Hip][3]),delta=glm::vec3(targets[side][3])-hip;
        const float radius=leg.m_Length*reachScale;
        drop=std::min(drop,targets[side][3].y+std::sqrt(std::max(0.f,radius*radius-delta.x*delta.x-delta.z*delta.z))-hip.y);
    }
    drop=std::max(drop,-m_Legs.m_Length*.12f);
    if(drop<0)m_Legs.TransformSubtree(pose,m_Legs.m_Pelvis,glm::translate(glm::mat4(1),{0,drop,0}));
    const auto forward=glm::vec3(std::cos(m_State.yaw),0,-std::sin(m_State.yaw));
    for(size_t side=0;side<2;++side){auto& leg=side==0?m_Legs:*m_Legs.m_Other;
        const auto hip=glm::vec3(pose.world[leg.m_Hip][3]);auto bend=forward;
        if(initialBend && poleWeight<1){
            const auto axis=glm::normalize(glm::vec3(targets[side][3])-hip);
            auto from=(*initialBend)[side]-axis*glm::dot((*initialBend)[side],axis);
            auto to=forward-axis*glm::dot(forward,axis);
            if(glm::length(from)>1e-5f && glm::length(to)>1e-5f){
                from=glm::normalize(from);to=glm::normalize(to);
                const float angle=std::atan2(glm::dot(axis,glm::cross(from,to)),glm::clamp(glm::dot(from,to),-1.f,1.f));
                bend=from*std::cos(angle*poleWeight)+glm::cross(axis,from)*std::sin(angle*poleWeight);
            }
        }
        const auto pole=hip+bend*leg.m_Length;
        leg.SolveAuthored(pose,glm::vec3(targets[side][3]),targets[side],&pole);
        m_Legs.m_Rig.RefreshPalettes(pose);
        const float lift=std::max(0.f,ContactGround()-ShoeMinimum(pose,side));
        if(lift>0){targets[side][3].y+=lift;leg.SolveAuthored(pose,glm::vec3(targets[side][3]),targets[side],&pole);}
    }
    m_Legs.m_Rig.RefreshPalettes(pose);
}
void CharacterLocomotion::EvaluateAuthored(float dt){
    const auto previous=m_Legs.m_Last.world;
    auto pose=PhaseStopPose();
    if(m_State.authoredFootLock && !m_State.loopPreview && (!m_State.routeMode || m_State.routeNaturalPace) && m_State.walkBlend<1.f){
        const auto legs=m_Legs.m_Rig.Blend(m_WalkClip,0,m_WalkClip,m_State.loopStart+m_State.walkTime,m_State.walkBlend,false);
        ComposeLegLocals(pose,legs);
    }
    const auto frame=Frame(m_State.position,m_State.yaw+std::atan2(m_BaseForward.z,m_BaseForward.x));
    for(auto& world:pose.world)world=frame*world;
    m_Legs.m_Rig.RefreshPalettes(pose);
    ApplyPhaseContacts(pose);
    ApplyAuthoredLocks(pose,dt);
    ApplyStop(pose);
    ApplyStart(pose);
    if(m_State.stairTravel.enabled){
        // The course includes calf-weighted shoe vertices. Recheck their
        // deformed positions after all start/stop and contact corrections.
        for(size_t side=0;side<2;++side){auto& leg=side==0?m_Legs:*m_Legs.m_Other;
            for(int iteration=0;iteration<(m_State.stairTravel.platform?8:6);++iteration){m_Legs.m_Rig.RefreshPalettes(pose);
                glm::vec3 correction(0);correction.y=std::max(0.f,ContactGround()-ShoeMinimum(pose,side));
                if(m_State.stairTravel.platform){glm::vec3 low(1e9f),high(-1e9f);
                    for(size_t v=0;v<ShoeVertices(side).size();++v){const auto p=ShoeVertexPoint(pose,side,v);low=glm::min(low,p);high=glm::max(high,p);}
                    correction.x=std::max(0.f,StairCourse::TopStart+.025f-low.x)+std::min(0.f,StairCourse::TopEnd-.025f-high.x);
                    correction.z=std::max(0.f,-StairCourse::HalfWidth+.025f-low.z)+std::min(0.f,StairCourse::HalfWidth-.025f-high.z);
                }
                if(glm::length(correction)<.000001f)break;
                auto target=pose.world[leg.m_Foot];target[3]+=glm::vec4(correction,0);if(correction.y>0)target[3].y+=.000001f;
                const auto pole=glm::vec3(pose.world[leg.m_Knee][3]);leg.SolveAuthored(pose,glm::vec3(target[3]),target,&pole);
            }
        }
        m_Legs.m_Rig.RefreshPalettes(pose);
    }
    for(size_t i=0;i<pose.world.size();++i)if(pose.world[i]!=previous[i]){m_State.poseRevision=(m_State.poseRevision+1)&0xffffffu;break;}
    m_Legs.m_RootOffset=m_State.position;m_Legs.m_PelvisOffset={};
    MeasureTravelSurface(pose);
    m_Legs.m_Last=pose;m_Legs.m_Other->m_Last=pose;
    m_Diagnostics=Diagnostics{};
}

float CharacterLocomotion::WalkDuration() const{
    const auto& clip=m_Legs.m_Rig.clips.at(m_WalkClip);return clip.end-clip.start;
}
void CharacterLocomotion::SetLoopRange(float start,float end){
    if(!m_State.authored || !std::isfinite(start) || !std::isfinite(end) || start<0 || end>WalkDuration() || end-start<.019999f)
        throw std::runtime_error("Invalid walk loop range");
    m_State.phaseStop={};m_State.contactLabels=false;m_State.authoredFootLock=false;m_State.stop=State::StopPlan{};m_State.start=State::StartPlan{};ClearFootLocks();
    m_State.loopStart=start;m_State.loopEnd=end;m_State.walkTime=0;
    m_State.sourcePreview=false;
    if(m_State.autoStride)CalibrateWalkStride();
    Evaluate(true);
}
void CharacterLocomotion::SetLoopPreview(bool enabled){
    if(!m_State.authored)throw std::runtime_error("Loop preview requires authored walking");
    if(m_State.loopPreview==enabled)return;
    m_State.loopPreview=enabled;m_State.sourcePreview=false;Reset();
}
void CharacterLocomotion::StartSourcePreview(){
    SetAuthoredWalking(true);m_State.stairs=false;
    m_State.loopStart=0;m_State.loopEnd=WalkDuration();m_State.loopPreview=true;m_State.sourcePreview=true;
    m_State.phaseStopping=false;m_State.authoredFootLock=false;m_State.contactLabels=false;Reset();
}
void CharacterLocomotion::SeekWalk(float time){
    if(!m_State.loopPreview || !std::isfinite(time) || time<m_State.loopStart || time>LoopEnd())throw std::runtime_error("Invalid loop seek");
    m_State.walkTime=time-m_State.loopStart;Evaluate(true);
}
const std::vector<CharacterLocomotion::WalkSample>& CharacterLocomotion::WalkTrajectory(int intervals) const{
    if(!m_State.authored || intervals<1 || intervals>1000)throw std::runtime_error("Invalid walk trajectory request");
    if(m_TrackStart==m_State.loopStart && m_TrackEnd==LoopEnd() && m_TrackIntervals==intervals)return m_WalkTrajectory;
    std::vector<WalkSample> samples;
    for(int n=0;n<=intervals;++n){
        WalkSample sample;sample.time=glm::mix(m_State.loopStart,LoopEnd(),float(n)/intervals);
        const auto pose=m_Legs.m_Rig.Sample(m_WalkClip,sample.time,false);
        for(size_t side=0;side<2;++side){
            const auto& leg=m_Legs.Leg(side);const auto& foot=pose.world[leg.m_Foot];
            sample.feet[side]=glm::vec3(foot*glm::vec4(leg.m_SoleLocal,1));
            sample.shoeMinY[side]=ShoeMinimum(pose,side);
        }
        samples.push_back(sample);
    }
    m_TrackStart=m_State.loopStart;m_TrackEnd=LoopEnd();m_TrackIntervals=intervals;
    m_WalkTrajectory=std::move(samples);return m_WalkTrajectory;
}

bool CharacterLocomotion::InContactWindow(float phase,glm::vec2 window){
    phase=phase-std::floor(phase);
    return window.x<window.y?(phase>=window.x && phase<window.y):(phase>=window.x || phase<window.y);
}
void CharacterLocomotion::SetContactGround(float offset){
    if(!std::isfinite(offset) || std::abs(offset)>.5f)throw std::runtime_error("Invalid contact ground offset");
    m_State.groundOffset=offset;m_State.stop=State::StopPlan{};m_State.start=State::StartPlan{};ClearFootLocks();
}
void CharacterLocomotion::SetContactWindow(size_t side,float start,float end){
    if(side>1 || !std::isfinite(start) || !std::isfinite(end) || start<0 || start>1 || end<0 || end>1)throw std::runtime_error("Invalid contact window");
    if(start==1)start=0;if(end==1)end=0;
    if(start==end)throw std::runtime_error("Empty contact window");
    m_State.supportWindows[side]={start,end};m_State.stop=State::StopPlan{};m_State.start=State::StartPlan{};ClearFootLocks();
}
std::array<glm::vec3,2> CharacterLocomotion::AuthoredFeet() const{
    std::array<glm::vec3,2> result;
    for(size_t side=0;side<2;++side)ShoeMinimum(Pose(),side,&result[side]);
    return result;
}
std::array<float,2> CharacterLocomotion::AuthoredShoeHeights() const{
    return {ShoeMinimum(Pose(),0),ShoeMinimum(Pose(),1)};
}

glm::vec3 CharacterLocomotion::ShoeVertexPoint(const RigPose& pose,size_t side,size_t index) const{
    const auto [pi,vi]=ShoeVertices(side).at(index);
    const auto& primitive=m_Legs.m_Rig.primitives[pi];const auto& v=primitive.vertices[vi];auto position=v.position;
    for(size_t m=0;m<primitive.morphs.size();++m)if(m<pose.morphWeights[primitive.node].size() && !primitive.morphs[m].positions.empty())position+=primitive.morphs[m].positions[vi]*pose.morphWeights[primitive.node][m];
    std::array<SkinningMath::DualQuaternion,4> bones;glm::mat4 matrix(0);
    for(int k=0;k<4;++k){const auto transform=pose.world[primitive.node]*pose.palettes[primitive.node][v.joints[k]];matrix+=transform*v.weights[k];if(m_ContactDual)bones[k]=SkinningMath::FromRigid(transform);}
    SkinningMath::DualQuaternion blend;
    return m_ContactDual && SkinningMath::Blend(bones,v.weights,blend)?SkinningMath::Transform(blend,position):glm::vec3(matrix*glm::vec4(position,1));
}
float CharacterLocomotion::ShoeMinimum(const RigPose& pose,size_t side,glm::vec3* minimumPoint) const{
    float low=std::numeric_limits<float>::max();
    for(size_t i=0;i<ShoeVertices(side).size();++i){const auto point=ShoeVertexPoint(pose,side,i);if(point.y<low){low=point.y;if(minimumPoint)*minimumPoint=point;}}
    return low;
}
void CharacterLocomotion::SetAuthoredFootLock(bool enabled){
    if(!m_State.authored)throw std::runtime_error("Authored foot locking requires walking mode");
    if(enabled && m_State.sourcePreview)throw std::runtime_error("Exit original clip preview before enabling gait adaptation");
    m_State.phaseStop={};if(enabled)m_State.phaseStopping=false;
    m_State.authoredFootLock=enabled;m_State.stop=State::StopPlan{};m_State.start=State::StartPlan{};if(enabled)m_State.contactLabels=true;ClearFootLocks();Evaluate(true);
}
void CharacterLocomotion::ApplyAuthoredLocks(RigPose& pose,float dt){
    m_LockDiagnostics={};
    if(!m_State.authoredFootLock || m_State.loopPreview || m_State.start.stage==State::StartPlan::Step || (m_State.stop.stage!=State::StopPlan::None && m_State.stop.stage!=State::StopPlan::Restarting))return;
    const bool moving=m_State.moveRequested && m_State.speed>.02f && m_State.walkBlend>.99f;
    std::array<glm::vec3,2> target{},local{},contactTarget{};std::array<glm::mat4,2> basis{};
    float pelvisTarget=0;
    for(size_t side=0;side<2;++side){
        auto& lock=m_State.locks[side];const auto& leg=m_Legs.Leg(side);const bool phaseSupport=DraftSupport(side);const bool stance=moving && phaseSupport;
        if(dt>0){
            if(!phaseSupport)lock.blocked=false;
            if(!m_State.moveRequested && lock.support && lock.valid && lock.weight>0 && !lock.blocked){lock.blocked=true;lock.reason=ReleaseReason::Stop;++m_State.stopReleases;}
            const float turn=std::abs(Angle(m_State.yaw-lock.heading));
            if(phaseSupport && lock.support && lock.valid && lock.weight>0 && turn>=glm::radians(25.f) && !lock.blocked){lock.blocked=true;lock.reason=ReleaseReason::Turn;++m_State.turnReleases;}
            if(stance && !lock.support && !lock.blocked){
                float low=std::numeric_limits<float>::max();
                for(size_t i=0;i<ShoeVertices(side).size();++i){const auto point=ShoeVertexPoint(pose,side,i);if(point.y<low){low=point.y;lock.vertex=i;lock.anchor=point;}}
                lock.anchor.y=ContactGround();lock.valid=true;lock.heading=m_State.yaw;lock.reason=ReleaseReason::None;
            }
            lock.support=stance;
            float desired=0;
            if(stance && !lock.blocked){const auto window=m_State.supportWindows[side];const float length=window.y>window.x?window.y-window.x:1-window.x+window.y;
                const float elapsed=std::fmod(WalkPhase()-window.x+1,1.f);
                desired=Smooth(glm::clamp(std::min(elapsed,length-elapsed)/.06f,0.f,1.f));
                const float yawError=std::abs(Angle(m_State.yaw-lock.heading));
                desired*=1.f-Smooth(glm::clamp((yawError-glm::radians(10.f))/glm::radians(15.f),0.f,1.f));
            }
            if(!phaseSupport && lock.weight>0 && !lock.blocked)lock.reason=ReleaseReason::Window;
            lock.weight+=glm::clamp(desired-lock.weight,-dt/.2f,dt/.12f);
            if(lock.weight<1e-5f)lock.weight=0;
        }
        const float weight=lock.valid?Smooth(lock.weight):0;
        m_LockDiagnostics.weight[side]=weight;
        const auto& sourceFoot=pose.world[leg.m_Foot];basis[side]=sourceFoot;basis[side][3]={0,0,0,1};target[side]=glm::vec3(sourceFoot[3]);
        auto protectGround=[&](float penetration){
            const float required=std::max(0.f,penetration);
            // Never delay a necessary upward correction. Relax surplus lift
            // over 60 ms and give control back to the full-weight contact target.
            if(dt>0){
                lock.groundLift=std::max(required,lock.groundLift*std::exp(-dt/.06f)*(1-weight));
                if(lock.groundLift<1e-6f)lock.groundLift=required;
            }
            return std::max(required,lock.groundLift);
        };
        if(weight==0){
            // Release only the horizontal anchor. A plane guard still permits
            // free swing/turn motion while preventing source sole penetration.
            m_LockDiagnostics.groundLift[side]=protectGround(ContactGround()-ShoeMinimum(pose,side));
            target[side].y+=m_LockDiagnostics.groundLift[side];
            continue;
        }
        const auto point=ShoeVertexPoint(pose,side,lock.vertex);
        // Preserve the planted vertex horizontally, but let it rise as authored
        // roll/toe motion changes the lowest sole vertex. At full influence the
        // source sole envelope, rather than one vertex, touches the plane.
        const float soleLift=std::max(0.f,point.y-ShoeMinimum(pose,side));
        contactTarget[side]=lock.anchor+glm::vec3(0,soleLift,0);
        m_LockDiagnostics.soleLift[side]=soleLift;
        m_LockDiagnostics.sourceError[side]=glm::length(point-contactTarget[side]);
        local[side]=glm::vec3(glm::inverse(sourceFoot)*glm::vec4(point,1));
        // Point locking preserves the authored foot roll and toe motion.
        // The solver restores this source basis after rotating the leg chain.
        target[side]=glm::mix(point,contactTarget[side],weight)-glm::mat3(basis[side])*local[side];
        const float predictedMinimum=ShoeMinimum(pose,side)+target[side].y-sourceFoot[3].y;
        m_LockDiagnostics.groundLift[side]=protectGround(ContactGround()-predictedMinimum);
        target[side].y+=m_LockDiagnostics.groundLift[side];
        const auto hip=glm::vec3(pose.world[leg.m_Hip][3]);const auto delta=target[side]-hip;
        const float radius=leg.m_Length*.995f,horizontal=delta.x*delta.x+delta.z*delta.z;
        const float allowed=target[side].y+std::sqrt(std::max(0.f,radius*radius-horizontal))-hip.y;
        pelvisTarget=std::min(pelvisTarget,allowed);
    }
    pelvisTarget=glm::clamp(pelvisTarget,-m_Legs.m_Length*.12f,0.f);
    if(dt>0)m_State.lockPelvisY+=glm::clamp(pelvisTarget-m_State.lockPelvisY,-dt*m_Legs.m_Length*.8f,dt*m_Legs.m_Length*.8f);
    if(std::abs(m_State.lockPelvisY)<1e-5f)m_State.lockPelvisY=0;
    if(m_State.lockPelvisY!=0)m_Legs.TransformSubtree(pose,m_Legs.m_Pelvis,glm::translate(glm::mat4(1),{0,m_State.lockPelvisY,0}));
    // Compensate the swing leg as well when the pelvis moves: its target
    // remains the unmodified authored ankle position/orientation in world space.
    for(size_t side=0;side<2;++side){
        auto& leg=side==0?m_Legs:*m_Legs.m_Other;
        const auto forward=glm::vec3(std::cos(m_State.yaw),0,-std::sin(m_State.yaw));
        const auto h=glm::vec3(pose.world[leg.m_Hip][3]),k=glm::vec3(pose.world[leg.m_Knee][3]),a=glm::vec3(pose.world[leg.m_Foot][3]);
        const auto sourceAxis=glm::normalize(a-h);
        const auto sourceProjection=k-h-sourceAxis*glm::dot(k-h,sourceAxis);
        const bool reverseKnee=m_State.walkBlend>.01f && glm::dot(sourceProjection,forward)<-.001f;
        if(m_LockDiagnostics.weight[side]==0 && m_LockDiagnostics.groundLift[side]==0 && m_State.lockPelvisY==0 && !reverseKnee)continue;
        m_LockDiagnostics.reach[side]=glm::length(target[side]-glm::vec3(pose.world[leg.m_Hip][3]))/leg.m_Length;
        auto& lock=m_State.locks[side];
        const auto hip=glm::vec3(pose.world[leg.m_Hip][3]);
        const auto axis=glm::normalize(target[side]-hip);
        const auto sourceBend=glm::vec3(pose.world[leg.m_Knee][3])-hip;
        auto anterior=forward-axis*glm::dot(forward,axis);
        if(glm::length(anterior)<1e-5f)anterior=glm::vec3(0,1,0)-axis*axis.y;
        anterior=glm::normalize(anterior);
        auto projected=sourceBend-axis*glm::dot(sourceBend,axis);
        auto desired=anterior;
        if(glm::length(projected)>1e-5f && glm::dot(projected,anterior)>0){
            const float confidence=Smooth(glm::clamp(glm::length(projected)/(leg.m_Length*.05f),0.f,1.f));
            desired=glm::normalize(glm::mix(anterior,glm::normalize(projected),confidence));
        }
        if(!lock.bendValid || glm::dot(lock.bendDirection,anterior)<=0){lock.bendDirection=desired;lock.bendValid=true;}
        else if(dt>0)lock.bendDirection=glm::normalize(glm::mix(lock.bendDirection,desired,1.f-std::exp(-dt/.045f)));
        const float influence=Smooth(glm::clamp(glm::length(target[side]-a)/.04f,0.f,1.f));
        auto poleDirection=glm::mix(desired,lock.bendDirection,influence);
        poleDirection-=axis*glm::dot(poleDirection,axis);
        if(glm::dot(poleDirection,anterior)<=0) poleDirection=anterior;
        const auto pole=hip+glm::normalize(poleDirection)*leg.m_Length;
        leg.SolveAuthored(pose,target[side],basis[side],&pole);m_LockDiagnostics.clamped[side]=leg.m_Clamped;
        if(dt>0 && lock.support && leg.m_Clamped && m_LockDiagnostics.weight[side]>.01f && !lock.blocked){lock.blocked=true;lock.reason=ReleaseReason::Reach;++m_State.reachReleases;}
    }
    m_Legs.m_Rig.RefreshPalettes(pose);
    for(size_t side=0;side<2;++side)if(m_State.locks[side].valid && m_LockDiagnostics.weight[side]>0)m_LockDiagnostics.error[side]=glm::length(ShoeVertexPoint(pose,side,m_State.locks[side].vertex)-contactTarget[side]);
    m_LockDiagnostics.pelvis=m_State.lockPelvisY;
}

void CharacterLocomotion::SetContactLabels(bool enabled){
    m_State.contactLabels=enabled;
    if(!enabled && m_State.authoredFootLock)SetAuthoredFootLock(false);
}

glm::vec3 CharacterLocomotion::RouteInput(double time){
    if(time<.5 || (time>=3 && time<4) || (time>=8 && time<8.75) || time>=10)return {};
    if(time<3)return {1,0,0};
    if(time<6)return {0,0,-1};
    if(time<8)return {-1,0,0};
    return {0,0,.5f};
}
const char* CharacterLocomotion::RouteStage(double time){
    if(time<.5)return "Ready";if(time<3)return "Forward";if(time<4)return "Stop";
    if(time<6)return "Left turn";if(time<8)return "Reverse";if(time<8.75)return "Short stop";
    if(time<10)return "Half-speed turn";if(time<RouteDuration)return "Settle";return "Finished";
}
void CharacterLocomotion::StartRoute(bool footLock,bool naturalPace){
    m_State.stairs=false;
    if(!m_State.authored)SetAuthoredWalking(true);
    m_State.loopPreview=false;m_State.sourcePreview=false;Reset();
    m_State.contactLabels=true;m_State.routeMode=true;m_State.routeNaturalPace=naturalPace;m_State.routeTime=0;
    SetAuthoredFootLock(footLock);
}

void CharacterLocomotion::StartStairs(bool ik){
    m_State.manualStairs=false;
    SetAuthoredWalking(true);m_State.loopPreview=false;m_State.sourcePreview=false;m_State.authoredFootLock=false;m_State.contactLabels=false;m_State.stairs=true;m_State.stairsIK=ik;Reset();
    m_State.loopStart=10.f/24.f;m_State.loopEnd=1.875f;CalibrateStairArmPhase();EvaluateStairs();
}
void CharacterLocomotion::StartManualStairs(bool ik){
    StartStairs(ik);m_State.manualStairs=true;Reset();
}
void CharacterLocomotion::StartContinuousStairs(bool ik){
    StartManualStairs(ik);
    m_State.stairs=false;m_State.manualStairs=false;m_State.stairControl={};
    m_State.authoredFootLock=true;m_State.phaseStopping=false;m_State.routeMode=false;
    m_State.position={-1.8f,0,0};m_State.yaw=0;m_State.walkTime=0;m_State.groundOffset=0;
    m_State.stairTravel.enabled=true;
    CalibrateWalkStride();ClearFootLocks();EvaluateAuthored();
}
void CharacterLocomotion::StartTerrainWalking(bool ik){
    StartContinuousStairs(ik);m_State.stairTravel.terrain=true;
    const auto reference=m_Legs.m_Rig.Sample(m_WalkClip,0,false);
    m_State.stairTravel.sourceGround=(ShoeMinimum(reference,0)+ShoeMinimum(reference,1))*.5f;
}
glm::vec3 CharacterLocomotion::ConstrainTravel(glm::vec3 from,glm::vec3 to) const{
    if(m_State.stairTravel.terrain)return to;
    if(m_State.stairTravel.platform)return StairNavigation::PlatformClamp(to);
    return m_State.stairTravel.entryAvailable?to:StairNavigation::Slide(from,to);
}
void CharacterLocomotion::MeasureTravelSurface(const RigPose& pose){
    const bool descendingEntry=m_State.stairTravel.stage==State::StairTravel::Entry && m_State.stairControl.levels[0]==StairCourse::Count && m_State.stairControl.levels[1]==StairCourse::Count;
    m_SurfaceDiagnostics={};if(!m_State.stairTravel.platform && !descendingEntry)return;
    for(size_t side=0;side<2;++side){m_SurfaceDiagnostics.clearance[side]=1e9f;
        std::vector<glm::vec3> points;
        for(size_t v=0;v<ShoeVertices(side).size();++v){const auto p=ShoeVertexPoint(pose,side,v);points.push_back(p);
            const float height=m_State.stairTravel.platform?StairCourse::PlatformHeight:StairCourse::Height(p.x,p.z);
            m_SurfaceDiagnostics.clearance[side]=std::min(m_SurfaceDiagnostics.clearance[side],p.y-WalkGround()-height);
            m_SurfaceDiagnostics.outside[side]=std::max(m_SurfaceDiagnostics.outside[side],std::max({StairCourse::TopStart-p.x,p.x-StairCourse::TopEnd,std::abs(p.z)-StairCourse::HalfWidth}));
        }
        if(descendingEntry)for(const auto triangle:m_StairShoeTriangles[side]){const auto hit=StairTriangleOverlap(points[triangle[0]],points[triangle[1]],points[triangle[2]],WalkGround());if(hit.depth>0)m_SurfaceDiagnostics.clearance[side]=std::min(m_SurfaceDiagnostics.clearance[side],-hit.depth);}
    }
}
void CharacterLocomotion::BeginStairWalkTransfer(bool platform){
    auto& travel=m_State.stairTravel;CaptureStairTransfer();travel.stage=State::StairTravel::Exit;travel.platform=platform;
    if(platform)++travel.platformVisits;else ++travel.exits;
    m_State.stairs=false;m_State.manualStairs=false;m_State.authoredFootLock=true;m_State.yaw=m_State.stairControl.heading;m_State.yawRate=0;
    m_State.position.y=platform?StairCourse::PlatformHeight:0;m_State.groundOffset=m_State.position.y;
    m_State.speed=0;m_State.walkBlend=0;m_State.start={};m_State.phaseStop={};ClearFootLocks();
    auto& stop=m_State.stop;stop={};stop.stage=State::StopPlan::Standing;stop.locals=travel.fromLocals;stop.start=stop.goal=travel.fromFeet;stop.bend=CaptureKneeBends();stop.origin=stop.finish=m_State.position;
    stop.elapsed=stop.landingDuration+ClosingSeconds+SettlingSeconds;
    EvaluateAuthored();ApplyStairTransfer();
}
void CharacterLocomotion::BeginWalkStairTransfer(bool descending){
    const float incomingSpeed=m_State.speed;
    auto& travel=m_State.stairTravel;CaptureStairTransfer();travel.stage=State::StairTravel::Entry;travel.platform=false;
    if(descending)++travel.descents;else ++travel.entries;
    m_State.stairs=true;m_State.manualStairs=true;m_State.authoredFootLock=false;m_State.groundOffset=0;
    m_State.start={};m_State.stop={};m_State.phaseStop={};ClearFootLocks();m_State.speed=0;
    auto& s=m_State.stairControl;s={};s.initialized=true;s.heading=descending?Pi:0;s.sector=descending?4:0;s.sectorGoal=s.sector;s.sectorNext=s.sector;s.footYaw={s.heading,s.heading};s.direction=descending?-1:1;
    if(travel.terrain){s.heading=m_State.yaw;s.footYaw={s.heading,s.heading};s.bodyVelocity=glm::vec3(std::cos(s.heading),0,-std::sin(s.heading))*incomingSpeed;s.blend=m_State.walkBlend;}
    for(size_t side=0;side<2;++side){ShoeMinimum(Pose(),side,&s.contacts[side]);s.contacts[side].y=WalkGround()+(descending?StairCourse::PlatformHeight:0);s.levels[side]=descending?StairCourse::Count:0;}
    s.next=(s.contacts[0].x<s.contacts[1].x)==!descending?0:1;
    if(travel.terrain){
        // Continue the current gait, including an airborne foot. The incoming
        // pose blends while the placement controller advances, never at rest.
        for(size_t side=0;side<2;++side)ShoeMinimum(Pose(),side,&s.contacts[side]);
        if(std::abs(s.contacts[0].y-s.contacts[1].y)>.015f)s.next=s.contacts[0].y>s.contacts[1].y?0:1;
        travel.stage=State::StairTravel::Steps;
    }
    EvaluateStairs();ApplyStairTransfer();
}
void CharacterLocomotion::CaptureStairTransfer(){
    auto& transfer=m_State.stairTravel;transfer.elapsed=0;transfer.fromBody=m_State.position;
    const auto& pose=Pose();transfer.fromLocals.resize(pose.world.size());
    for(size_t n=0;n<pose.world.size();++n){const int parent=m_Legs.m_Rig.nodes[n].parent;transfer.fromLocals[n]=parent<0?pose.world[n]:glm::inverse(pose.world[parent])*pose.world[n];}
    for(size_t side=0;side<2;++side)transfer.fromFeet[side]=pose.world[m_Legs.Leg(side).m_Foot];
}
void CharacterLocomotion::ApplyStairTransfer(){
    const auto& transfer=m_State.stairTravel;
    const bool movingEntry=transfer.terrain && transfer.stage==State::StairTravel::Steps;
    const float weight=Smooth(transfer.elapsed/(movingEntry?.18f:.35f));
    auto pose=Pose();const auto destination=pose.world;std::array<glm::mat4,2> feet;
    for(size_t side=0;side<2;++side)feet[side]=MixTransform(transfer.fromFeet[side],destination[m_Legs.Leg(side).m_Foot],weight);
    // Imported nodes need not be ordered parent first (final.glb is mostly
    // child first). Compose against the blended parent, never its destination.
    std::vector<bool> ready(pose.world.size(),false);
    std::function<void(size_t)> compose=[&](size_t n){
        if(ready[n])return;
        const int parent=m_Legs.m_Rig.nodes[n].parent;
        const auto local=parent<0?destination[n]:glm::inverse(destination[parent])*destination[n];
        auto from=transfer.fromLocals[n];
        if(parent<0 && movingEntry)from=glm::translate(glm::mat4(1),m_State.position-transfer.fromBody)*from;
        const auto mixed=MixTransform(from,local,weight);
        if(parent>=0)compose(size_t(parent));
        pose.world[n]=parent<0?mixed:pose.world[parent]*mixed;ready[n]=true;
    };
    for(size_t n=0;n<pose.world.size();++n)compose(n);
    SolveTransitionFeet(pose,feet,1.f);m_Legs.m_Rig.RefreshPalettes(pose);
    // Local-pose blending changes mixed calf/ankle skinning even when both
    // endpoint foot targets are valid. Validate the resulting shoe again.
    for(size_t side=0;side<2;++side){auto& leg=side==0?m_Legs:*m_Legs.m_Other;
        for(int iteration=0;iteration<8;++iteration){
            std::vector<glm::vec3> points;float penetration=0;
            for(size_t v=0;v<ShoeVertices(side).size();++v){const auto p=ShoeVertexPoint(pose,side,v);points.push_back(p);penetration=std::max(penetration,WalkGround()+StairCourse::Height(p.x,p.z)-p.y);}
            for(const auto triangle:m_StairShoeTriangles[side])penetration=std::max(penetration,StairTriangleOverlap(points[triangle[0]],points[triangle[1]],points[triangle[2]],WalkGround()).depth);
            if(penetration<.000001f)break;
            auto target=pose.world[leg.m_Foot];target[3].y+=penetration+.000001f;const auto pole=glm::vec3(pose.world[leg.m_Knee][3]);leg.SolveAuthored(pose,glm::vec3(target[3]),target,&pole);m_Legs.m_Rig.RefreshPalettes(pose);
        }
    }
    MeasureTravelSurface(pose);
    m_Legs.m_Last=pose;m_Legs.m_Other->m_Last=pose;
    m_State.poseRevision=(m_State.poseRevision+1)&0xffffffu;
}
void CharacterLocomotion::TickStairTravel(float dt,glm::vec3 input){
    using Travel=State::StairTravel;auto& travel=m_State.stairTravel;
    if(travel.stage==Travel::Entry || travel.stage==Travel::Exit){
        travel.elapsed=std::min(.35f,travel.elapsed+dt);Evaluate(true);ApplyStairTransfer();
        if(travel.elapsed>=.35f){travel.stage=travel.stage==Travel::Entry?Travel::Steps:travel.platform?Travel::Platform:Travel::Ground;travel.fromLocals.clear();}
        return;
    }
    if(travel.terrain){TickTerrainTravel(dt,input);return;}
    if(travel.stage==Travel::Steps){
        auto& s=m_State.stairControl;
        glm::vec3 placement{};
        const float length=glm::length(input);
        const bool atTop=s.levels[0]==StairCourse::Count && s.levels[1]==StairCourse::Count;
        if(!placement.z && length>.2f)placement.x=glm::dot(input,glm::vec3(std::cos(s.heading),0,-std::sin(s.heading)));
        const int requested=(placement.x>.2f?1:placement.x<-.2f?-1:0)*(s.sector==0?1:-1);
        if(atTop && !s.active && !s.turnPair && (s.direction>0 || requested>=0)){BeginStairWalkTransfer(true);return;}
        // Finish gathering on the floor before handing the actual feet back
        // to the authored start planner. Never reset the character transform.
        if(!s.active && !s.turnPair && s.levels[0]==0 && s.levels[1]==0 && requested<0 && std::max(s.contacts[0].x,s.contacts[1].x)<=StairCourse::Center(0)-.38f){
            BeginStairWalkTransfer(false);return;
        }
        TickManualStairs(dt,placement);EvaluateStairs();return;
    }
    input.y=0;const auto direction=glm::length(input)>1?glm::normalize(input):input;
    travel.entryAvailable=travel.platform?StairNavigation::TopApproach(m_State.position,direction,m_State.yaw):StairNavigation::BottomApproach(m_State.position,direction,m_State.yaw);
    travel.blocked=false;
    // Leave room for the existing landing/gather stop, including its leading
    // shoe. The subsequent short floor placements close the remaining gap.
    if(travel.stage==Travel::Ground && travel.entryAvailable && m_State.position.x>=-.85f)travel.stage=Travel::Approach;
    if(travel.stage==Travel::Platform && travel.entryAvailable && m_State.position.x<=StairCourse::TopStart+1.05f)travel.stage=Travel::DescentApproach;
    auto movement=direction;
    if((travel.stage==Travel::Ground || travel.stage==Travel::Platform) && !travel.entryAvailable && glm::length(direction)>.001f){
        const float brakingDistance=travel.platform?m_State.speed*(.25f*(1+StopGatherSpeed)+.5f*ClosingSeconds*StopGatherSpeed)+.06f:m_State.speed*.65f+.3f;
        const auto goal=m_State.position+direction*brakingDistance;
        travel.blocked=glm::length(ConstrainTravel(m_State.position,goal)-goal)>.001f;
        const bool turning=std::abs(Angle(std::atan2(-direction.z,direction.x)-m_State.yaw))>.15f;
        if(travel.blocked && !turning)movement={};
    }
    const bool approaching=travel.stage==Travel::Approach || travel.stage==Travel::DescentApproach;
    Tick(dt,approaching?glm::vec3(0):movement);EvaluateAuthored();
    const bool resting=m_State.stop.stage==State::StopPlan::Standing || (m_State.stop.stage==State::StopPlan::None && m_State.start.stage==State::StartPlan::None && m_State.speed<.001f && m_State.walkBlend<.001f);
    if(!approaching || !resting)return;
    bool fits=travel.entryAvailable && (travel.platform || m_State.position.x>=-1.2f);
    for(size_t side=0;side<2;++side)for(size_t v=0;v<ShoeVertices(side).size();++v)if(std::abs(ShoeVertexPoint(Pose(),side,v).z)>StairCourse::HalfWidth-.08f)fits=false;
    if(!fits){travel.stage=travel.platform?Travel::Platform:Travel::Ground;return;}
    BeginWalkStairTransfer(travel.platform);
}
void CharacterLocomotion::TickTerrainTravel(float dt,glm::vec3 input){
    using Travel=State::StairTravel;auto& travel=m_State.stairTravel;
    input.y=0;if(glm::length(input)>1)input=glm::normalize(input);
    if(travel.stage==Travel::Steps){
        auto& s=m_State.stairControl;
        // Return to the authored ground gait only once both real contacts are
        // clear of the solid geometry. There are no privileged exit markers.
        const auto p=m_State.position;
        const bool clear=p.x<StairCourse::Start-.85f || p.x>StairCourse::TopEnd+.85f || std::abs(p.z)>StairCourse::HalfWidth+.85f;
        const auto distance=[](glm::vec3 p){return glm::length(glm::vec2(std::max({StairCourse::Start-p.x,p.x-StairCourse::TopEnd,0.f}),std::max(std::abs(p.z)-StairCourse::HalfWidth,0.f)));};
        const bool leaving=glm::length(input)<.1f || distance(p+glm::normalize(input)*.5f)>=distance(p);
        const auto forward=glm::vec3(std::cos(s.heading),0,-std::sin(s.heading));
        const bool gathered=std::abs(glm::dot(s.contacts[0]-s.contacts[1],forward))<.10f;
        if(!s.active && s.levels[0]==0 && s.levels[1]==0 && clear && leaving && (glm::length(input)>.1f || gathered)){BeginStairWalkTransfer(false);return;}
        TickTerrainSteps(dt,input);EvaluateStairs(dt);
        if(!travel.fromLocals.empty()){
            travel.elapsed=std::min(.18f,travel.elapsed+dt);ApplyStairTransfer();
            if(travel.elapsed>=.18f)travel.fromLocals.clear();
        }
        return;
    }
    bool ahead=false;
    if(glm::length(input)>.1f){
        const auto direction=glm::normalize(input),lateral=glm::vec3(-direction.z,0,direction.x);
        for(float distance:{.2f,.45f,.7f,1.f})for(float offset:{-.3f,0.f,.3f}){
            const auto p=m_State.position+direction*distance+lateral*offset;
            ahead|=StairCourse::Height(p.x,p.z)>0;
        }
    }
    travel.entryAvailable=ahead;travel.blocked=false;
    if(ahead){
        BeginWalkStairTransfer(false);
        // The state is now Steps. Consume this integration substep as motion,
        // rather than spending even one tick solely on changing controllers.
        TickTerrainTravel(dt,input);return;
    }
    Tick(dt,input);EvaluateAuthored();
}
void CharacterLocomotion::TickTerrainSteps(float dt,glm::vec3 input){
    using namespace StairCourse;auto& s=m_State.stairControl;auto& travel=m_State.stairTravel;
    m_State.moveRequested=glm::length(input)>.1f;
    if(!s.active){
        auto idle=m_Legs.m_Rig.Sample(m_WalkClip,0,false);
        for(auto& world:idle.world)world=Frame({},std::atan2(m_BaseForward.z,m_BaseForward.x))*world;
        m_Legs.m_Rig.RefreshPalettes(idle);
        std::array<glm::vec3,2> reference;
        for(size_t side=0;side<2;++side)ShoeMinimum(idle,side,&reference[side]);
        const bool closing=!m_State.moveRequested;
        const bool continuing=m_State.moveRequested && s.steps==0 && !travel.fromLocals.empty() && glm::length(s.bodyVelocity)>.1f;
        const float desired=closing?s.heading:std::atan2(-input.z,input.x),error=Angle(desired-s.heading);
        const float yaw=Angle(s.heading+glm::clamp(error,-.4f,.4f));
        const auto rotation=Heading(yaw);
        const auto forward=glm::vec3(std::cos(yaw),0,-std::sin(yaw));
        // Sharp changes first place the feet around the planted support. This
        // prevents rotating both shoes in place or crossing the leg chains.
        const float naturalStride=WalkCycleDistance()*.5f;
        const bool flat=(s.levels[0]==0 && s.levels[1]==0) || (s.levels[0]==Count && s.levels[1]==Count);
        const float advance=closing || std::abs(error)>.15f?0.f:(flat?naturalStride:StairCourse::Run)*glm::length(input);
        const int side=s.next;
        glm::vec2 low(1e9f),high(-1e9f);
        for(size_t v=0;v<ShoeVertices(side).size();++v){
            const auto p=glm::vec3(rotation*glm::vec4(ShoeVertexPoint(idle,side,v)-reference[side],0));
            low=glm::min(low,glm::vec2(p.x,p.z));high=glm::max(high,glm::vec2(p.x,p.z));
        }
        auto desiredContact=s.contacts[1-side]+forward*advance+
            glm::vec3(rotation*glm::vec4(reference[side]-reference[1-side],0));
        const auto referenceCenter=(reference[0]+reference[1])*.5f;
        if(continuing)desiredContact=(m_State.position+s.bodyVelocity*.3f+glm::vec3(rotation*glm::vec4(referenceCenter,0)))*2.f-s.contacts[1-side];
        // A trailing foot can start a full source stride behind its support.
        // Bound the landing against support/reach below, not an arbitrary
        // shorter travel radius that can strand that foot at stair entry.
        const auto landing=TerrainFootsteps::Find(desiredContact,low,high,s.contacts[side],s.contacts[1-side],WalkGround(),2.1f,closing?s.levels[1-side]:-1);
        bool fits=landing.valid;
        if(closing)fits=landing.valid && (glm::length(s.contacts[side]-desiredContact)-glm::length(landing.point-desiredContact)>.01f || std::abs(Angle(yaw-s.footYaw[side]))>.03f);
        const auto lateral=glm::vec3(std::sin(yaw),0,std::cos(yaw));
        if(fits){
            const auto separation=landing.point-s.contacts[1-side];
            const float sourceSide=glm::dot(reference[side]-reference[1-side],glm::vec3(0,0,1));
            fits&=glm::length(glm::vec2(separation.x,separation.z))<(continuing?1.6f:flat?1.2f:.95f) && glm::dot(separation,lateral)*sourceSide>0;
            // A nearby high wall must not attract a long sideways detour.
            fits&=glm::length(glm::vec2(landing.point.x-desiredContact.x,landing.point.z-desiredContact.z))<.42f;
        }
        if(fits && (glm::length(landing.point-s.contacts[side])>.025f || std::abs(Angle(yaw-s.footYaw[side]))>.03f)){
            s.active=true;s.side=side;s.target=landing.level;s.kind=closing?3:advance>0?0:2;
            s.gaitScale=advance>0?glm::clamp(advance/naturalStride,0.f,1.f):.2f;
            s.start=s.contacts[side];s.goal=landing.point;s.elapsed=0;
            s.headingStart=s.heading;s.headingGoal=yaw;s.footStartYaw=s.footYaw[side];s.footGoalYaw=yaw;
            s.stepDuration=closing?.38f:advance>0?.48f:.32f;s.descentDrops=0;
            s.bodyStart=m_State.position;
            s.bodyStartVelocity=s.bodyVelocity;
            s.bodyGoalVelocity=advance>0?forward*std::min(m_State.referenceSpeed,advance/s.stepDuration):glm::vec3(0);
            s.bodyGoal=(s.goal+s.contacts[1-side])*.5f-glm::vec3(rotation*glm::vec4(referenceCenter,0));
            s.bodyGoal.y=(s.goal.y+s.contacts[1-side].y)*.5f-travel.sourceGround;
            if(advance>0){
                auto delta=s.bodyGoal-s.bodyStart;delta.y=0;const float distance=glm::length(delta);
                s.stepDuration=glm::clamp(distance/m_State.referenceSpeed,.3f,StepSeconds);
                s.bodyGoalVelocity=distance>.001f?delta/distance*std::min(m_State.referenceSpeed,distance/s.stepDuration):glm::vec3(0);
            }
            // One authored full-body phase drives pelvis, legs, arms and dress.
            // Fit the landing to the source's actual left/right lead extrema,
            // not an unrelated stair clock or a separately shifted arm clip.
            s.clipStart=WalkPhase();s.clipSpan=0;
            if(advance>0){
                const auto& samples=WalkTrajectory(240);size_t landing=0;float best=side==0?-1e9f:1e9f;
                for(size_t i=0;i+1<samples.size();++i){const float lead=glm::dot(samples[i].feet[0]-samples[i].feet[1],m_BaseForward);
                    if((side==0 && lead>best) || (side==1 && lead<best)){best=lead;landing=i;}}
                const float end=float(landing)/(samples.size()-1);
                s.clipSpan=std::fmod(end-s.clipStart+1.f,1.f);
                if(continuing && s.clipSpan>.6f)s.clipSpan=0;
                if(!continuing && s.clipSpan>.01f){
                    s.stepDuration=glm::clamp(s.clipSpan*(LoopEnd()-m_State.loopStart),.3f,1.2f);
                    auto delta=s.bodyGoal-s.bodyStart;delta.y=0;const float distance=glm::length(delta);
                    s.bodyGoalVelocity=distance>.001f?delta/distance*std::min({m_State.referenceSpeed,distance/s.stepDuration,advance/s.stepDuration}):glm::vec3(0);
                }
            }
            // Full footprint swept over the course sets the swing apex. The
            // shoe rises before crossing a riser, and lowers after clearing it.
            float height=std::max(s.start.y,s.goal.y);
            for(int i=0;i<=16;++i){const auto p=glm::mix(s.start,s.goal,i/16.f);
                for(float x:{low.x,high.x})for(float z:{low.y,high.y})height=std::max(height,WalkGround()+Height(p.x+x,p.z+z));}
            travel.swingHeight=height+.08f;
            for(auto& times:s.surfaceTimes)times=glm::vec2(-1);
            auto timeAt=[&](float fraction){float a=0,b=1;for(int i=0;i<20;++i){const float middle=(a+b)*.5f;if(TerrainSwingProgress(middle)<fraction)a=middle;else b=middle;}return (a+b)*.5f;};
            for(const auto patch:TerrainFootsteps::Patches())if(patch.level>0){
                const auto interval=TerrainFootsteps::ContactInterval(s.start,s.goal,low,high,patch);
                if(interval.x>=0)s.surfaceTimes[patch.level-1]={timeAt(interval.x),timeAt(interval.y)};
            }
            s.direction=s.goal.y>=s.start.y?1:-1;
        }else{travel.blocked=m_State.moveRequested;s.next=1-side;}
    }
    const float blendTarget=s.active?(s.kind==0?s.gaitScale:.2f):0.f;
    s.blend+=(blendTarget-s.blend)*(1-std::exp(-dt*10));
    m_State.walkBlend=s.blend;
    if(!s.active){
        // A swing uses a reach margin and may lower the body. Once gathered,
        // let the standing reach solve recover its height instead of freezing
        // the last crouched frame (and its skirt deformation) indefinitely.
        if(!m_State.moveRequested){const float height=WalkGround()+(s.levels[0]+s.levels[1])*.5f*Rise-travel.sourceGround;m_State.position.y=glm::mix(m_State.position.y,height,1-std::exp(-dt*8));}
        m_State.speed=0;s.bodyVelocity={};return;
    }
    s.clock+=dt;s.elapsed=std::min(s.stepDuration,s.elapsed+dt);const float t=s.elapsed/s.stepDuration;
    m_State.walkTime=std::fmod(s.clipStart+s.clipSpan*t,1.f)*(LoopEnd()-m_State.loopStart);
    m_State.walkBlend=s.blend;
    const float horizontal=TerrainSwingProgress(t);
    auto foot=glm::mix(s.start,s.goal,horizontal);
    float liftShape=16*t*t*(1-t)*(1-t);
    if(s.kind==0 && s.clipSpan>.001f){
        const auto& samples=WalkTrajectory(240);
        auto sourceHeight=[&](float phase){const float at=(phase-std::floor(phase))*(samples.size()-1);const size_t i=size_t(at),j=std::min(i+1,samples.size()-1);return glm::mix(samples[i].shoeMinY[s.side],samples[j].shoeMinY[s.side],at-i);};
        const float begin=sourceHeight(s.clipStart),end=sourceHeight(s.clipStart+s.clipSpan);float peak=0;
        for(int i=1;i<24;++i){const float u=i/24.f;peak=std::max(peak,sourceHeight(s.clipStart+s.clipSpan*u)-glm::mix(begin,end,u));}
        if(peak>.002f)liftShape=glm::clamp((sourceHeight(s.clipStart+s.clipSpan*t)-glm::mix(begin,end,t))/peak,0.f,1.f);
    }
    const float lift=std::max(std::abs(s.goal.y-s.start.y)*.5f+.08f,travel.swingHeight-(s.start.y+s.goal.y)*.5f);
    foot.y=glm::mix(s.start.y,s.goal.y,StairCourse::Smooth(t))+lift*liftShape;
    // Anticipate upward risers and delay descent until the complete footprint
    // clears each tread. The authored arc remains the base, without a sudden
    // vertical collision correction when the toe first meets a riser.
    for(int level=1;level<=Count;++level){const auto times=s.surfaceTimes[level-1];if(times.x<0)continue;
        const float height=WalkGround()+level*Rise;
        float barrier=s.start.y>=height?height:glm::mix(s.start.y,height,StairCourse::Smooth(t/std::max(times.x,.01f)));
        if(s.goal.y<height && t>times.y)barrier=glm::mix(height,s.goal.y,StairCourse::Smooth((t-times.y)/std::max(1-times.y,.01f)));
        foot.y=std::max(foot.y,barrier);
    }
    s.contacts[s.side]=foot;
    s.footYaw[s.side]=Angle(s.footStartYaw+Angle(s.footGoalYaw-s.footStartYaw)*StairCourse::Smooth(t));
    s.heading=Angle(s.headingStart+Angle(s.headingGoal-s.headingStart)*StairCourse::Smooth(t));
    const auto previous=m_State.position;
    const float t2=t*t,t3=t2*t,t4=t3*t,t5=t4*t;
    const float startVelocity=t-6*t3+8*t4-3*t5,endVelocity=-4*t3+7*t4-3*t5;
    m_State.position=glm::mix(s.bodyStart,s.bodyGoal,StairCourse::Smooth(t))+
        s.stepDuration*(s.bodyStartVelocity*startVelocity+s.bodyGoalVelocity*endVelocity);
    s.bodyVelocity=(s.bodyGoal-s.bodyStart)*(30*t2*(1-t)*(1-t)/s.stepDuration)+
        s.bodyStartVelocity*(1-18*t2+32*t3-15*t4)+s.bodyGoalVelocity*(-12*t2+28*t3-15*t4);
    s.bodyVelocity.y=0;
    m_State.yaw=s.heading;m_State.yawRate=0;
    const float distance=glm::length(glm::vec2(m_State.position.x-previous.x,m_State.position.z-previous.z));
    m_State.distance+=distance;m_State.speed=distance/dt;
    if(s.elapsed>=s.stepDuration){s.contacts[s.side]=s.goal;s.levels[s.side]=s.target;s.next=1-s.side;s.active=false;++s.steps;}
}
float CharacterLocomotion::TerrainSwingProgress(float t) const{
    const auto& s=m_State.stairControl;
    if(s.kind!=0 || s.clipSpan<=.001f)return StairCourse::Smooth((t-.2f)/.5f);
    const auto& samples=WalkTrajectory(240);
    auto lead=[&](float phase){const float at=(phase-std::floor(phase))*(samples.size()-1);const size_t i=size_t(at),j=std::min(i+1,samples.size()-1);
        const auto left=glm::mix(samples[i].feet[0],samples[j].feet[0],at-i),right=glm::mix(samples[i].feet[1],samples[j].feet[1],at-i);
        return glm::dot(left-right,m_BaseForward);};
    const float begin=lead(s.clipStart),end=lead(s.clipStart+s.clipSpan);
    return std::abs(end-begin)>.05f?glm::clamp((lead(s.clipStart+s.clipSpan*t)-begin)/(end-begin),0.f,1.f):StairCourse::Smooth((t-.2f)/.5f);
}
void CharacterLocomotion::TickManualStairs(float dt,glm::vec3 input){
    using namespace StairCourse;auto& s=m_State.stairControl;
    const int turn=input.z<-.2f?1:input.z>.2f?-1:0;
    if(!m_State.stairTravel.enabled && turn!=s.turnLatch && turn){s.sectorGoal=s.sector*turn>0?turn*4:s.sector==0?turn*4:0;}
    s.turnLatch=turn;
    const bool cardinal=s.sector==0 || std::abs(s.sector)==4;
    const int forward=input.x>.2f?1:input.x<-.2f?-1:0;
    const int requested=cardinal && !turn?forward*(s.sector==0?1:-1):0;
    const bool floorGather=m_State.stairTravel.enabled && !requested && s.kind==3 && s.levels[0]==0 && s.levels[1]==0 && std::abs(s.contacts[0].x-s.contacts[1].x)>.08f;
    m_State.moveRequested=requested!=0 || turn!=0;
    if(!s.active && !s.turnPair && !s.platformPending && s.levels[0]==s.levels[1] &&
       ((!turn && ((!requested && !floorGather) || (requested>0 && s.levels[0]==Count) || (requested<0 && s.levels[0]==0 && !m_State.stairTravel.enabled))) ||
        (turn && s.kind==2 && s.sector==s.sectorGoal))){s.blend*=std::exp(-dt*10);m_State.speed=0;return;}
    if(!s.active){
        auto idle=GroundedIdlePose();const float alignment=std::atan2(m_BaseForward.z,m_BaseForward.x);
        for(auto& w:idle.world)w=Frame({},alignment)*w;m_Legs.m_Rig.RefreshPalettes(idle);
        std::array<glm::vec3,2> reference;for(size_t side=0;side<2;++side)ShoeMinimum(idle,side,&reference[side]);
        const auto referenceCenter=(reference[0]+reference[1])*.5f;
        auto rotated=[&](glm::vec3 point,float yaw){return glm::vec3(Heading(yaw)*glm::vec4(point,0));};
        auto bodyReference=[&](float yaw){return glm::vec3(Frame({},yaw)*glm::vec4(referenceCenter,1));};
        auto footprint=[&](int side,float yaw){return glm::vec3(TurnCenter,WalkGround()+Count*Rise,0)+rotated(reference[side]-referenceCenter,yaw);};
        int direction=requested,side=s.next,target=-1,kind=0;float footYaw=s.heading,bodyYaw=s.heading;
        glm::vec3 goal{};
        const bool atTop=s.levels[0]==Count && s.levels[1]==Count;
        if(m_State.stairTravel.enabled && s.levels[0]==0 && s.levels[1]==0 && requested>0 && std::min(s.contacts[0].x,s.contacts[1].x)<Center(0)-.08f){
            side=s.contacts[0].x<s.contacts[1].x?0:1;target=0;kind=3;
            goal={std::min(Center(0),s.contacts[side].x+.5f),WalkGround(),s.contacts[side].z};
        }
        if(m_State.stairTravel.enabled && s.levels[0]==0 && s.levels[1]==0 && requested<0){
            side=s.contacts[0].x>s.contacts[1].x?0:1;target=0;kind=3;
            goal={Center(0)-.4f,WalkGround(),s.contacts[side].z};
        }
        if(floorGather){side=s.contacts[0].x*s.direction<s.contacts[1].x*s.direction?0:1;target=0;kind=3;goal={s.contacts[1-side].x,WalkGround(),s.contacts[side].z};}
        if(atTop && turn && !s.turnPair){
            for(int i=0;i<2;++i)if(glm::length(glm::vec2(s.contacts[i].x-footprint(i,s.heading).x,s.contacts[i].z-footprint(i,s.heading).z))>.04f)s.platformPending=true;
        }
        if(atTop && s.platformPending){
            float distance=0;
            for(int i=0;i<2;++i){const auto desired=footprint(i,s.heading);const float d=glm::length(desired-s.contacts[i]);if(d>distance){distance=d;side=i;goal=desired;}}
            if(distance>.04f){target=Count;kind=1;}else s.platformPending=false;
        }
        if(atTop && !s.platformPending && (s.turnPair || (turn && s.sector!=s.sectorGoal))){
            if(!s.turnPair){s.sectorNext=s.sector+(s.sectorGoal>s.sector?1:-1);s.turnPair=true;s.turnLeg=0;}
            const int sign=s.sectorNext>s.sector?1:-1;const int first=sign>0?0:1;
            side=s.turnLeg==0?first:1-first;target=Count;kind=2;
            footYaw=s.sectorNext*Pi/4;bodyYaw=s.turnLeg==0?(s.sector+s.sectorNext)*Pi/8:footYaw;goal=footprint(side,footYaw);
        }
        // Re-enter the stair corridor from the deeper turn landing before
        // descending. This avoids reaching across the entire landing in one step.
        if(target<0 && atTop && requested<0 && std::max(s.contacts[0].x,s.contacts[1].x)>Center(Count)+Run*.5f+.03f){
            side=s.contacts[0].x>s.contacts[1].x?0:1;target=Count;kind=1;
            goal={Center(Count),WalkGround()+Count*Rise,s.contacts[side].z};
        }
        if(target<0 && direction==0 && s.levels[0]!=s.levels[1]){direction=s.direction;side=s.levels[0]*direction<s.levels[1]*direction?0:1;target=s.levels[1-side];}
        else if(target<0 && direction!=0){
            if(s.levels[0]!=s.levels[1]){
                side=s.levels[0]*direction<s.levels[1]*direction?0:1;
                // On reversal first return to the other foot's tread. Never
                // skip a riser because the feet straddle two different levels.
                target=direction!=s.direction?s.levels[1-side]:s.levels[1-side]+direction;
            }else target=s.levels[side]+direction;
        }
        if((target<0 || target>Count) && direction!=0 && s.levels[0]!=s.levels[1])target=s.levels[1-side];
        if(target>=0 && target<=Count){
            if(kind==0)goal={Center(target),WalkGround()+target*Rise,s.contacts[side].z};
            // Fit the complete rotated shoe inside its selected tread, rather
            // than treating the ankle or one vertex as the entire footprint.
            float low=1e9f,high=-1e9f;
            for(size_t v=0;v<ShoeVertices(side).size();++v){const auto p=rotated(ShoeVertexPoint(idle,side,v)-reference[side],footYaw);low=std::min(low,p.x);high=std::max(high,p.x);}
            const float left=target==0?-3.f:Start+(target-1)*Run,right=target==0?Start:target==Count?TopEnd:Start+target*Run;
            if(right-left<high-low+.04f)return;
            goal.x=glm::clamp(goal.x,left-low+.02f,right-high-.02f);
            s.active=true;s.kind=kind;s.side=side;s.target=target;if(kind==0 && direction)s.direction=direction;s.elapsed=0;s.start=s.contacts[side];s.goal=goal;
            s.headingStart=s.heading;s.headingGoal=bodyYaw;s.footStartYaw=s.footYaw[side];s.footGoalYaw=footYaw;s.stepDuration=kind==2?.38f:kind==1?.45f:StepSeconds;
            s.descentDrops=kind==0?std::max(0,s.levels[side]-target):0;s.descentTimes={};
            for(int drop=0;drop<s.descentDrops;++drop){
                const float edge=Start+(s.levels[side]-drop-1)*Run;
                const float fraction=glm::clamp((s.start.x+high+.008f-edge)/std::max(.0001f,s.start.x-s.goal.x),0.f,1.f);
                float a=0,b=1;for(int iteration=0;iteration<24;++iteration){const float mid=(a+b)*.5f;if(StairCourse::Smooth(mid)<fraction)a=mid;else b=mid;}
                s.descentTimes[drop]=.08f+.52f*(a+b)*.5f;
            }
            s.bodyStart=m_State.position;s.bodyGoal=(s.goal+s.contacts[1-side])*.5f-bodyReference(bodyYaw);s.bodyGoal.y=(s.goal.y+s.contacts[1-side].y)*.5f-WalkGround();
        }
    }
    s.blend+=(float(s.active)-s.blend)*(1-std::exp(-dt*10));
    if(!s.active){m_State.speed=0;return;}
    s.clock+=dt;s.elapsed=std::min(s.stepDuration,s.elapsed+dt);const float t=s.elapsed/s.stepDuration;
    // Lift clear before crossing a riser; descend only after the entire shoe
    // has crossed its edge. This is not reverse playback of the ascent.
    const float horizontal=s.descentDrops?StairCourse::Smooth((t-.08f)/.52f):StairCourse::Smooth((t-.22f)/.43f);
    const float height=std::max(s.start.y,s.goal.y)+.12f;
    auto foot=glm::mix(s.start,s.goal,horizontal);
    foot.y=t<.22f?glm::mix(s.start.y,height,StairCourse::Smooth(t/.22f)):t<.65f?height:glm::mix(height,s.goal.y,StairCourse::Smooth((t-.65f)/.25f));
    if(s.descentDrops){
        const float u=glm::clamp(t/.8f,0.f,1.f);
        foot.y=s.start.y+.025f*16*u*u*(1-u)*(1-u);
        for(int drop=0;drop<s.descentDrops;++drop)foot.y-=Rise*StairCourse::Smooth((t-s.descentTimes[drop])/.18f);
    }
    s.contacts[s.side]=foot;
    s.footYaw[s.side]=glm::mix(s.footStartYaw,s.footGoalYaw,StairCourse::Smooth((t-.18f)/.55f));
    s.heading=glm::mix(s.headingStart,s.headingGoal,StairCourse::Smooth(t));
    const auto previous=m_State.position;
    m_State.position=glm::mix(s.bodyStart,s.bodyGoal,StairCourse::Smooth(t));
    // On descent keep weight high until the reaching foot passes the edge.
    if(s.descentDrops)m_State.position.y=glm::mix(s.bodyStart.y,s.bodyGoal.y,StairCourse::Smooth((t-.65f)/.35f));
    m_State.distance+=glm::length(m_State.position-previous);m_State.speed=glm::length(m_State.position-previous)/std::max(dt,1e-6f);
    if(s.elapsed>=s.stepDuration){s.contacts[s.side]=s.goal;s.levels[s.side]=s.target;s.next=1-s.side;s.active=false;++s.steps;m_State.speed=0;
        if(s.kind==2){if(s.turnLeg==0)s.turnLeg=1;else{s.sector=s.sectorNext;s.turnPair=false;s.turnLeg=0;}}
    }
}
void CharacterLocomotion::SetStairToeOff(bool enabled){
    if(!m_State.stairs)throw std::runtime_error("Toe-off requires the stair course");
    m_State.stairToeOff=enabled;EvaluateStairs();
}
void CharacterLocomotion::SeekStairs(float seconds){
    if(!m_State.stairs || !std::isfinite(seconds) || seconds<0 || seconds>StairCourse::Duration)throw std::runtime_error("Invalid stair seek");
    m_State.manualStairs=false;m_State.stairControl={};m_State.stairTime=seconds;EvaluateStairs();
}
void CharacterLocomotion::EvaluateStairs(float dt){
    using namespace StairCourse;
    const auto previous=m_Legs.m_Last.world;
    const bool authoredTerrain=m_State.stairTravel.terrain;
    auto idle=authoredTerrain?m_Legs.m_Rig.Sample(m_WalkClip,0,false):m_State.manualStairs?GroundedIdlePose():m_Legs.m_Rig.Sample(m_IdleClip,0);
    const float heading=std::atan2(m_BaseForward.z,m_BaseForward.x);
    auto& control=m_State.stairControl;
    const float facing=m_State.manualStairs?control.heading:0;
    const auto alignment=Frame({},heading);
    for(auto& world:idle.world)world=alignment*world;
    m_Legs.m_Rig.RefreshPalettes(idle);m_State.yaw=heading+facing;
    std::array<glm::vec3,2> initial{},feet{};
    for(size_t side=0;side<2;++side){ShoeMinimum(idle,side,&initial[side]);feet[side]=initial[side];feet[side].y=WalkGround();}
    if(m_State.manualStairs && !control.initialized){control.contacts=feet;control.initialized=true;}
    const float elapsed=std::max(0.f,m_State.stairTime-Delay);
    const int completed=std::min(Count+1,int(elapsed/StepSeconds));
    const float phase=completed>Count?1.f:std::clamp(elapsed/StepSeconds-completed,0.f,1.f);
    m_Stairs={};m_Stairs.step=completed;
    for(int step=0;step<=Count;++step){
        const size_t side=size_t(step%2);const int tread=std::min(step+1,Count);
        glm::vec3 goal(Center(tread),WalkGround()+tread*Rise,initial[side].z);
        if(step<completed)feet[side]=goal;
        else if(step==completed && m_State.stairTime>Delay){
            const auto start=feet[side];
            const float swing=std::clamp(phase/.72f,0.f,1.f);
            feet[side]=glm::mix(start,goal,StairCourse::Smooth(swing));
            feet[side].y=glm::mix(start.y,goal.y,StairCourse::Smooth(swing))+.18f*16.f*swing*swing*(1-swing)*(1-swing);
        }
    }
    if(m_State.manualStairs){feet=control.contacts;m_Stairs.step=control.target;}
    std::array<glm::vec3,2> ankleGoals{};
    std::array<glm::mat4,2> footBases{};
    std::array<size_t,2> toeVertices{},heelVertices{};
    for(size_t side=0;side<2;++side){
        const auto& leg=m_Legs.Leg(side);
        const auto ankle=glm::vec3(idle.world[leg.m_Foot][3]);
        float front=-std::numeric_limits<float>::max(),rear=-front;
        // A fixed low forefoot vertex defines the pivot throughout stance.
        for(size_t v=0;v<ShoeVertices(side).size();++v){
            const auto point=ShoeVertexPoint(idle,side,v);
            if(point.y>initial[side].y+.025f)continue;
            if(point.x>front){front=point.x;toeVertices[side]=v;}
            if(point.x<rear){rear=point.x;heelVertices[side]=v;}
        }
        const auto toe=ShoeVertexPoint(idle,side,toeVertices[side]);
        const float degrees=m_State.stairToeOff && !m_State.manualStairs?HeelRollDegrees(m_State.stairTime,int(side)):0;
        const auto footHeading=Heading(m_State.manualStairs?control.footYaw[side]:0);
        const auto roll=footHeading*glm::rotate(glm::mat4(1),glm::radians(-degrees),glm::vec3(0,0,1));
        auto pivot=feet[side]+glm::mat3(footHeading)*(toe-initial[side]);pivot.y=feet[side].y;
        ankleGoals[side]=pivot-glm::mat3(roll)*(toe-ankle);
        footBases[side]=roll*idle.world[leg.m_Foot];footBases[side][3]={0,0,0,1};
        // The chosen forefoot vertex need not be the exact lowest vertex.
        // Keep the rotated sole envelope above the tread without moving X/Z.
        float lift=0;
        for(size_t v=0;v<ShoeVertices(side).size();++v){
            const auto point=ankleGoals[side]+glm::mat3(roll)*(ShoeVertexPoint(idle,side,v)-ankle);
            lift=std::max(lift,WalkGround()+Height(point.x,point.z)-point.y);
        }
        ankleGoals[side].y+=lift;
        m_Stairs.forefootTarget[side]=pivot+glm::vec3(0,lift,0);
        m_Stairs.heelRoll[side]=m_State.stairsIK?degrees:0;
    }
    const float blend=m_State.manualStairs?control.blend:StairCourse::Smooth((m_State.stairTime-Delay)/.3f)*(1-StairCourse::Smooth((elapsed-(Count+1)*StepSeconds)/.4f));
    // Continuous C1 body path through landing midpoints. Foot cadence and
    // course run determine travel; the body no longer waits for a late burst.
    std::array<glm::vec3,2> support=initial;for(auto& point:support)point.y=WalkGround();
    std::array<glm::vec3,Count+2> waypoints{};
    const float initialCenter=(initial[0].x+initial[1].x)*.5f;
    for(int step=0;step<=Count;++step){
        const size_t side=size_t(step%2);const int tread=std::min(step+1,Count);
        support[side]={Center(tread),WalkGround()+tread*Rise,initial[side].z};
        waypoints[size_t(step+1)]={(support[0].x+support[1].x)*.5f-initialCenter,(support[0].y+support[1].y)*.5f-WalkGround(),0};
    }
    auto tangent=[&](int i){return i==0 || i==Count+1?glm::vec3(0):(waypoints[size_t(i+1)]-waypoints[size_t(i-1)])*.5f;};
    glm::vec3 body=waypoints.back();
    if(completed<=Count){const float t=phase,t2=t*t,t3=t2*t;const size_t i=size_t(completed);
        body=(2*t3-3*t2+1)*waypoints[i]+(t3-2*t2+t)*tangent(completed)+(-2*t3+3*t2)*waypoints[i+1]+(t3-t2)*tangent(completed+1);
    }
    if(m_State.manualStairs)body=m_State.position;
    auto neutralIdle=idle;
    if(m_State.manualStairs){const auto rotate=Frame({},facing);for(auto& w:neutralIdle.world)w=rotate*w;}
    if(authoredTerrain){
        // Keep the entire authored skeleton on one timeline. In particular,
        // do not replace its pelvis/legs while retaining unrelated dress keys.
        neutralIdle=m_Legs.m_Rig.Blend(m_WalkClip,0,m_WalkClip,m_State.loopStart+m_State.walkTime,control.blend,false);
        for(auto& world:neutralIdle.world)world=Frame({},heading+facing)*world;
        m_Legs.m_Rig.RefreshPalettes(neutralIdle);
        for(size_t side=0;side<2;++side){const int foot=m_Legs.Leg(side).m_Foot;
            const auto localAnchor=glm::vec3(glm::inverse(idle.world[foot])*glm::vec4(initial[side],1));
            footBases[side]=Heading(control.footYaw[side]-facing)*neutralIdle.world[foot];footBases[side][3]={0,0,0,1};
            ankleGoals[side]=feet[side]-glm::mat3(footBases[side])*localAnchor;
            const auto transform=glm::mat3(footBases[side])*glm::inverse(glm::mat3(neutralIdle.world[foot]));
            float lift=0;
            for(size_t v=0;v<ShoeVertices(side).size();++v){const auto p=ankleGoals[side]+transform*(ShoeVertexPoint(neutralIdle,side,v)-glm::vec3(neutralIdle.world[foot][3]));lift=std::max(lift,WalkGround()+Height(p.x,p.z)-p.y);}
            ankleGoals[side].y+=lift;
            const auto toe=glm::vec3(glm::inverse(idle.world[foot])*glm::vec4(ShoeVertexPoint(idle,side,toeVertices[side]),1));
            m_Stairs.forefootTarget[side]=ankleGoals[side]+glm::mat3(footBases[side])*toe;
        }
    }
    // Solve the admissible pelvis height from both ankle targets. This removes
    // the arbitrary whole-ascent squat while retaining a small reach margin.
    float ceiling=body.y;
    for(size_t side=0;side<2;++side){
        const auto& leg=m_Legs.Leg(side);
        const auto hip=glm::vec3(neutralIdle.world[leg.m_Hip][3]);
        const auto ankle=ankleGoals[side];
        const auto delta=ankle-hip-glm::vec3(body.x,0,body.z);
        const float radius=leg.m_Length*(authoredTerrain?.9999f:.9995f-.0145f*blend);
        ceiling=std::min(ceiling,ankle.y+std::sqrt(std::max(0.f,radius*radius-delta.x*delta.x-delta.z*delta.z))-hip.y);
    }
    body.y=std::min(body.y,ceiling);
    m_State.position=body;
    const float animationPhase=m_State.manualStairs?std::fmod(control.clock*.5f/StepSeconds,1.f):std::fmod(elapsed*.5f/StepSeconds,1.f);
    auto pose=authoredTerrain?neutralIdle:m_Legs.m_Rig.Blend(m_IdleClip,0,m_WalkClip,m_State.loopStart+animationPhase*(m_State.loopEnd-m_State.loopStart),blend,false);
    const auto frame=Frame(m_State.position,heading+facing);
    for(auto& world:pose.world)world=(authoredTerrain?glm::translate(glm::mat4(1),m_State.position):frame)*world;
    // Compose local transforms through the hierarchy. Neutral pelvis/legs stay
    // attached to their parents; authored upper-body locals follow that pelvis.
    const auto authoredWorld=pose.world;
    if(!authoredTerrain){
    float armPhase=animationPhase;
    if(m_State.manualStairs){
        const float t=control.active?control.elapsed/control.stepDuration:1;
        const float travel=control.descentDrops?StairCourse::Smooth((t-.08f)/.52f):StairCourse::Smooth((t-.22f)/.43f);
        armPhase=.5f*control.side+.5f*travel;
        if(control.kind==0){
            const auto forward=glm::vec3(std::cos(facing),0,-std::sin(facing));
            const float lead=glm::dot(ankleGoals[0]-glm::vec3(neutralIdle.world[m_Legs.m_Hip][3])-ankleGoals[1]+glm::vec3(neutralIdle.world[m_Legs.m_Other->m_Hip][3]),forward);
            const float normalized=glm::clamp(lead/Run,-1.f,1.f);
            // Closing steps do not pass the support leg. Match the actual leg
            // separation, rather than playing a complete half-cycle anyway.
            armPhase=control.side==0?.25f+.25f*normalized:.75f-.25f*normalized;
        }
    }
    const float armBlend=m_State.manualStairs && control.kind!=0?blend*.2f:blend;
    const auto armPose=m_Legs.m_Rig.Blend(m_IdleClip,0,m_WalkClip,m_State.loopStart+std::fmod(armPhase+m_StairArmPhase,1.f)*(m_State.loopEnd-m_State.loopStart),armBlend,false);
    std::vector<bool> armNode(pose.world.size(),false);
    for(size_t n=0;n<pose.world.size();++n)for(int arm:m_Legs.m_UpperArms)
        for(int parent=int(n);parent>=0;parent=m_Legs.m_Rig.nodes[parent].parent)if(parent==arm){armNode[n]=true;break;}

    std::vector<bool> neutral(pose.world.size(),false),ready(pose.world.size(),false);
    for(int n=m_Legs.m_Pelvis;n>=0;n=m_Legs.m_Rig.nodes[n].parent)neutral[size_t(n)]=true;
    for(size_t n=0;n<pose.world.size();++n)for(size_t side=0;side<2;++side)
        for(int parent=int(n);parent>=0;parent=m_Legs.m_Rig.nodes[parent].parent)
            if(parent==m_Legs.Leg(side).m_Hip){neutral[n]=true;break;}
    std::function<void(size_t)> compose=[&](size_t n){
        if(ready[n])return;
        const int parent=m_Legs.m_Rig.nodes[n].parent;
        const auto& source=neutral[n]?neutralIdle.world:armNode[n]?armPose.world:authoredWorld;
        if(parent<0)pose.world[n]=neutral[n]?glm::translate(glm::mat4(1),m_State.position)*source[n]:source[n];
        else{compose(size_t(parent));pose.world[n]=pose.world[size_t(parent)]*glm::inverse(source[size_t(parent)])*source[n];}
        ready[n]=true;
    };
    for(size_t n=0;n<pose.world.size();++n)compose(n);
    }
    m_Legs.m_Rig.RefreshPalettes(pose);
    std::array<glm::vec3,2> authoredBend{};
    if(authoredTerrain)for(size_t side=0;side<2;++side){const auto& leg=m_Legs.Leg(side);auto& lock=m_State.locks[side];
        const auto hip=glm::vec3(pose.world[leg.m_Hip][3]),axis=glm::normalize(ankleGoals[side]-hip);
        const auto forward=glm::vec3(std::cos(facing),0,-std::sin(facing));
        const auto original=glm::vec3(authoredWorld[leg.m_Knee][3]-authoredWorld[leg.m_Hip][3]);
        const auto projected=original-axis*glm::dot(original,axis);auto anterior=forward-axis*glm::dot(forward,axis);
        if(glm::length(anterior)<.00001f)anterior=glm::vec3(0,1,0)-axis*axis.y;
        anterior=glm::normalize(anterior);auto desired=anterior;
        if(glm::length(projected)>.0001f && glm::dot(projected,anterior)>0){
            const float confidence=StairCourse::Smooth(glm::clamp(glm::length(projected)/(leg.m_Length*.05f),0.f,1.f));
            desired=glm::normalize(glm::mix(anterior,glm::normalize(projected),confidence));
        }
        if(!lock.bendValid || glm::dot(lock.bendDirection,anterior)<=0){lock.bendDirection=desired;lock.bendValid=true;}
        else if(dt>0)lock.bendDirection=glm::normalize(glm::mix(lock.bendDirection,desired,1-std::exp(-dt*12)));
        authoredBend[side]=lock.bendDirection;
    }
    auto kneePole=[&](size_t side){const auto& leg=m_Legs.Leg(side);const auto hip=glm::vec3(pose.world[leg.m_Hip][3]);
        const auto forward=glm::vec3(std::cos(facing),0,-std::sin(facing));
        if(!authoredTerrain)return hip+forward*leg.m_Length;
        const auto axis=glm::normalize(ankleGoals[side]-hip);
        const auto original=authoredBend[side];
        const auto bend=original-axis*glm::dot(original,axis),anterior=forward-axis*glm::dot(forward,axis);
        const auto direction=glm::length(bend)>.0001f && glm::dot(bend,anterior)>0?glm::normalize(bend):glm::normalize(anterior);
        return hip+direction*leg.m_Length;
    };
    for(size_t side=0;side<2;++side){
        auto& leg=side==0?m_Legs:*m_Legs.m_Other;
        const auto& basis=footBases[side];
        const auto target=ankleGoals[side];
        m_Stairs.contacts[side]=feet[side];
        if(m_State.stairsIK){const auto pole=kneePole(side);leg.SolveAuthored(pose,target,basis,&pole);m_Stairs.clamped|=leg.m_Clamped;}
    }
    m_Legs.m_Rig.RefreshPalettes(pose);
    auto fitContact=[&](size_t side){
        if(m_State.stairsIK && m_State.manualStairs){
            auto& leg=side==0?m_Legs:*m_Legs.m_Other;
            const auto pole=kneePole(side);
            // Mixed ankle/calf weights deform the shoe after IK. Re-evaluate
            // the complete rendered shoe instead of assuming a rigid envelope.
            const float t=control.active?control.elapsed/control.stepDuration:1;
            const bool landing=control.active && int(side)==control.side && t>=(control.descentDrops?.79999f:.89999f);
            const bool planted=!control.active || int(side)!=control.side || landing;
            int level=landing?control.target:control.levels[side];
            const bool descendingSwing=control.active && int(side)==control.side && control.descentDrops>0;
            if(descendingSwing && !landing)level=std::clamp(int(std::floor((control.contacts[side].y-WalkGround()+.00001f)/Rise)),control.target,control.levels[side]);
            if(m_State.stairTravel.terrain && planted){
                // Calf weights can push a cuff across the next riser after IK.
                // Fit the deformed shoe on its selected patch, then lower its
                // sole to that patch. Raising it onto the next tread hides the
                // collision but leaves the supporting foot visibly hovering.
                for(int iteration=0;iteration<16;++iteration){
                    glm::vec3 low(1e9f),high(-1e9f);
                    for(size_t v=0;v<ShoeVertices(side).size();++v){const auto p=ShoeVertexPoint(pose,side,v);low=glm::min(low,p);high=glm::max(high,p);}
                    glm::vec2 shift(0);float best=1e9f;
                    for(const auto patch:TerrainFootsteps::Patches())if(patch.level==level){
                        const auto lo=patch.low-glm::vec2(low.x,low.z)+glm::vec2(.003f);
                        const auto hi=patch.high-glm::vec2(high.x,high.z)-glm::vec2(.003f);
                        if(lo.x>hi.x || lo.y>hi.y)continue;
                        const auto delta=glm::clamp(glm::vec2(0),lo,hi);
                        if(glm::length(delta)<best){best=glm::length(delta);shift=delta;}
                    }
                    const glm::vec3 delta(shift.x,WalkGround()+level*Rise-low.y,shift.y);
                    if(glm::length(delta)<.000002f || best>1.f)break;
                    ankleGoals[side]+=glm::clamp(delta,glm::vec3(-.05f),glm::vec3(.05f));
                    leg.SolveAuthored(pose,ankleGoals[side],footBases[side],&pole);m_Legs.m_Rig.RefreshPalettes(pose);
                }
            }
            for(int iteration=0;iteration<12;++iteration){float penetration=0,retreat=0;
                std::vector<glm::vec3> surface;surface.reserve(ShoeVertices(side).size());
                auto overlap=[&](glm::vec3 p,float height,float e){
                    penetration=std::max(penetration,e);
                    if(!m_State.stairTravel.terrain && (planted || descendingSwing) && e>.00001f && height>level*Rise+.001f){const int higher=int(std::round(height/Rise));const float edge=Start+(higher-1)*Run;retreat=std::min(retreat,edge-p.x-.003f);}
                };
                for(size_t v=0;v<ShoeVertices(side).size();++v){const auto p=ShoeVertexPoint(pose,side,v);surface.push_back(p);const float height=Height(p.x,p.z);overlap(p,height,WalkGround()+height-p.y);}
                for(const auto triangle:m_StairShoeTriangles[side]){const auto hit=StairTriangleOverlap(surface[triangle[0]],surface[triangle[1]],surface[triangle[2]],WalkGround());overlap(hit.point,hit.height,hit.depth);}
                if(penetration<.00001f)break;
                // A cuff touching the next riser must retreat from its wall;
                // lifting the entire planted shoe would create a hovering sole.
                if(retreat<0)ankleGoals[side].x+=std::max(retreat,-.05f);
                else ankleGoals[side].y+=penetration+.00002f;
                leg.SolveAuthored(pose,ankleGoals[side],footBases[side],&pole);m_Legs.m_Rig.RefreshPalettes(pose);
                m_Stairs.clamped|=leg.m_Clamped;
            }
        }
    };
    for(int pass=0;pass<8;++pass){
        for(size_t side=0;side<2;++side)fitContact(side);
        if(!m_State.stairTravel.terrain || !m_State.stairsIK)break;
        glm::vec3 balance(0);
        const float standingWeight=!m_State.moveRequested?(!control.active?1.f:control.kind==3?StairCourse::Smooth(control.elapsed/control.stepDuration):0.f):0.f;
        if(standingWeight>0 && (pass==0 || standingWeight>.9999f)){
            const auto ankles=(glm::vec3(pose.world[m_Legs.m_Foot][3])+glm::vec3(pose.world[m_Legs.m_Other->m_Foot][3]))*.5f;
            const auto sourceOffset=glm::vec3(authoredWorld[m_Legs.m_Pelvis][3])-(glm::vec3(authoredWorld[m_Legs.m_Foot][3])+glm::vec3(authoredWorld[m_Legs.m_Other->m_Foot][3]))*.5f;
            balance=(ankles+sourceOffset-glm::vec3(pose.world[m_Legs.m_Pelvis][3]))*standingWeight;balance.y=0;
        }
        // Surface fitting can move an ankle after the initial reach solve.
        // Reconcile both legs with one shared pelvis height, then recheck the
        // deformed shoes. Never stretch a leg to satisfy a contact correction.
        float drop=0;
        for(size_t side=0;side<2;++side){const auto& leg=m_Legs.Leg(side);
            const auto hip=glm::vec3(pose.world[leg.m_Hip][3])+balance,delta=ankleGoals[side]-hip;
            const float radius=leg.m_Length*(authoredTerrain?.9999f:.9995f-.0145f*blend);
            drop=std::min(drop,ankleGoals[side].y+std::sqrt(std::max(0.f,radius*radius-delta.x*delta.x-delta.z*delta.z))-hip.y);
        }
        if(drop>=-.00001f && glm::length(balance)<.00001f)break;
        const glm::vec3 adjustment(balance.x,drop<-.00001f?drop-.00001f:0.f,balance.z);
        m_State.position+=adjustment;
        for(auto& world:pose.world)world[3]+=glm::vec4(adjustment,0);
        for(size_t side=0;side<2;++side){auto& leg=side==0?m_Legs:*m_Legs.m_Other;
            const auto pole=kneePole(side);
            leg.SolveAuthored(pose,ankleGoals[side],footBases[side],&pole);
        }
        m_Legs.m_Rig.RefreshPalettes(pose);
    }
    if(m_State.stairTravel.terrain)m_Stairs.clamped=m_Legs.m_Clamped || m_Legs.m_Other->m_Clamped;
    for(size_t side=0;side<2;++side){
        m_Stairs.clearance[side]=std::numeric_limits<float>::max();
        std::vector<glm::vec3> surface;
        for(size_t v=0;v<ShoeVertices(side).size();++v){const auto point=ShoeVertexPoint(pose,side,v);surface.push_back(point);m_Stairs.clearance[side]=std::min(m_Stairs.clearance[side],point.y-WalkGround()-Height(point.x,point.z));}
        if(m_State.manualStairs)for(const auto triangle:m_StairShoeTriangles[side]){const auto hit=StairTriangleOverlap(surface[triangle[0]],surface[triangle[1]],surface[triangle[2]],WalkGround());if(hit.depth>0)m_Stairs.clearance[side]=std::min(m_Stairs.clearance[side],-hit.depth);}
        const auto& solvedLeg=m_Legs.Leg(side);
        m_Stairs.error[side]=glm::length(glm::vec3(pose.world[solvedLeg.m_Foot][3])-ankleGoals[side]);
        m_Stairs.forefootActual[side]=ShoeVertexPoint(pose,side,toeVertices[side]);
        m_Stairs.pivotError[side]=glm::length(m_Stairs.forefootActual[side]-m_Stairs.forefootTarget[side]);
        const auto heel=ShoeVertexPoint(pose,side,heelVertices[side]);m_Stairs.heelPosition[side]=heel;
        m_Stairs.heelClearance[side]=heel.y-WalkGround()-Height(heel.x,heel.z);
        const auto& leg=m_Legs.Leg(side);
        const auto thigh=glm::normalize(glm::vec3(pose.world[leg.m_Knee][3]-pose.world[leg.m_Hip][3]));
        const auto calf=glm::normalize(glm::vec3(pose.world[leg.m_Foot][3]-pose.world[leg.m_Knee][3]));
        m_Stairs.kneeFlex[side]=glm::degrees(std::acos(glm::clamp(glm::dot(thigh,calf),-1.f,1.f)));
        if(m_State.manualStairs){
            const float t=control.active?control.elapsed/control.stepDuration:1;
            const bool landing=control.active && int(side)==control.side && t>=(control.descentDrops?.79999f:.89999f);
            const int level=landing?control.target:control.levels[side];const float surface=WalkGround()+level*Rise;
            m_Stairs.supportGap[side]=std::abs(ShoeMinimum(pose,side)-surface);
            unsigned sole=0,touching=0;
            for(size_t v=0;v<ShoeVertices(side).size();++v)if(ShoeVertexPoint(idle,side,v).y<=initial[side].y+.012f){++sole;const auto p=ShoeVertexPoint(pose,side,v);if(std::abs(p.y-surface)<.006f && std::abs(WalkGround()+Height(p.x,p.z)-surface)<.001f)++touching;}
            m_Stairs.supportCoverage[side]=sole?float(touching)/sole:0;
        }
    }
    if(m_State.manualStairs){
        const auto forward=glm::vec3(std::cos(facing),0,-std::sin(facing));
        const auto& w=pose.world;
        m_Stairs.legLead=glm::dot(glm::vec3(w[m_Legs.m_Foot][3]-w[m_Legs.m_Hip][3]-w[m_Legs.m_Other->m_Foot][3]+w[m_Legs.m_Other->m_Hip][3]),forward);
        auto hand=[&](int arm){for(size_t n=0;n<m_Legs.m_Rig.nodes.size();++n)if(m_Legs.m_Rig.nodes[n].name.rfind("Hand.",0)==0)for(int p=int(n);p>=0;p=m_Legs.m_Rig.nodes[p].parent)if(p==arm)return int(n);throw std::runtime_error("Missing stair hand endpoint");};
        const int left=m_Legs.m_UpperArms[0],right=m_Legs.m_UpperArms[1];
        m_Stairs.oppositeArmLead=glm::dot(glm::vec3(w[hand(right)][3]-w[right][3]-w[hand(left)][3]+w[left][3]),forward);
    }
    for(size_t i=0;i<pose.world.size();++i)if(pose.world[i]!=previous[i]){m_State.poseRevision=(m_State.poseRevision+1)&0xffffffu;break;}
    m_Legs.m_Last=pose;m_Legs.m_Other->m_Last=pose;
}

bool CharacterLocomotion::CalibrateWalkStride(){
    if(!m_State.authored)throw std::runtime_error("Stride fitting requires authored walking");
    const auto& samples=WalkTrajectory(240);float sum=0;int valid=0;
    for(size_t side=0;side<2;++side){
        size_t front=0,rear=0;
        auto along=[&](size_t i){return glm::dot(samples[i].feet[side],m_BaseForward);};
        for(size_t i=1;i+1<samples.size();++i){if(along(i)>along(front))front=i;if(along(i)<along(rear))rear=i;}
        const float fraction=float((rear+240-front)%240)/240.f;
        const float stroke=along(front)-along(rear);
        if(fraction>.2f && stroke>.1f){sum+=stroke/(fraction*(LoopEnd()-m_State.loopStart));++valid;}
    }
    if(!valid){m_State.autoStride=false;return false;}
    m_State.referenceSpeed=glm::clamp(sum/valid,.05f,2.f);m_State.autoStride=true;return true;
}

void CharacterLocomotion::CalibrateStairArmPhase(){
    constexpr int samples=240;
    auto hand=[&](int arm){for(size_t n=0;n<m_Legs.m_Rig.nodes.size();++n){if(m_Legs.m_Rig.nodes[n].name.rfind("Hand.",0)!=0)continue;for(int p=int(n);p>=0;p=m_Legs.m_Rig.nodes[p].parent)if(p==arm)return int(n);}throw std::runtime_error("Stair arm chain has no hand endpoint");};
    const int left=m_Legs.m_UpperArms[0],right=m_Legs.m_UpperArms[1],lh=hand(left),rh=hand(right);
    std::array<float,samples> signal{},legLead{};
    for(int i=0;i<samples;++i){
        const auto pose=m_Legs.m_Rig.Sample(m_WalkClip,m_State.loopStart+(LoopEnd()-m_State.loopStart)*i/samples,false);
        signal[size_t(i)]=glm::dot(glm::vec3(pose.world[rh][3]-pose.world[right][3]-pose.world[lh][3]+pose.world[left][3]),m_BaseForward);
        const float step=i*2.f/samples,phase=step-std::floor(step);
        const float travel=StairCourse::Smooth(std::min(1.f,phase/.72f));
        legLead[size_t(i)]=int(step)%2==0?2*travel-1:1-2*travel;
    }
    float best=-std::numeric_limits<float>::max();int offset=0;
    for(int shift=0;shift<samples;++shift){float score=0;for(int i=0;i<samples;++i)score+=signal[size_t((i+shift)%samples)]*legLead[size_t(i)];if(score>best){best=score;offset=shift;}}
    m_StairArmPhase=float(offset)/samples;
}
