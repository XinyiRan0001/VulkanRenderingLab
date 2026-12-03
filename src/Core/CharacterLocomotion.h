#pragma once
#include "LegIK.h"
#include "PoseControls.h"
#include <array>
#include <cstdint>
#include <cmath>
#include <utility>

// CPU-only state can survive swapchain rebuilds independently of GPU resources.
class CharacterLocomotion {
public:
    struct Foot {
        glm::vec3 contact{},start{},goal{};
        float yaw=0,startYaw=0,goalYaw=0,elapsed=0;
    };
    enum class ReleaseReason {None,Window,Stop,Turn,Reach};
    static const char* ReleaseName(ReleaseReason r){switch(r){case ReleaseReason::Stop:return "stop";case ReleaseReason::Turn:return "turn";case ReleaseReason::Reach:return "reach";case ReleaseReason::Window:return "swing";default:return "holding";}}
    struct FootLock {
        glm::vec3 anchor{};
        float weight=0,heading=0;
        bool blocked=false;
        ReleaseReason reason=ReleaseReason::None;
        size_t vertex=0;
        bool support=false,valid=false;
    };
    struct State {
        bool authored=false,loopPreview=false;
        bool moveRequested=false,routeMode=false;
        double routeTime=0;
        unsigned turnReleases=0,stopReleases=0,reachReleases=0;
        float loopStart=0,loopEnd=-1;
        bool contactLabels=false,authoredFootLock=false;
        std::array<FootLock,2> locks{};
        float lockPelvisY=0;
        float groundOffset=0;
        std::array<glm::vec2,2> supportWindows{{{.62f,.22f},{.12f,.66f}}};
        float walkTime=0,walkBlend=0,referenceSpeed=1.25f;
        glm::vec3 position{};
        float yaw=0,speed=0,blend=0,distance=0;
        std::array<Foot,2> feet{};
        int active=-1,next=0;
        unsigned steps=0;
        uint32_t poseRevision=0;
    };
    explicit CharacterLocomotion(LegIK& legs);
    void Update(float seconds,glm::vec3 direction,bool ik=true);
    void Reset();
    void SetAuthoredWalking(bool enabled);
    void SetReferenceSpeed(float speed);
    float WalkDuration() const;
    float LoopEnd() const{return m_State.loopEnd<0?WalkDuration():m_State.loopEnd;}
    void SetLoopRange(float start,float end);
    void SetLoopPreview(bool enabled);
    void SeekWalk(float clipTime);
    struct WalkSample {float time=0;std::array<glm::vec3,2> feet{};std::array<float,2> shoeMinY{};};
    const std::vector<WalkSample>& WalkTrajectory(int intervals=120) const;
    float WalkGround() const{return m_Legs.GroundHeight();}
    float ContactGround() const{return WalkGround()+m_State.groundOffset;}
    float WalkPhase() const{return std::fmod(m_State.walkTime/(LoopEnd()-m_State.loopStart),1.f);}
    void SetContactGround(float offset);
    void SetContactWindow(size_t side,float start,float end);
    void SetContactLabels(bool enabled);
    static bool InContactWindow(float phase,glm::vec2 window);
    bool ContactLabelsActive() const{return m_State.authored && m_State.contactLabels && (m_State.loopPreview || m_State.walkBlend>.99f);}
    bool DraftSupport(size_t side) const{return InContactWindow(WalkPhase(),m_State.supportWindows.at(side));}
    std::array<glm::vec3,2> AuthoredFeet() const;
    std::array<float,2> AuthoredShoeHeights() const;
    void SetContactSkinning(bool dual){if(m_ContactDual!=dual){m_ContactDual=dual;m_TrackIntervals=0;ClearFootLocks();}}
    void SetAuthoredFootLock(bool enabled);
    static constexpr double RouteDuration=12.5;
    static glm::vec3 RouteInput(double time);
    static const char* RouteStage(double time);
    void StartRoute(bool footLock);
    void StopRoute(){m_State.routeMode=false;}

    struct LockDiagnostics {std::array<float,2> error{},sourceError{},reach{},weight{};std::array<bool,2> clamped{};float pelvis=0;};
    const LockDiagnostics& FootLockDiagnostics() const{return m_LockDiagnostics;}


    State Snapshot() const{return m_State;}
    void Restore(const State& state);
    const RigPose& Pose() const{return m_Legs.LastPose();}
    const State& Current() const{return m_State;}
    void SetPoseSettings(const PoseSettings& settings);
    void FitStandingPose();
    const PoseSettings& Settings() const{return m_Settings;}
    enum class FootPhase {Flat,ToeOff,Swing,HeelStrike};
    static const char* PhaseName(FootPhase phase){
        switch(phase){case FootPhase::ToeOff:return "TOE";case FootPhase::Swing:return "AIR";case FootPhase::HeelStrike:return "HEEL";default:return "FLAT";}
    }
    struct Diagnostics {
        float contactError=0,reach[2]={0,0},automaticDrop=0,pitch[2]={0,0},clearance[2]={0,0};
        float stanceWidth=0,bodyForeAft=0,bodyTilt=0;
        float kneeFlex[2]={0,0};
        float automaticHeight=0;
        FootPhase phase[2]={FootPhase::Flat,FootPhase::Flat};bool clamped=false;
    };
    const Diagnostics& PostureDiagnostics() const{return m_Diagnostics;}
private:
    LegIK& m_Legs;
    State m_State;
    PoseSettings m_Settings;
    Diagnostics m_Diagnostics;
    float m_ArmSwing=0;
    glm::vec3 m_BaseForward{1,0,0};
    float m_BaseForeAft=0,m_BaseTilt=0;
    int m_ReferenceTop=-1;
    static constexpr float StepDuration=.38f,MaxSpeed=.35f;
    struct FootPose {glm::vec3 contact{},pivot{};glm::mat4 rotation{1};FootPhase phase=FootPhase::Flat;float pitch=0;};
    FootPose SampleFoot(size_t side) const;
    float TotalStepTime() const{return StepDuration+2*m_Settings.values[PoseSettings::RollTime];}
    void Tick(float seconds,glm::vec3 direction);
    void Evaluate(bool ik);
    void EvaluateAuthored(float dt=0);
    void ApplyAuthoredLocks(RigPose&,float dt);
    void ClearFootLocks(){m_State.locks={};m_State.lockPelvisY=0;}
    LockDiagnostics m_LockDiagnostics;
    size_t m_IdleClip=0,m_WalkClip=0;
    mutable std::vector<WalkSample> m_WalkTrajectory;
    mutable float m_TrackStart=-1,m_TrackEnd=-1;
    mutable int m_TrackIntervals=0;
    bool m_ContactDual=true;
    std::array<std::vector<std::pair<size_t,size_t>>,2> m_ShoeVertices;
    float ShoeMinimum(const RigPose&,size_t side,glm::vec3* point=nullptr) const;
    glm::vec3 ShoeVertexPoint(const RigPose&,size_t side,size_t index) const;
    glm::mat4 Frame(glm::vec3 position,float yaw) const;
    glm::vec3 Ideal(size_t side,glm::vec3 position,float yaw) const;
};
