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
        glm::vec3 anchor{},bendDirection{};
        bool bendValid=false;
        float weight=0,heading=0,groundLift=0;
        bool blocked=false;
        ReleaseReason reason=ReleaseReason::None;
        size_t vertex=0;
        bool support=false,valid=false;
    };
    struct State {
        struct PhaseStop {
            enum Stage {None,FinishStep,Settle,Stand,Resume,WeightShift,Gather,Balance};
            Stage stage=None;
            float elapsed=0,duration=.3f,startTime=0,advance=0,initialSpeed=0,initialBlend=1;
            float initialYaw=0,initialYawRate=0,standingTime=0;
            int landingSide=0;
            bool returnToStand=false,landed=false;
            glm::vec3 origin{};
            std::array<FootLock,2> contacts{};
            std::vector<glm::mat4> resumeLocals;
            std::vector<std::vector<float>> resumeMorphs;
            bool gatherPlanned=false;
            glm::vec3 gatherOrigin{},gatherShift{},gatherFinish{};
            float gatherDuration=.5f;
            int gatherSide=0;
            std::array<glm::mat4,2> gatherStart{{glm::mat4(1),glm::mat4(1)}},gatherGoal{{glm::mat4(1),glm::mat4(1)}};
            std::array<glm::vec3,2> gatherBend{};
            std::vector<glm::mat4> gatherLocals;
        } phaseStop;
        bool phaseStopping=false;
        bool gatherFeet=true;
        float stopAnkleLimit=.08f,stopJointLimit=12.f;
        struct StartPlan {
            enum Stage {None,Step,Handoff};
            Stage stage=None;
            float elapsed=0,duration=.5f,landingPhase=0,initialBlend=0;
            int swing=0;
            glm::vec3 direction{};
            std::array<glm::vec3,2> bend{{{1,0,0},{1,0,0}}};
            std::array<glm::mat4,2> start{{glm::mat4(1),glm::mat4(1)}},goal{{glm::mat4(1),glm::mat4(1)}};
            std::vector<glm::mat4> locals,landingLocals;
        } start;
        // A stop owns its world-space feet until both have landed. Included in
        // snapshots so rebuilds never recapture a foot in the middle of a step.
        struct StopPlan {
            enum Stage {None,Landing,Closing,Settling,Standing,Restarting};
            Stage stage=None;
            float elapsed=0,landingDuration=.3f,initialSpeed=0,initialBlend=0;
            float initialYaw=0,initialYawRate=0;
            int swing=0;
            glm::vec3 origin{},finish{};
            std::array<glm::vec3,2> bend{{{1,0,0},{1,0,0}}};
            std::array<glm::mat4,2> start{{glm::mat4(1),glm::mat4(1)}},goal{{glm::mat4(1),glm::mat4(1)}};
            std::vector<glm::mat4> locals;
        } stop;
        bool authored=false,loopPreview=false,sourcePreview=false;
        bool stairs=false,stairsIK=true,stairToeOff=true;
        bool manualStairs=false;
        struct StairTravel {
            enum Stage {Ground,Approach,Entry,Steps,Exit,Platform,DescentApproach};
            bool enabled=false;
            bool terrain=false;
            bool blocked=false,entryAvailable=false;
            bool platform=false;
            Stage stage=Ground;
            float elapsed=0,groundHeading=0;
            float swingHeight=0;
            float sourceGround=0;
            glm::vec3 fromBody{};
            std::vector<glm::mat4> fromLocals;
            std::array<glm::mat4,2> fromFeet{{glm::mat4(1),glm::mat4(1)}};
            unsigned entries=0,exits=0;
            unsigned platformVisits=0,descents=0;
        } stairTravel;
        struct StairControl {
            bool initialized=false,active=false;
            int side=0,next=0,direction=1,target=0;
            std::array<int,2> levels{};
            std::array<glm::vec3,2> contacts{};
            glm::vec3 start{},goal{},bodyStart{},bodyGoal{};
            glm::vec3 bodyVelocity{},bodyStartVelocity{},bodyGoalVelocity{};
            float elapsed=0,blend=0,clock=0;
            float clipStart=0,clipSpan=0;
            float gaitScale=1;
            std::array<glm::vec2,4> surfaceTimes{};
            unsigned steps=0;
            // A turn is committed in two-foot 45-degree sectors on the landing.
            int sector=0,sectorGoal=0,sectorNext=0,turnLatch=0,turnLeg=0,kind=0;
            bool turnPair=false,platformPending=false;
            float heading=0,headingStart=0,headingGoal=0,footStartYaw=0,footGoalYaw=0,stepDuration=0;
            std::array<float,2> footYaw{};
            int descentDrops=0;
            std::array<float,4> descentTimes{};
        } stairControl;
        float stairTime=0;
        bool moveRequested=false,routeMode=false,routeNaturalPace=true,autoStride=true;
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
        float yaw=0,yawRate=0,speed=0,blend=0,distance=0;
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
    bool CalibrateWalkStride();
    float WalkCycleDistance() const{return m_State.referenceSpeed*(LoopEnd()-m_State.loopStart);}
    float LoopEnd() const{return m_State.loopEnd<0?WalkDuration():m_State.loopEnd;}
    void SetLoopRange(float start,float end);
    void SetLoopPreview(bool enabled);
    void StartSourcePreview();
    void SetPhaseStopping(bool enabled);
    void SetGatherFeet(bool enabled){m_State.gatherFeet=enabled;Reset();}
    void SetStopCorrectionLimits(float ankle,float jointDegrees);
    static const char* PhaseStopName(State::PhaseStop::Stage stage){switch(stage){case State::PhaseStop::FinishStep:return "Finish current step";case State::PhaseStop::Settle:return "Settle upper body";case State::PhaseStop::Stand:return "Ready stance";case State::PhaseStop::Resume:return "Resume movement";case State::PhaseStop::WeightShift:return "Transfer weight";case State::PhaseStop::Gather:return "Gather trailing foot";case State::PhaseStop::Balance:return "Balance ready stance";default:return "Walking";}}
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
    bool ContactLabelsActive() const{return m_State.authored && m_State.contactLabels && m_State.phaseStop.stage==State::PhaseStop::None && m_State.start.stage!=State::StartPlan::Step && m_State.stop.stage!=State::StopPlan::Landing && m_State.stop.stage!=State::StopPlan::Closing && (m_State.loopPreview || m_State.walkBlend>.99f);}
    bool DraftSupport(size_t side) const{return InContactWindow(WalkPhase(),m_State.supportWindows.at(side));}
    std::array<glm::vec3,2> AuthoredFeet() const;
    std::array<float,2> AuthoredShoeHeights() const;
    void SetContactSkinning(bool dual){if(m_ContactDual!=dual){m_ContactDual=dual;m_TrackIntervals=0;m_State.stop=State::StopPlan{};m_State.start=State::StartPlan{};ClearFootLocks();}}
    void SetAuthoredFootLock(bool enabled);
    static constexpr double RouteDuration=12.5;
    static glm::vec3 RouteInput(double time);
    static const char* RouteStage(double time);
    void StartRoute(bool footLock,bool naturalPace=true);
    void StartStairs(bool ik=true);
    void StartManualStairs(bool ik=true);
    void StartContinuousStairs(bool ik=true);
    void StartTerrainWalking(bool ik=true);
    static const char* StairTravelName(State::StairTravel::Stage stage){switch(stage){case State::StairTravel::Approach:return "Finish approach step";case State::StairTravel::Entry:return "Transfer to stairs";case State::StairTravel::Steps:return "Stair placements";case State::StairTravel::Exit:return "Transfer to walking";case State::StairTravel::Platform:return "Platform walking";case State::StairTravel::DescentApproach:return "Finish descent approach";default:return "Ground walking";}}
    void SeekStairs(float seconds);
    void SetStairToeOff(bool enabled);
    struct StairDiagnostics {int step=0;std::array<glm::vec3,2> contacts{};std::array<float,2> clearance{},error{},kneeFlex{},heelRoll{},heelClearance{},pivotError{},supportGap{},supportCoverage{};std::array<glm::vec3,2> forefootTarget{},forefootActual{},heelPosition{};float legLead=0,oppositeArmLead=0;bool clamped=false;};
    const StairDiagnostics& Stairs() const{return m_Stairs;}
    struct SurfaceDiagnostics {std::array<float,2> clearance{},outside{};};
    const SurfaceDiagnostics& SurfaceContacts() const{return m_SurfaceDiagnostics;}
    void StopRoute(){m_State.routeMode=false;}

    // Errors refer to the sole-adjusted contact target; soleLift is its rise above the captured anchor.
    struct LockDiagnostics {std::array<float,2> error{},sourceError{},reach{},weight{},soleLift{},groundLift{};std::array<bool,2> clamped{};float pelvis=0;};
    const LockDiagnostics& FootLockDiagnostics() const{return m_LockDiagnostics;}
    struct StopDiagnostics {std::array<float,2> ankleCorrection{},jointCorrection{},contactError{},clearance{},plannedTravel{},placementError{};std::array<bool,2> limited{};float stanceGap=0;};
    const StopDiagnostics& PhaseStopDiagnostics() const{return m_StopDiagnostics;}


    State Snapshot() const{return m_State;}
    void Restore(const State& state);
    const RigPose& Pose() const{return m_Legs.LastPose();}
    const State& Current() const{return m_State;}
    static const char* StopStageName(State::StopPlan::Stage stage){switch(stage){
        case State::StopPlan::Landing:return "Finish landing";case State::StopPlan::Closing:return "Gather trailing foot";
        case State::StopPlan::Settling:return "Settle to idle";case State::StopPlan::Standing:return "Standing";
        case State::StopPlan::Restarting:return "Resume walking";default:return "Walking";}}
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
    bool TickPhaseStop(float dt,glm::vec3 direction);
    void BeginPhaseStop();
    bool BeginGatherStep();
    void ApplyGatherStep(RigPose& pose);
    void CapturePhaseResume();
    RigPose PhaseStopPose() const;
    void ApplyPhaseContacts(RigPose& pose);
    void CapturePhaseContact(const RigPose& pose,size_t side);
    std::array<float,2> PhaseLandingPoints() const;
    StopDiagnostics m_StopDiagnostics;
    RigPose GroundedIdlePose() const;
    void ComposeLegLocals(RigPose& pose,const RigPose& source) const;
    void BeginStop();
    void TickStop(float dt);
    void ApplyStop(RigPose&);
    void BeginStart(glm::vec3 direction);
    std::array<glm::vec3,2> CaptureKneeBends() const;
    void ApplyStart(RigPose&);
    void SolveTransitionFeet(RigPose&,std::array<glm::mat4,2> targets,float reachScale=.995f,const std::array<glm::vec3,2>* initialBend=nullptr,float poleWeight=1);
    void EvaluateStairs(float dt=0);
    void TickManualStairs(float dt,glm::vec3 input);
    void TickStairTravel(float dt,glm::vec3 input);
    void TickTerrainTravel(float dt,glm::vec3 input);
    void TickTerrainSteps(float dt,glm::vec3 input);
    float TerrainSwingProgress(float phase) const;
    void CaptureStairTransfer();
    void ApplyStairTransfer();
    void BeginStairWalkTransfer(bool platform);
    void BeginWalkStairTransfer(bool descending);
    glm::vec3 ConstrainTravel(glm::vec3 from,glm::vec3 to) const;
    void MeasureTravelSurface(const RigPose& pose);
    SurfaceDiagnostics m_SurfaceDiagnostics;
    void CalibrateStairArmPhase();
    float m_StairArmPhase=0;
    StairDiagnostics m_Stairs;
    void ApplyAuthoredLocks(RigPose&,float dt);
    void ClearFootLocks(){m_State.locks={};m_State.lockPelvisY=0;}
    LockDiagnostics m_LockDiagnostics;
    size_t m_IdleClip=0,m_WalkClip=0;
    mutable std::vector<WalkSample> m_WalkTrajectory;
    mutable float m_TrackStart=-1,m_TrackEnd=-1;
    mutable int m_TrackIntervals=0;
    bool m_ContactDual=true;
    std::array<std::vector<std::pair<size_t,size_t>>,2> m_ShoeVertices;
    std::array<std::vector<std::pair<size_t,size_t>>,2> m_StairShoeVertices;
    std::array<std::vector<std::array<size_t,3>>,2> m_StairShoeTriangles;
    const std::vector<std::pair<size_t,size_t>>& ShoeVertices(size_t side) const{return m_State.manualStairs || m_State.stairTravel.enabled?m_StairShoeVertices[side]:m_ShoeVertices[side];}
    float ShoeMinimum(const RigPose&,size_t side,glm::vec3* point=nullptr) const;
    glm::vec3 ShoeVertexPoint(const RigPose&,size_t side,size_t index) const;
    glm::mat4 Frame(glm::vec3 position,float yaw) const;
    glm::vec3 Ideal(size_t side,glm::vec3 position,float yaw) const;
};
