#include "CharacterLocomotion.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <functional>

namespace {
float Ease(float t){t=glm::clamp(t,0.f,1.f);return t*t*t*(10+t*(-15+6*t));}
float Integral(float t){return t-2.5f*std::pow(t,4)+3.f*std::pow(t,5)-std::pow(t,6);}
glm::quat Rotation(glm::mat4 m){for(int c=0;c<3;++c)m[c]/=glm::length(glm::vec3(m[c]));if(glm::determinant(glm::mat3(m))<0)m[0]=-m[0];return glm::normalize(glm::quat_cast(glm::mat3(m)));}
glm::mat4 Mix(const glm::mat4& a,const glm::mat4& b,float t){
    glm::vec3 sa,sb;for(int c=0;c<3;++c){sa[c]=glm::length(glm::vec3(a[c]));sb[c]=glm::length(glm::vec3(b[c]));}
    if(glm::determinant(glm::mat3(a))<0)sa.x=-sa.x;if(glm::determinant(glm::mat3(b))<0)sb.x=-sb.x;
    return glm::translate(glm::mat4(1),glm::mix(glm::vec3(a[3]),glm::vec3(b[3]),t))*glm::mat4_cast(glm::slerp(Rotation(a),Rotation(b),t))*glm::scale(glm::mat4(1),glm::mix(sa,sb,t));
}
float Degrees(const glm::mat4& a,const glm::mat4& b){return glm::degrees(2*std::acos(glm::clamp(std::abs(glm::dot(Rotation(a),Rotation(b))),0.f,1.f)));}
void Compose(const AnimationRig& rig,const std::vector<glm::mat4>& locals,std::vector<glm::mat4>& worlds){
    std::vector<bool> done(locals.size(),false);std::function<void(size_t)> visit=[&](size_t n){if(done[n])return;const int parent=rig.nodes[n].parent;if(parent>=0)visit(size_t(parent));worlds[n]=(parent<0?glm::mat4(1):worlds[parent])*locals[n];done[n]=true;};
    for(size_t n=0;n<locals.size();++n)visit(n);
}
}

void CharacterLocomotion::SetPhaseStopping(bool enabled){
    if(enabled && (!m_State.authored || m_State.sourcePreview || m_State.authoredFootLock))throw std::runtime_error("Phase stopping requires controlled authored walking");
    m_State.phaseStopping=enabled;m_State.phaseStop={};Evaluate(true);
}
void CharacterLocomotion::SetStopCorrectionLimits(float ankle,float joints){
    if(!std::isfinite(ankle) || ankle<0 || ankle>.15f || !std::isfinite(joints) || joints<0 || joints>25)throw std::runtime_error("Invalid stop correction budget");
    m_State.stopAnkleLimit=ankle;m_State.stopJointLimit=joints;Evaluate(true);
}
std::array<float,2> CharacterLocomotion::PhaseLandingPoints() const{
    std::array<float,2> result{},best{{1e9f,1e9f}};
    // Search the early overlap of the two draft stance windows. Prefer the
    // authored pose with both soles near the plane, rather than a new pose.
    for(size_t side=0;side<2;++side){
        result[side]=std::fmod(m_State.supportWindows[side].x+.03f,1.f);
        for(int i=0;i<240;++i){const float phase=i/240.f;
            if(!InContactWindow(phase,m_State.supportWindows[0]) || !InContactWindow(phase,m_State.supportWindows[1]) || std::fmod(phase-m_State.supportWindows[side].x+1,1.f)>.14f)continue;
            const auto pose=m_Legs.m_Rig.Sample(m_WalkClip,m_State.loopStart+phase*(LoopEnd()-m_State.loopStart),false);
            const float score=std::abs(ShoeMinimum(pose,0)-ContactGround())+std::abs(ShoeMinimum(pose,1)-ContactGround());
            if(score<best[side]){best[side]=score;result[side]=phase;}
        }
    }
    return result;
}
void CharacterLocomotion::CapturePhaseContact(const RigPose& pose,size_t side){
    auto& contact=m_State.phaseStop.contacts[side];float low=std::numeric_limits<float>::max();
    for(size_t v=0;v<m_ShoeVertices[side].size();++v){const auto p=ShoeVertexPoint(pose,side,v);if(p.y<low){low=p.y;contact.vertex=v;contact.anchor=p;}}
    contact.anchor.y=ContactGround();contact.valid=true;
}
void CharacterLocomotion::BeginPhaseStop(){
    auto& p=m_State.phaseStop;p={};p.stage=State::PhaseStop::FinishStep;
    p.origin=m_State.position;p.initialSpeed=m_State.speed;p.initialBlend=m_State.walkBlend;p.initialYaw=m_State.yaw;
    p.startTime=m_State.walkTime;const auto candidates=PhaseLandingPoints();float remaining=2;
    for(int side=0;side<2;++side){const float d=std::fmod(candidates[side]-WalkPhase()+1,1.f);if(d<remaining){remaining=d;p.landingSide=side;}}
    p.advance=remaining*(LoopEnd()-m_State.loopStart);
    p.duration=std::max(.12f,2*p.advance*m_State.referenceSpeed/std::max(.01f,p.initialSpeed));
    p.standingTime=std::fmod(p.startTime+p.advance,LoopEnd()-m_State.loopStart);
    CapturePhaseContact(Pose(),1-p.landingSide);
}
void CharacterLocomotion::CapturePhaseResume(){
    auto& p=m_State.phaseStop;const auto& pose=Pose();p.resumeLocals.resize(pose.world.size());p.resumeMorphs=pose.morphWeights;
    const auto inverse=glm::inverse(Frame(m_State.position,m_State.yaw+std::atan2(m_BaseForward.z,m_BaseForward.x)));
    for(size_t n=0;n<pose.world.size();++n){const int parent=m_Legs.m_Rig.nodes[n].parent;p.resumeLocals[n]=parent<0?inverse*pose.world[n]:glm::inverse(pose.world[parent])*pose.world[n];}
}
bool CharacterLocomotion::BeginGatherStep(){
    auto& p=m_State.phaseStop;const auto& rig=m_Legs.m_Rig;const auto& pose=Pose();
    p.gatherSide=1-p.landingSide;const size_t support=p.landingSide;
    auto neutral=GroundedIdlePose();const auto frame=Frame(m_State.position,m_State.yaw+std::atan2(m_BaseForward.z,m_BaseForward.x));
    for(auto& world:neutral.world)world=frame*world;rig.RefreshPalettes(neutral);
    for(size_t side=0;side<2;++side){p.gatherStart[side]=pose.world[m_Legs.Leg(side).m_Foot];p.gatherGoal[side]=neutral.world[m_Legs.Leg(side).m_Foot];}
    // Place the neutral footprint around the newly landed support foot. The
    // trailing foot moves; the support's horizontal contact remains fixed.
    const auto offset=glm::vec3(p.gatherStart[support][3]-p.gatherGoal[support][3]);
    for(size_t side=0;side<2;++side){p.gatherGoal[side][3]+=glm::vec4(offset.x,ContactGround()-ShoeMinimum(neutral,side),offset.z,0);}
    const float travel=glm::length(glm::vec3(p.gatherGoal[p.gatherSide][3]-p.gatherStart[p.gatherSide][3]));
    if(travel<.10f || travel>m_Legs.m_Length*.9f)return false;
    CapturePhaseResume();p.gatherLocals=p.resumeLocals;p.gatherBend=CaptureKneeBends();
    p.gatherOrigin=m_State.position;p.gatherFinish=glm::clamp(m_State.position+glm::vec3(offset.x,0,offset.z),glm::vec3(-6),glm::vec3(6));
    const auto lateral=glm::vec3(std::sin(m_State.yaw),0,std::cos(m_State.yaw));
    p.gatherShift=glm::mix(p.gatherOrigin,p.gatherFinish,.4f)+lateral*(support==0?-.025f:.025f);
    p.gatherDuration=glm::clamp(.32f+travel*.35f,.35f,.8f);p.gatherPlanned=true;p.stage=State::PhaseStop::WeightShift;p.elapsed=0;
    for(size_t side=0;side<2;++side){CapturePhaseContact(pose,side);p.contacts[side].anchor=ShoeVertexPoint(pose,side,p.contacts[side].vertex);}
    return true;
}
bool CharacterLocomotion::TickPhaseStop(float dt,glm::vec3 input){
    using P=State::PhaseStop;auto& p=m_State.phaseStop;
    if(!m_State.authored || !m_State.phaseStopping || m_State.authoredFootLock || m_State.loopPreview)return false;
    const bool moving=glm::length(input)>.001f;
    if(p.stage==P::None){if(!moving && m_State.speed>m_State.referenceSpeed*.25f && m_State.walkBlend>.95f)BeginPhaseStop();else return false;}
    if(moving && p.stage!=P::Resume){CapturePhaseResume();p.stage=P::Resume;p.elapsed=0;p.duration=.22f;p.returnToStand=false;}
    if(p.stage==P::Resume){
        if(!moving && !p.returnToStand){CapturePhaseResume();p.elapsed=0;p.returnToStand=true;p.origin=m_State.position;p.initialSpeed=m_State.speed;p.initialYaw=m_State.yaw;}
        p.elapsed=std::min(p.duration,p.elapsed+dt);
        if(!p.returnToStand){if(p.elapsed>=p.duration)p={};return false;}
        const float s=p.elapsed/p.duration;const auto old=m_State.position;
        m_State.position=p.origin+glm::vec3(std::cos(p.initialYaw),0,-std::sin(p.initialYaw))*(p.initialSpeed*p.duration*Integral(s));
        m_State.distance+=glm::length(m_State.position-old);m_State.speed=p.initialSpeed*(1-Ease(s));m_State.walkTime=p.standingTime;m_State.walkBlend=0;
        if(p.elapsed>=p.duration){
            if(p.gatherPlanned){const auto shift=m_State.position-p.gatherFinish;for(auto& target:p.gatherGoal)target[3]+=glm::vec4(shift,0);p.gatherFinish=m_State.position;}
            p.stage=P::Stand;p.contacts={};p.landed=false;
        }
        return true;
    }
    if(p.stage==P::FinishStep){
        p.elapsed=std::min(p.duration,p.elapsed+dt);const float s=p.elapsed/p.duration;const auto old=m_State.position;
        m_State.position=p.origin+glm::vec3(std::cos(p.initialYaw),0,-std::sin(p.initialYaw))*(p.initialSpeed*p.duration*Integral(s));
        m_State.position=glm::clamp(m_State.position,glm::vec3(-6),glm::vec3(6));m_State.distance+=glm::length(m_State.position-old);
        m_State.speed=p.initialSpeed*(1-Ease(s));m_State.walkTime=std::fmod(p.startTime+2*p.advance*Integral(s),LoopEnd()-m_State.loopStart);m_State.walkBlend=p.initialBlend;m_State.yawRate=0;
        if(p.elapsed>=p.duration){p.stage=P::Settle;p.elapsed=0;m_State.walkTime=p.standingTime;m_State.speed=0;}
    }else if(p.stage==P::Settle){p.elapsed=std::min(.25f,p.elapsed+dt);m_State.walkBlend=p.initialBlend*(1-Ease(p.elapsed/.25f));if(p.elapsed>=.25f){EvaluateAuthored(0);if(!m_State.gatherFeet || !BeginGatherStep())p.stage=P::Stand;}}
    else if(p.stage==P::WeightShift || p.stage==P::Gather || p.stage==P::Balance){
        const float duration=p.stage==P::WeightShift?.18f:p.stage==P::Gather?p.gatherDuration:.18f;
        p.elapsed=std::min(duration,p.elapsed+dt);const auto previous=m_State.position;
        if(p.stage==P::WeightShift)m_State.position=glm::mix(p.gatherOrigin,p.gatherShift,Ease(p.elapsed/duration));
        else if(p.stage==P::Gather)m_State.position=glm::mix(p.gatherShift,p.gatherFinish,Ease(p.elapsed/duration));
        m_State.distance+=glm::length(m_State.position-previous);m_State.speed=0;m_State.walkBlend=0;
        // Evaluate the exact endpoint before changing stages. The generated
        // step and its captured contacts survive rendering and snapshots.
        if(p.elapsed>=duration){EvaluateAuthored(0);p.stage=p.stage==P::WeightShift?P::Gather:p.stage==P::Gather?P::Balance:P::Stand;p.elapsed=0;}
    }
    else {m_State.speed=0;m_State.walkBlend=0;}
    return true;
}
RigPose CharacterLocomotion::PhaseStopPose() const{
    using P=State::PhaseStop;const auto& p=m_State.phaseStop;const auto& rig=m_Legs.m_Rig;
    auto pose=rig.Blend(m_IdleClip,0,m_WalkClip,m_State.loopStart+m_State.walkTime,m_State.loopPreview?1.f:m_State.walkBlend,false);
    if(p.gatherPlanned && (p.stage!=P::Resume || p.returnToStand)){
        const auto neutral=GroundedIdlePose();std::vector<glm::mat4> locals(pose.world.size());
        const float t=p.stage==P::WeightShift?0:p.stage==P::Gather?Ease(p.elapsed/p.gatherDuration):1;
        for(size_t n=0;n<locals.size();++n){const int parent=rig.nodes[n].parent;const auto target=parent<0?neutral.world[n]:glm::inverse(neutral.world[parent])*neutral.world[n];locals[n]=Mix(p.gatherLocals[n],target,t);}
        Compose(rig,locals,pose.world);pose.morphWeights=neutral.morphWeights;
    }else if(p.stage==P::Settle || p.stage==P::Stand || (p.stage==P::Resume && p.returnToStand)){
        const auto source=rig.Sample(m_WalkClip,m_State.loopStart+p.standingTime,false);const auto body=pose.world;
        // Keep pelvis, legs and garment bones in their landing configuration.
        // Settling the torso must not drag the feet through Idle's wider stance.
        std::vector<glm::mat4> locals(pose.world.size());
        for(size_t n=0;n<pose.world.size();++n){bool keep=false;
            for(int ancestor=m_Legs.m_Pelvis;ancestor>=0;ancestor=rig.nodes[ancestor].parent)if(ancestor==int(n))keep=true;
            for(int ancestor=int(n);ancestor>=0;ancestor=rig.nodes[ancestor].parent){const auto& name=rig.nodes[ancestor].name;
                if(ancestor==m_Legs.m_Hip || ancestor==m_Legs.m_Other->m_Hip || name.find("Skirt")!=std::string::npos || name.find("Hem")!=std::string::npos)keep=true;}
            const int parent=rig.nodes[n].parent;const auto& worlds=keep?source.world:body;
            locals[n]=parent<0?worlds[n]:glm::inverse(worlds[parent])*worlds[n];
        }
        Compose(rig,locals,pose.world);
    }
    if(p.stage==P::Resume && p.resumeLocals.size()==pose.world.size()){
        const auto target=pose.world;const float weight=Ease(p.elapsed/p.duration);
        std::vector<glm::mat4> locals(target.size());
        for(size_t n=0;n<target.size();++n){const int parent=rig.nodes[n].parent;const auto local=parent<0?target[n]:glm::inverse(target[parent])*target[n];locals[n]=Mix(p.resumeLocals[n],local,weight);}
        Compose(rig,locals,pose.world);
        for(size_t n=0;n<pose.morphWeights.size();++n)for(size_t k=0;k<pose.morphWeights[n].size();++k)pose.morphWeights[n][k]=glm::mix(p.resumeMorphs[n][k],pose.morphWeights[n][k],weight);
    }
    return pose;
}
void CharacterLocomotion::ApplyPhaseContacts(RigPose& pose){
    using P=State::PhaseStop;auto& p=m_State.phaseStop;m_StopDiagnostics={};
    if(p.stage==P::None || p.stage==P::Resume)return;
    if(p.gatherPlanned){ApplyGatherStep(pose);return;}
    const auto& rig=m_Legs.m_Rig;
    if(p.stage!=P::FinishStep && !p.landed){for(size_t side=0;side<2;++side)if(!p.contacts[side].valid)CapturePhaseContact(pose,side);p.landed=true;}
    for(size_t side=0;side<2;++side){
        const auto& contact=p.contacts[side];auto& leg=side?*m_Legs.m_Other:m_Legs;const RigPose base=pose;
        auto delta=contact.valid?contact.anchor-ShoeVertexPoint(base,side,contact.vertex):glm::vec3(0,std::max(0.f,ContactGround()-ShoeMinimum(base,side)),0);
        const float influence=p.stage==P::FinishStep?Ease(p.elapsed/.12f):1;
        const float limit=m_State.stopAnkleLimit*influence;const float requested=glm::length(delta);
        if(requested>limit && requested>0)delta*=limit/requested;
        if(glm::length(delta)>1e-6f && m_State.stopJointLimit>0){
            auto basis=base.world[leg.m_Foot];auto pole=glm::vec3(base.world[leg.m_Knee][3]);
            leg.SolveAuthored(pose,glm::vec3(basis[3])+delta,basis,&pole);
            const RigPose solved=pose;float weight=1;
            auto local=[&](const RigPose& a,int node){const int parent=rig.nodes[node].parent;return parent<0?a.world[node]:glm::inverse(a.world[parent])*a.world[node];};
            for(int joint:{leg.m_Hip,leg.m_Knee}){const float angle=Degrees(local(base,joint),local(solved,joint));if(angle>0)weight=std::min(weight,m_State.stopJointLimit*influence/angle);}
            // Recompose the leg's local transforms and reduce the shared blend
            // until nonlinear FK also respects the ankle displacement budget.
            for(int attempt=0;attempt<12;++attempt){pose=base;
                std::vector<glm::mat4> locals(pose.world.size());
                for(size_t n=0;n<pose.world.size();++n){bool descendant=false;for(int j=int(n);j>=0;j=rig.nodes[j].parent)if(j==leg.m_Hip){descendant=true;break;}
                    locals[n]=descendant?Mix(local(base,int(n)),local(solved,int(n)),weight):local(base,int(n));}
                Compose(rig,locals,pose.world);
                const auto ankle=glm::vec3(pose.world[leg.m_Foot][3]);auto target=basis;target[3]=glm::vec4(ankle,1);leg.TransformSubtree(pose,leg.m_Foot,target*glm::inverse(pose.world[leg.m_Foot]));
                float actualAngle=0;for(int joint:{leg.m_Hip,leg.m_Knee})actualAngle=std::max(actualAngle,Degrees(local(base,joint),local(pose,joint)));
                if(glm::length(ankle-glm::vec3(basis[3]))<=limit+1e-5f && actualAngle<=m_State.stopJointLimit*influence+.01f)break;
                weight*=.5f;if(attempt==11)pose=base;
            }
        }
        rig.RefreshPalettes(pose);
        m_StopDiagnostics.ankleCorrection[side]=glm::length(glm::vec3(pose.world[leg.m_Foot][3]-base.world[leg.m_Foot][3]));
        for(int joint:{leg.m_Hip,leg.m_Knee}){const int parent=rig.nodes[joint].parent;m_StopDiagnostics.jointCorrection[side]=std::max(m_StopDiagnostics.jointCorrection[side],Degrees(glm::inverse(base.world[parent])*base.world[joint],glm::inverse(pose.world[parent])*pose.world[joint]));}
        m_StopDiagnostics.contactError[side]=contact.valid?glm::length(contact.anchor-ShoeVertexPoint(pose,side,contact.vertex)):std::max(0.f,ContactGround()-ShoeMinimum(pose,side));
        m_StopDiagnostics.clearance[side]=ShoeMinimum(pose,side)-ContactGround();
        m_StopDiagnostics.limited[side]=requested>limit+.001f || m_StopDiagnostics.contactError[side]>.01f;
    }
}

void CharacterLocomotion::ApplyGatherStep(RigPose& pose){
    using P=State::PhaseStop;auto& p=m_State.phaseStop;const auto& rig=m_Legs.m_Rig;
    const float s=p.stage==P::WeightShift?0:p.stage==P::Gather?glm::clamp(p.elapsed/p.gatherDuration,0.f,1.f):1;
    const float weight=Ease(s);const size_t support=1-p.gatherSide;
    std::array<glm::mat4,2> targets;
    rig.RefreshPalettes(pose);
    for(size_t side=0;side<2;++side){
        targets[side]=Mix(p.gatherStart[side],p.gatherGoal[side],weight);
        auto& leg=side?*m_Legs.m_Other:m_Legs;
        if(side==support && p.contacts[side].valid){
            const auto point=ShoeVertexPoint(pose,side,p.contacts[side].vertex);
            const auto offset=glm::mat3(targets[side])*glm::inverse(glm::mat3(pose.world[leg.m_Foot]))*(point-glm::vec3(pose.world[leg.m_Foot][3]));
            auto anchor=p.contacts[side].anchor;
            const float lift=p.stage==P::WeightShift?Ease(p.elapsed/.18f):1;
            anchor.y=glm::mix(anchor.y,ContactGround(),lift);targets[side][3]=glm::vec4(anchor-offset,1);
        }else targets[side][3].y+=std::min(.09f,glm::length(glm::vec3(p.gatherGoal[side][3]-p.gatherStart[side][3]))*.2f)*16*s*s*(1-s)*(1-s);
    }
    // A planned step is a new pose target, not contact-error correction against
    // the frozen walking frame. Keep this displacement separate in diagnostics.
    float drop=0;
    for(size_t side=0;side<2;++side){const auto& leg=m_Legs.Leg(side);const auto hip=glm::vec3(pose.world[leg.m_Hip][3]);const auto delta=glm::vec3(targets[side][3])-hip;const float radius=leg.m_Length*.997f;
        drop=std::min(drop,targets[side][3].y+std::sqrt(std::max(0.f,radius*radius-delta.x*delta.x-delta.z*delta.z))-hip.y);}
    if(drop<0)m_Legs.TransformSubtree(pose,m_Legs.m_Pelvis,glm::translate(glm::mat4(1),{0,std::max(drop,-.12f),0}));
    for(size_t side=0;side<2;++side){auto& leg=side?*m_Legs.m_Other:m_Legs;const auto hip=glm::vec3(pose.world[leg.m_Hip][3]);
        const auto forward=glm::vec3(std::cos(m_State.yaw),0,-std::sin(m_State.yaw));const auto bend=glm::mix(p.gatherBend[side],forward,weight);
        const auto pole=hip+bend*leg.m_Length;leg.SolveAuthored(pose,glm::vec3(targets[side][3]),targets[side],&pole);rig.RefreshPalettes(pose);
        const float penetration=std::max(0.f,ContactGround()-ShoeMinimum(pose,side));
        if(penetration>0){targets[side][3].y+=penetration;leg.SolveAuthored(pose,glm::vec3(targets[side][3]),targets[side],&pole);rig.RefreshPalettes(pose);}
        m_StopDiagnostics.plannedTravel[side]=glm::length(glm::vec3(targets[side][3]-p.gatherStart[side][3]));
        m_StopDiagnostics.placementError[side]=glm::length(glm::vec3(pose.world[leg.m_Foot][3]-targets[side][3]));
        m_StopDiagnostics.contactError[side]=side==support && p.contacts[side].valid?glm::length(ShoeVertexPoint(pose,side,p.contacts[side].vertex)-glm::vec3(p.contacts[side].anchor.x,ContactGround(),p.contacts[side].anchor.z)):m_StopDiagnostics.placementError[side];
        m_StopDiagnostics.clearance[side]=ShoeMinimum(pose,side)-ContactGround();
        m_StopDiagnostics.limited[side]=m_StopDiagnostics.placementError[side]>.01f;
    }
    const auto forward=glm::vec3(std::cos(m_State.yaw),0,-std::sin(m_State.yaw));
    m_StopDiagnostics.stanceGap=std::abs(glm::dot(glm::vec3(pose.world[m_Legs.m_Foot][3]-pose.world[m_Legs.m_Other->m_Foot][3]),forward));
}
