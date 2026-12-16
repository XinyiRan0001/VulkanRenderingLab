#include "Workbench/Workbench.h"
#include "Workbench/ShowcaseSmoke.h"
#include "Core/AnimationRig.h"
#include "Core/CharacterLocomotion.h"
#include "Core/StairCourse.h"
#include "Core/AoMotionScene.h"
#include "Core/VulkanContext.h"
#include "Core/Window.h"
#include <algorithm>
#include <fstream>
#include <limits>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <sstream>
#ifdef _WIN32
#define NOMINMAX
#include "../third_party/renderdoc/renderdoc_app.h"
#include <windows.h>
#endif

#include <GLFW/glfw3.h>

int main(int argc, char **argv)
{
    try
    {
        if (argc >= 2 && std::string(argv[1]) == "--inspect-animation")
        {
            if (argc != 3 && !(argc == 5 && std::string(argv[3]) == "--dump-rig"))
                throw std::runtime_error("Usage: --inspect-animation path.glb [--dump-rig output.csv]");
            const auto rig = AnimationRig::Load(argv[2]);
            std::ofstream dump;
            if (argc == 5)
            {
                dump.open(argv[4]);
                if (!dump)
                    throw std::runtime_error("Cannot open rig CSV");
                dump << "clip,step,node,parent,x,y,z,parent_x,parent_y,parent_z\n" << std::setprecision(9);
            }
            const auto dumpPose = [&](size_t clip, int step, const RigPose &pose) {
                if (!dump.is_open())
                    return;
                for (const auto &skin : rig.skins)
                    for (int node : skin.joints)
                    {
                        const int parent = rig.nodes[node].parent;
                        const glm::vec3 p(pose.world[node][3]);
                        const glm::vec3 q = parent >= 0 ? glm::vec3(pose.world[parent][3]) : p;
                        dump << clip << ',' << step << ',' << node << ',' << parent << ',' << p.x << ','
                             << p.y << ',' << p.z << ',' << q.x << ',' << q.y << ',' << q.z << '\n';
                    }
            };
            size_t joints = 0, vertices = 0, morphs = 0;
            for (const auto &s : rig.skins)
                joints += s.joints.size();
            for (const auto &p : rig.primitives)
            {
                vertices += p.vertices.size();
                morphs += p.morphs.size();
            }
            std::cout << "[Animation Rig] nodes=" << rig.nodes.size() << " skins=" << rig.skins.size()
                      << " joints=" << joints << " primitives=" << rig.primitives.size()
                      << " vertices=" << vertices << " morph targets across primitives=" << morphs
                      << " renormalized weights=" << rig.renormalizedWeights << '\n';
            for (size_t i = 0; i < rig.clips.size(); ++i)
            {
                const auto &clip = rig.clips[i];
                const auto base = rig.Sample(i, 0, false);
                dumpPose(i, 0, base);
                float change = 0, morphChange = 0;
                for (int step = 1; step <= 4; ++step)
                {
                    const auto pose = rig.Sample(i, (clip.end - clip.start) * step / 4, false);
                    dumpPose(i, step, pose);
                    for (size_t n = 0; n < pose.palettes.size(); ++n)
                        for (size_t j = 0; j < pose.palettes[n].size(); ++j)
                            for (int c = 0; c < 4; ++c)
                                for (int r = 0; r < 4; ++r)
                                    change = std::max(change, std::abs(pose.palettes[n][j][c][r] -
                                                                       base.palettes[n][j][c][r]));
                    for (size_t n = 0; n < pose.morphWeights.size(); ++n)
                        for (size_t w = 0; w < pose.morphWeights[n].size(); ++w)
                            morphChange = std::max(
                                morphChange, std::abs(pose.morphWeights[n][w] - base.morphWeights[n][w]));
                }
                std::cout << "[Clip " << i << "] " << clip.name << " start=" << clip.start
                          << " duration=" << clip.end - clip.start << " channels=" << clip.channels.size()
                          << " palette delta=" << change << " morph delta=" << morphChange << '\n';
            }
            std::cout << "[Rendering requirements] blend materials=" << rig.blendMaterials
                      << " double sided=" << rig.doubleSidedMaterials
                      << " mipmapped samplers=" << rig.mipmappedSamplers
                      << "\nCPU pose evaluation only; GPU skinning, morph rendering and material integration "
                         "are not connected.\n";
            if (dump.is_open())
            {
                dump.flush();
                if (!dump)
                    throw std::runtime_error("Cannot write rig CSV");
            }
            return 0;
        }
        bool workbench = argc == 1;
        auto workbenchState = std::make_shared<WorkbenchState>();
        float walkLoopStart=-1,walkLoopEnd=-1;
        bool walkLoopPreview=false,walkLoopStartProvided=false,walkLoopEndProvided=false;
        bool workbenchRouteTest=false,workbenchRouteGpuTest=false;
        bool workbenchFootLockGpuTest=false;
        bool workbenchFootLockTest=false;
        bool workbenchContactTest=false;
        bool workbenchLoopTest=false;
        bool workbenchStairs=false,workbenchStairsTest=false,workbenchStairsInspect=false;
        float stairInspectTime=StairCourse::Delay+.08f*StairCourse::StepSeconds;
        int stairInspectMove=-1;float stairInspectPhase=0;
        bool stairFlatFoot=false,reviewFootLock=false,reviewStartStop=false,reviewTurnStop=false,reviewSourceClip=false,reviewPhaseStop=false,reviewManualStairs=false,reviewStairTurn=false,reviewSkinningOnly=false,reviewKeyframes=false,reviewStairAcceptance=false;
        int reviewView=0;
        bool reviewContinuousStairs=false;
        bool reviewTerrainWalk=false;
        bool reviewTerrainBody=false;int reviewBodyStage=0,reviewBodyPause=0;
        bool reviewTerrainStop=false;int reviewStopStage=0,reviewStopFrames=0;
        bool reviewHandling=false;
        bool reviewPlatformWalk=false;
        int reviewPlatformStage=0,reviewPlatformFrames=0;
        bool reviewFreeNavigation=false,reviewFreeFinished=false;
        int reviewFreeWaypoint=0,reviewFreePause=0;
        int reviewContinuousStage=0,reviewGroundFrames=0;
        int motionReview=0,reviewReleaseFrame=240;
        bool workbenchCharacter=false,workbenchCharacterTest=false;
        bool workbenchLab=false,workbenchLabTest=false,workbenchAsTest=false,workbenchLightTest=false,workbenchMirrorTest=false;
        bool taa=false,taaJitter=true,taaCycle=false;int taaResetFrame=-1;std::string taaDump;
        bool workbenchSmoke = false, workbenchVisibilityTest = false, workbenchRoughTest = false;
        bool renderdocCapture = false;
        bool aoCycleTest = false;
        bool aoResolutionCycle = false;
        bool planeAwareBlur = true;
        bool halfAo = false;
        bool temporalAo = false;
        bool temporalCycle = false;
        bool aoMotionScene = false, aoBoxStep = false;
        int aoHistoryView = 0;
        bool adaptiveAo = false;
        bool varyingSampling = false;
        bool captureEveryFrame = false;
        int sweepStart = 0, sweepStop = -1;
        std::string aoTimingPath, rayTimingPath;
        int rayWarmup = 300, rayMeasure = 1000;
        std::string rayUpdateMode;
        bool rayGatherAll = false, rebuildRayBlas = false, splitRayBlas = false, deviceLocalRayTriangles = true, deviceLocalSkinningOutput = true, deviceLocalSkinningInput = true, deviceLocalSkinningDelta = true;
        int aoWarmup = 60, aoMeasure = 240;
        int prepassMode = 0;
        bool verifyPrepass = false;
        bool motionInstanceTest = false;
        int motionResetAt = -1;
        float depthRange = 10.f;
        float aoRadius = .5f, aoBias = .025f;
        int aoSamples = 32;
        int width = 1280, height = 720, resizeAfter = 0, resizeWidth = 1024, resizeHeight = 768;
        std::string scenePath;
        std::string legIkSide;bool legIkCycle=false,walkControlsTest=false,characterControlTest=false,posePanelTest=false,showBones=false;
        std::string animatedPath, animationName = "Idle", skinningMode = "dual-quaternion";
        std::string skinningNormals = "surface";
        bool animationControlsTest=false, animationPanel=true;
        bool rayScene=false,verifyRay=false,rayEnabled=true,rayCycle=false;
        int rayView=0;
        bool mirrorStyles=true, roughRayScene=false, reflectionDenoise=true, reflectionHitGuidance=true;
        int reflectionSamples=8,reflectionDisplay=0;
        bool reflectionAdaptive=false,reflectionAdaptiveTemporal=true;
        bool reflectionBoundaryFilter=false;
        bool reflectionVariance=false;float reflectionVarianceStrength=4.f,reflectionVarianceFloor=.0001f;
        bool reflectionVarianceNoiseAware=true;
        bool reflectionVarianceCycle=false;
        bool reflectionMotionScene=false,reflectionHitReprojection=false,reflectionHitCycle=false,reflectionHistoryBilinear=false,reflectionHistoryCycle=false,reflectionObjectStep=false;
        int reflectionHistorySupport=-1;
        bool reflectionSupportCycle=false,reflectionFixedPhase=false;
        std::vector<int> reflectionDumpFrames;
        float reflectionObjectOffset=std::numeric_limits<float>::quiet_NaN();
        std::string reflectionMotionTiming;
        bool reflectionReference=false, reflectionFurnace=false, reflectionTemporal=false, reflectionReprojection=false, reflectionTemporalCycle=false;
        std::string reflectionDump;
        float animationFrozen = -1;
        std::string benchmarkPath;
        bool benchmarkCaptures = false;
        int benchmarkWarmup = 30, benchmarkSamples = 120, benchmarkRepeats = 3;
        int frameLimit = 0;
        uint32_t stressCount = 0;
        std::string capturePath;
        int captureFrame = 1;
        int shadowMode = 3;
        float yaw = 0.0f, pitch = 8.594367f;
        bool paused = false;
        bool yawSpecified = false;
        bool cullingObserver = false;
        bool hiZInspector = false;
        int inspectInstance = -1, inspectMip = 0, inspectGroup = 0;
        bool mixedScene = false;
        bool culling = true, verifyCulling = false;
        bool occlusionScene = false, occlusion = true, pitchSpecified = false;
        float cameraDistance = 0.0f, targetOffsetX = 0.0f, cameraSweep = 0.0f;
        int materialView = 0, lightingView = 0;
        float environmentDegrees = 0.0f;
        for (int i = 1; i < argc; ++i)
        {
            const std::string option = argv[i];
            // Keep independent experiment options out of the legacy nested chain.
            if(option=="--reflection-history-sampling" && i+1<argc){
                const std::string value=argv[++i];
                if(value!="nearest" && value!="bilinear")throw std::runtime_error("History sampling must be nearest|bilinear");
                reflectionHistoryBilinear=value=="bilinear";continue;
            }
            if(option=="--reflection-history-support" && i+1<argc){
                const std::string value=argv[++i];
                if(value!="auto" && value!="on" && value!="off")throw std::runtime_error("History support must be auto|on|off");
                reflectionHistorySupport=value=="auto"?-1:value=="on"?1:0;continue;
            }
            if(option=="--taa" && i+1<argc){const std::string value=argv[++i];if(value!="on" && value!="off")throw std::runtime_error("TAA must be on|off");taa=value=="on";continue;}
            if(option=="--taa-jitter" && i+1<argc){const std::string value=argv[++i];if(value!="on" && value!="off")throw std::runtime_error("TAA jitter must be on|off");taaJitter=value=="on";continue;}
            if(option=="--taa-dump" && i+1<argc){taaDump=argv[++i];continue;}
            if(option=="--taa-cycle-test"){taaCycle=true;continue;}
            if(option=="--reflection-variance-cycle-test"){reflectionVarianceCycle=true;continue;}
            if(option=="--reflection-variance-mode" && i+1<argc){const std::string value=argv[++i];if(value!="legacy" && value!="noise-aware")throw std::runtime_error("Variance mode must be legacy|noise-aware");reflectionVarianceNoiseAware=value=="noise-aware";continue;}
            if(option=="--reflection-variance" && i+1<argc){const std::string value=argv[++i];if(value!="on" && value!="off")throw std::runtime_error("Reflection variance must be on|off");reflectionVariance=value=="on";continue;}
            if(option=="--reflection-variance-strength" && i+1<argc){reflectionVarianceStrength=std::stof(argv[++i]);continue;}
            if(option=="--reflection-variance-floor" && i+1<argc){reflectionVarianceFloor=std::stof(argv[++i]);continue;}
            if(option=="--reflection-boundary-filter" && i+1<argc){
                const std::string value=argv[++i];
                if(value!="on" && value!="off")throw std::runtime_error("Boundary filter must be on|off");
                reflectionBoundaryFilter=value=="on";continue;
            }
            if(option=="--taa-reset-frame" && i+1<argc){taaResetFrame=std::stoi(argv[++i]);continue;}
            if(option=="--walk-loop-start" && i+1<argc){walkLoopStart=std::stof(argv[++i]);walkLoopStartProvided=true;continue;}
            if(option=="--walk-loop-end" && i+1<argc){walkLoopEnd=std::stof(argv[++i]);walkLoopEndProvided=true;continue;}
            if(option=="--walk-loop-preview"){walkLoopPreview=true;continue;}
            if(option=="--workbench-walk-review"){workbench=workbenchCharacter=true;motionReview=1;continue;}
            if(option=="--workbench-stairs-review"){workbench=workbenchStairs=true;motionReview=2;continue;}
            if(option=="--review-foot-lock"){reviewFootLock=true;continue;}
            if(option=="--review-start-stop"){reviewStartStop=true;continue;}
            if(option=="--review-turn-stop"){reviewTurnStop=true;continue;}
            if(option=="--review-source-clip"){reviewSourceClip=true;continue;}
            if(option=="--review-manual-stairs"){reviewManualStairs=true;continue;}
            if(option=="--review-skinning-only"){reviewSkinningOnly=true;continue;}
            if(option=="--review-stair-turn"){reviewManualStairs=reviewStairTurn=true;continue;}
            if(option=="--review-stair-acceptance"){reviewManualStairs=reviewStairAcceptance=true;continue;}
            if(option=="--review-continuous-stairs"){reviewContinuousStairs=true;continue;}
            if(option=="--review-terrain-walk"){reviewContinuousStairs=reviewTerrainWalk=true;continue;}
            if(option=="--review-terrain-body"){reviewContinuousStairs=reviewTerrainWalk=reviewTerrainBody=true;continue;}
            if(option=="--review-terrain-stop"){reviewContinuousStairs=reviewTerrainWalk=reviewTerrainStop=true;continue;}
            if(option=="--review-handling"){reviewContinuousStairs=reviewHandling=true;continue;}
            if(option=="--review-platform-walk"){reviewContinuousStairs=reviewPlatformWalk=true;continue;}
            if(option=="--review-free-navigation"){reviewContinuousStairs=reviewFreeNavigation=true;continue;}
            if(option=="--review-view"){
                if(i+1>=argc)throw std::runtime_error("Missing review view");const std::string view=argv[++i];
                if(view!="side" && view!="front" && view!="rear-oblique")throw std::runtime_error("Invalid review view");
                reviewView=view=="front"?1:view=="rear-oblique"?2:0;continue;
            }
            if(option=="--review-keyframes"){reviewKeyframes=true;continue;}
            if(option=="--review-phase-stop"){reviewPhaseStop=true;continue;}
            if(option=="--review-release-frame"){if(i+1>=argc)throw std::runtime_error("Missing review release frame");reviewReleaseFrame=std::stoi(argv[++i]);if(reviewReleaseFrame<1)throw std::runtime_error("Invalid review release frame");continue;}
            if(option=="--workbench-stairs-inspect"){workbench=workbenchStairs=workbenchStairsInspect=true;continue;}
            if(option=="--workbench-stairs-inspect-test"){workbench=workbenchStairs=workbenchStairsTest=workbenchStairsInspect=true;continue;}
            if(option=="--stair-inspect-move" && i+1<argc){stairInspectMove=std::stoi(argv[++i]);continue;}
            if(option=="--stair-inspect-phase" && i+1<argc){stairInspectPhase=std::stof(argv[++i]);continue;}
            if(option=="--stair-flat-foot"){stairFlatFoot=true;continue;}
            if(option=="--stair-inspect-time" && i+1<argc){stairInspectTime=std::stof(argv[++i]);continue;}
            if(option=="--workbench-stairs"){workbench=workbenchStairs=true;continue;}
            if(option=="--workbench-stairs-test"){workbench=workbenchStairs=workbenchStairsTest=true;continue;}
            if(option=="--workbench-route-test"){workbench=true;workbenchCharacter=workbenchRouteTest=true;continue;}
            if(option=="--workbench-route-gpu-test"){workbench=true;workbenchCharacter=workbenchRouteTest=workbenchRouteGpuTest=true;continue;}
            if(option=="--workbench-foot-lock-gpu-test"){workbench=true;workbenchCharacter=workbenchFootLockTest=workbenchFootLockGpuTest=true;continue;}
            if(option=="--workbench-foot-lock-test"){workbench=true;workbenchCharacter=workbenchFootLockTest=true;continue;}
            if(option=="--workbench-contact-test"){workbench=true;workbenchCharacter=workbenchContactTest=true;continue;}
            if(option=="--workbench-loop-test"){workbench=true;workbenchCharacter=workbenchLoopTest=true;continue;}
            if(option=="--workbench-character-test"){workbench=true;workbenchCharacter=workbenchCharacterTest=characterControlTest=true;continue;}
            if(option=="--workbench-character"){workbench=true;workbenchCharacter=true;continue;}
            if(option=="--workbench-lab"){workbench=true;workbenchLab=true;continue;}
            if(option=="--workbench-lab-test"){workbench=true;workbenchLab=workbenchLabTest=true;continue;}
            if(option=="--workbench-as-test"){workbench=workbenchAsTest=true;continue;}
            if(option=="--workbench-light-test"){workbench=workbenchLightTest=true;continue;}
            if(option=="--workbench-mirror-test"){workbench=workbenchMirrorTest=true;continue;}
            if(option=="--reflection-adaptive-score" && i+1<argc){
                const std::string value=argv[++i];
                if(value!="spatial" && value!="temporal")throw std::runtime_error("Adaptive score must be spatial|temporal");
                reflectionAdaptiveTemporal=value=="temporal";continue;
            }
            if(option=="--reflection-adaptive" && i+1<argc){
                const std::string value=argv[++i];
                if(value!="on" && value!="off")throw std::runtime_error("Adaptive sampling must be on|off");
                reflectionAdaptive=value=="on";continue;
            }
            if(option=="--reflection-fixed-phase"){reflectionFixedPhase=true;continue;}
            if(option=="--reflection-support-cycle-test"){reflectionSupportCycle=true;continue;}
            if(option=="--reflection-dump-frames" && i+1<argc){
                std::istringstream list(argv[++i]);std::string value;
                while(std::getline(list,value,',')){
                    size_t parsed=0;const int frame=std::stoi(value,&parsed);
                    if(parsed!=value.size() || frame<1)throw std::runtime_error("Dump frames must be positive integers");
                    reflectionDumpFrames.push_back(frame);
                }
                if(reflectionDumpFrames.empty())throw std::runtime_error("Dump frames cannot be empty");
                continue;
            }
            if(option=="--reflection-history-cycle-test"){reflectionHistoryCycle=true;continue;}
            if(option=="--reflection-object-step-test"){reflectionObjectStep=true;continue;}
            if (option == "--workbench") workbench = true;
            else if (option == "--workbench-rough-test") { workbench=true; workbenchRoughTest=true; }
            else if (option == "--workbench-visibility-test") { workbench=true; workbenchVisibilityTest=true; }
            else if (option == "--workbench-smoke-test") { workbench=true; workbenchSmoke=true; }
            else if (option == "--no-workbench") workbench = false;
            else if (option == "--ao-resolution-cycle-test")
                aoResolutionCycle = true;
            else if (option == "--ao-motion-scene")
            {
                aoMotionScene = true;
                prepassMode = 6;
                temporalAo = true;
            }
            else if (option == "--ao-history-view" && i + 1 < argc)
            {
                const std::string v = argv[++i];
                if (v != "ao" && v != "status" && v != "weight")
                    throw std::runtime_error("--ao-history-view must be ao, status or weight");
                aoHistoryView = v == "status" ? 1 : v == "weight" ? 2 : 0;
                prepassMode = 6;
                temporalAo = true;
            }
            else if (option == "--ao-box-step")
                aoBoxStep = true;
            else if (option == "--ao-response" && i + 1 < argc)
            {
                const std::string value = argv[++i];
                if (value != "fixed" && value != "adaptive")
                    throw std::runtime_error("--ao-response must be fixed or adaptive");
                adaptiveAo = value == "adaptive";
            }
            else if (option == "--ao-sampling" && i + 1 < argc)
            {
                const std::string value = argv[++i];
                if (value != "fixed" && value != "varying")
                    throw std::runtime_error("--ao-sampling must be fixed or varying");
                varyingSampling = value == "varying";
            }
            else if (option == "--ao-temporal-cycle-test")
                temporalCycle = true;
            else if (option == "--ao-temporal" && i + 1 < argc)
            {
                const std::string value = argv[++i];
                if (value != "on" && value != "off")
                    throw std::runtime_error("--ao-temporal must be on or off");
                temporalAo = value == "on";
            }
            else if (option == "--ao-cycle-test")
                aoCycleTest = true;
            else if (option == "--renderdoc-capture")
                renderdocCapture = true;
            else if (option == "--motion-view")
                prepassMode = 8;
            else if (option == "--verify-motion")
            {
                verifyPrepass = true;
                if (prepassMode == 0)
                    prepassMode = 8;
            }
            else if (option == "--motion-instance-test")
                motionInstanceTest = true;
            else if (option == "--motion-reset-at" && i + 1 < argc)
                motionResetAt = std::stoi(argv[++i]);
            else if (option == "--ssao")
                prepassMode = 7;
            else if (option == "--ssao-blurred")
                prepassMode = 6;
            else if (option == "--no-ssao")
                prepassMode = 0;
            else if (option == "--ssao-view")
                prepassMode = 5;
            else if (option == "--skinning-delta-memory" && i + 1 < argc) {
                const std::string value = argv[++i];
                if (value != "host" && value != "device")
                    throw std::runtime_error("--skinning-delta-memory must be host|device");
                deviceLocalSkinningDelta = value == "device";
            }
            else if (option == "--skinning-input-memory" && i + 1 < argc) {
                const std::string value = argv[++i];
                if (value != "host" && value != "device")
                    throw std::runtime_error("--skinning-input-memory must be host|device");
                deviceLocalSkinningInput = value == "device";
            }
            else if (option == "--skinning-output-memory" && i + 1 < argc) {
                const std::string value = argv[++i];
                if (value != "host" && value != "device")
                    throw std::runtime_error("--skinning-output-memory must be host|device");
                deviceLocalSkinningOutput = value == "device";
            }
            else if (option == "--ray-triangle-memory" && i + 1 < argc) {
                const std::string value = argv[++i];
                if (value != "host" && value != "device")
                    throw std::runtime_error("--ray-triangle-memory must be host|device");
                deviceLocalRayTriangles = value == "device";
            }
            else if (option == "--ray-blas" && i + 1 < argc) {
                const std::string value = argv[++i];
                if (value != "combined" && value != "split")
                    throw std::runtime_error("--ray-blas must be combined|split");
                splitRayBlas = value == "split";
            }
            else if (option == "--ray-blas-operation" && i + 1 < argc) {
                const std::string value = argv[++i];
                if (value != "refit" && value != "rebuild")
                    throw std::runtime_error("--ray-blas-operation must be refit|rebuild");
                rebuildRayBlas = value == "rebuild";
            }
            else if (option == "--ray-gather" && i + 1 < argc) {
                const std::string value = argv[++i];
                if (value != "all" && value != "dynamic")
                    throw std::runtime_error("--ray-gather must be all|dynamic");
                rayGatherAll = value == "all";
            }
            else if (option == "--ray-update-mode" && i + 1 < argc) {
                rayUpdateMode = argv[++i];
                if (rayUpdateMode != "every-frame" && rayUpdateMode != "reuse")
                    throw std::runtime_error("--ray-update-mode must be every-frame|reuse");
            }
            else if (option == "--ray-timing" && i + 1 < argc)
                rayTimingPath = argv[++i];
            else if (option == "--ray-warmup" && i + 1 < argc)
                rayWarmup = std::stoi(argv[++i]);
            else if (option == "--ray-measure" && i + 1 < argc)
                rayMeasure = std::stoi(argv[++i]);
            else if (option == "--ao-timing" && i + 1 < argc)
                aoTimingPath = argv[++i];
            else if (option == "--ao-warmup" && i + 1 < argc)
                aoWarmup = std::stoi(argv[++i]);
            else if (option == "--ao-measure" && i + 1 < argc)
                aoMeasure = std::stoi(argv[++i]);
            else if (option == "--ao-resolution" && i + 1 < argc)
            {
                const std::string scale = argv[++i];
                if (scale != "full" && scale != "half")
                    throw std::runtime_error("--ao-resolution must be full or half");
                halfAo = scale == "half";
            }
            else if (option == "--ao-blur" && i + 1 < argc)
            {
                const std::string mode = argv[++i];
                if (mode != "plane" && mode != "depth")
                    throw std::runtime_error("--ao-blur must be plane or depth");
                planeAwareBlur = mode == "plane";
            }
            else if (option == "--ao-radius" && i + 1 < argc)
                aoRadius = std::stof(argv[++i]);
            else if (option == "--ao-bias" && i + 1 < argc)
                aoBias = std::stof(argv[++i]);
            else if (option == "--ao-samples" && i + 1 < argc)
                aoSamples = std::stoi(argv[++i]);
            else if (option == "--prepass")
                prepassMode = 4;
            else if (option == "--verify-prepass")
            {
                verifyPrepass = true;
                if (prepassMode == 0)
                    prepassMode = 4;
            }
            else if (option == "--prepass-view" && i + 1 < argc)
            {
                const std::string view = argv[++i];
                if (view == "normal")
                    prepassMode = 1;
                else if (view == "depth")
                    prepassMode = 2;
                else if (view == "world-normal")
                    prepassMode = 3;
                else
                    throw std::runtime_error("--prepass-view must be normal, depth or world-normal");
            }
            else if (option == "--depth-range" && i + 1 < argc)
                depthRange = std::stof(argv[++i]);
            else if (option == "--width" && i + 1 < argc)
                width = std::stoi(argv[++i]);
            else if (option == "--height" && i + 1 < argc)
                height = std::stoi(argv[++i]);
            else if (option == "--resize-after" && i + 1 < argc)
                resizeAfter = std::stoi(argv[++i]);
            else if (option == "--resize-width" && i + 1 < argc)
                resizeWidth = std::stoi(argv[++i]);
            else if (option == "--resize-height" && i + 1 < argc)
                resizeHeight = std::stoi(argv[++i]);
            else if (option == "--benchmark-culling" && i + 1 < argc)
                benchmarkPath = argv[++i];
            else if (option == "--benchmark-captures")
                benchmarkCaptures = true;
            else if (option == "--benchmark-warmup" && i + 1 < argc)
                benchmarkWarmup = std::stoi(argv[++i]);
            else if (option == "--benchmark-samples" && i + 1 < argc)
                benchmarkSamples = std::stoi(argv[++i]);
            else if (option == "--benchmark-repeats" && i + 1 < argc)
                benchmarkRepeats = std::stoi(argv[++i]);
            else if (option == "--animated-scene" && i + 1 < argc)
            {
                animatedPath = argv[++i];
                prepassMode = 7;
            }
            else if (option == "--leg-ik" && i+1<argc){legIkSide=argv[++i];if(legIkSide!="left" && legIkSide!="right" && legIkSide!="both" && legIkSide!="walk" && legIkSide!="control")throw std::runtime_error("Leg IK side must be left|right|both|walk|control");}
            else if (option == "--leg-ik-cycle-test")legIkCycle=true;
            else if (option == "--walk-controls-test")walkControlsTest=true;
            else if (option == "--character-control-test")characterControlTest=true;
            else if (option == "--pose-panel-test"){posePanelTest=true;characterControlTest=true;}
            else if (option == "--show-bones")showBones=true;
            else if (option == "--animation" && i + 1 < argc)
                animationName = argv[++i];
            else if(option == "--reflection-motion-scene"){reflectionMotionScene=true;rayScene=true;roughRayScene=true;prepassMode=7;reflectionTemporal=true;reflectionReprojection=true;paused=true;}
            else if(option == "--reflection-hit-cycle-test")reflectionHitCycle=true;
            else if(option == "--reflection-object-offset" && i+1<argc){reflectionObjectOffset=std::stof(argv[++i]);if(!std::isfinite(reflectionObjectOffset))throw std::runtime_error("Reflection object offset must be finite");}
            else if(option == "--reflection-hit-reprojection" && i+1<argc){std::string value=argv[++i];if(value!="on" && value!="off")throw std::runtime_error("Hit reprojection must be on|off");reflectionHitReprojection=value=="on";}
            else if(option == "--reflection-motion-timing" && i+1<argc)reflectionMotionTiming=argv[++i];
            else if(option == "--reflection-view" && i+1<argc){
                std::string value=argv[++i];
                if(value=="result")reflectionDisplay=0;else if(value=="history")reflectionDisplay=1;
                else if(value=="rejection")reflectionDisplay=2;else if(value=="split")reflectionDisplay=3;else if(value=="samples")reflectionDisplay=4;else if(value=="variance")reflectionDisplay=5;
                else if(value=="hits")reflectionDisplay=6;else if(value=="confidence")reflectionDisplay=7;else if(value=="disocclusion")reflectionDisplay=8;
                else if(value=="reconstruction-variance")reflectionDisplay=9;else if(value=="variance-source")reflectionDisplay=10;
                else throw std::runtime_error("Reflection view must be result|history|rejection|split|samples|variance|hits|confidence|disocclusion");
            }
            else if(option == "--reflection-temporal-mode" && i+1<argc){
                std::string value=argv[++i];
                if(value!="static" && value!="motion")throw std::runtime_error("Reflection temporal mode must be static|motion");
                reflectionReprojection=value=="motion";
            }
            else if (option == "--reflection-temporal-cycle-test")reflectionTemporalCycle=true;
            else if (option == "--reflection-temporal" && i+1<argc){std::string value=argv[++i];if(value!="on" && value!="off")throw std::runtime_error("Reflection temporal must be on|off");reflectionTemporal=value=="on";}
            else if (option == "--reflection-furnace")reflectionFurnace=true;
            else if (option == "--reflection-samples" && i+1<argc)reflectionSamples=std::stoi(argv[++i]);
            else if (option == "--reflection-reference")reflectionReference=true;
            else if (option == "--reflection-dump" && i+1<argc)reflectionDump=argv[++i];
            else if (option == "--reflection-hit-guidance" && i+1<argc){std::string value=argv[++i];if(value!="on" && value!="off")throw std::runtime_error("Reflection hit guidance must be on|off");reflectionHitGuidance=value=="on";}
            else if (option == "--reflection-denoise" && i+1<argc){std::string value=argv[++i];if(value!="on" && value!="off")throw std::runtime_error("Reflection denoise must be on|off");reflectionDenoise=value=="on";}
            else if (option == "--rough-reflection-scene") {roughRayScene=true;rayScene=true;prepassMode=7;}
            else if (option == "--ray-query-scene") {rayScene=true;prepassMode=7;}
            else if (option == "--verify-ray-query") {verifyRay=true;verifyPrepass=true;}
            else if (option == "--ray-query-cycle-test") rayCycle=true;
            else if (option == "--mirror-styles" && i+1<argc){std::string value=argv[++i];if(value!="on" && value!="off")throw std::runtime_error("Mirror styles must be on|off");mirrorStyles=value=="on";}
            else if (option == "--ray-view" && i+1<argc) rayView=std::stoi(argv[++i]);
            else if (option == "--ray-reflections" && i+1<argc) {std::string value=argv[++i];if(value!="on"&&value!="off")throw std::runtime_error("--ray-reflections expects on|off");rayEnabled=value=="on";}
            else if (option == "--animation-controls-test")
                animationControlsTest=true;
            else if (option == "--no-animation-panel")
                animationPanel=false;
            else if (option == "--skinning" && i + 1 < argc)
            {
                skinningMode = argv[++i];
                if (skinningMode != "linear" && skinningMode != "dual-quaternion")
                    throw std::runtime_error("--skinning expects linear or dual-quaternion");
            }
            else if (option == "--skinning-normals" && i + 1 < argc)
            {
                skinningNormals = argv[++i];
                if (skinningNormals != "surface" && skinningNormals != "transformed")
                    throw std::runtime_error("--skinning-normals expects surface or transformed");
            }
            else if (option == "--animation-time" && i + 1 < argc)
            {
                animationFrozen = std::stof(argv[++i]);
                if (!std::isfinite(animationFrozen) || animationFrozen < 0)
                    throw std::runtime_error("Invalid animation time");
            }
            else if (option == "--verify-skinning")
                verifyPrepass = true;
            else if (option == "--scene" && i + 1 < argc)
                scenePath = argv[++i];
            else if (option == "--stress-count" && i + 1 < argc)
            {
                const int count = std::stoi(argv[++i]);
                if (count < 1 || count > 10000)
                    throw std::runtime_error("--stress-count must be 1..10000");
                stressCount = static_cast<uint32_t>(count);
            }
            else if (option == "--capture-every-frame")
                captureEveryFrame = true;
            else if (option == "--capture-frame" && i + 1 < argc)
                captureFrame = std::stoi(argv[++i]);
            else if (option == "--capture" && i + 1 < argc)
                capturePath = argv[++i];
            else if (option == "--shadow-mode" && i + 1 < argc)
                shadowMode = std::stoi(argv[++i]);
            else if (option == "--yaw" && i + 1 < argc)
            {
                yaw = std::stof(argv[++i]);
                yawSpecified = true;
            }
            else if (option == "--pitch" && i + 1 < argc)
            {
                pitch = std::stof(argv[++i]);
                pitchSpecified = true;
            }
            else if (option == "--camera-sweep-start-at" && i + 1 < argc)
                sweepStart = std::stoi(argv[++i]);
            else if (option == "--camera-sweep-stop-at" && i + 1 < argc)
                sweepStop = std::stoi(argv[++i]);
            else if (option == "--camera-sweep" && i + 1 < argc)
                cameraSweep = std::stof(argv[++i]);
            else if (option == "--camera-distance" && i + 1 < argc)
                cameraDistance = std::stof(argv[++i]);
            else if (option == "--target-offset-x" && i + 1 < argc)
                targetOffsetX = std::stof(argv[++i]);
            else if (option == "--mixed-scene")
            {
                mixedScene = true;
                occlusionScene = true;
            }
            else if (option == "--inspect-group" && i + 1 < argc)
            {
                inspectGroup = std::stoi(argv[++i]);
                hiZInspector = true;
            }
            else if (option == "--hiz-inspector")
                hiZInspector = true;
            else if (option == "--inspect-instance" && i + 1 < argc)
            {
                inspectInstance = std::stoi(argv[++i]);
                hiZInspector = true;
            }
            else if (option == "--hiz-mip" && i + 1 < argc)
            {
                inspectMip = std::stoi(argv[++i]);
                hiZInspector = true;
            }
            else if (option == "--occlusion-scene")
                occlusionScene = true;
            else if (option == "--culling-observer")
                cullingObserver = true;
            else if (option == "--no-occlusion")
                occlusion = false;
            else if (option == "--no-culling")
                culling = false;
            else if (option == "--verify-culling")
                verifyCulling = true;
            else if (option == "--paused")
                paused = true;
            else if (option == "--material-view" && i + 1 < argc)
                materialView = std::stoi(argv[++i]);
            else if (option == "--lighting-view" && i + 1 < argc)
                lightingView = std::stoi(argv[++i]);
            else if (option == "--environment-degrees" && i + 1 < argc)
                environmentDegrees = std::stof(argv[++i]);
            else if (option == "--frames" && i + 1 < argc)
            {
                frameLimit = std::stoi(argv[++i]);
                if (frameLimit <= 0)
                    throw std::runtime_error("--frames must be positive");
            }
            else
                throw std::runtime_error(
                    "Usage: VulkanRenderingLab [--workbench | --workbench-character | --no-workbench] [--walk-loop-preview] [--walk-loop-start seconds --walk-loop-end seconds] [--ray-query-scene | --rough-reflection-scene] [--verify-ray-query] "
                    "[--skinning-delta-memory host|device] [--skinning-input-memory host|device] [--skinning-output-memory host|device] [--ray-triangle-memory host|device] [--ray-blas combined|split] [--ray-blas-operation refit|rebuild] [--ray-gather all|dynamic] [--ray-update-mode every-frame|reuse] [--ray-timing output.csv] [--ray-warmup 300] [--ray-measure 1000] "
                    "[--reflection-samples 1..256] [--reflection-temporal on|off] [--reflection-temporal-mode static|motion] [--reflection-adaptive on|off] [--reflection-adaptive-score spatial|temporal] [--reflection-view result|history|rejection|split|samples|variance] [--reflection-motion-scene] [--reflection-hit-reprojection on|off] [--reflection-hit-cycle-test] [--reflection-history-sampling nearest|bilinear] [--reflection-history-cycle-test] [--reflection-history-support auto|on|off] [--reflection-support-cycle-test] [--reflection-fixed-phase] [--reflection-dump-frames 1,64,256,512] [--reflection-object-offset x] [--reflection-motion-timing output.csv] [--reflection-temporal-cycle-test] [--reflection-reference] [--reflection-furnace] [--reflection-dump prefix] [--reflection-hit-guidance on|off] [--reflection-denoise on|off] [--ray-reflections on|off] [--mirror-styles on|off] [--ray-view 0..2] [--ray-query-cycle-test] "
                    "[--inspect-animation path.glb] [--animated-scene path.glb] "
                    "[--leg-ik left|right|both|walk|control] [--leg-ik-cycle-test] [--walk-controls-test] [--character-control-test] [--pose-panel-test] [--show-bones] [--animation name] [--animation-time seconds] [--skinning linear|dual-quaternion] "
                    "[--skinning-normals surface|transformed] "
                    "[--verify-skinning] [--motion-view] "
                    "[--verify-motion] [--ssao] [--ssao-blurred] "
                    "[--ssao-view] [--no-ssao] "
                    "[--ao-response fixed|adaptive] [--ao-history-view ao|status|weight] [--ao-motion-scene] "
                    "[--ao-box-step] [--ao-sampling "
                    "fixed|varying] [--ao-temporal on|off] [--ao-temporal-cycle-test] "
                    "[--ao-timing output.csv] [--ao-warmup "
                    "count] [--ao-measure count] [--ao-resolution "
                    "full|half] [--ao-blur plane|depth] [--ao-radius value] [--ao-bias "
                    "value] "
                    "[--ao-samples 1..64] [--prepass] [--prepass-view normal|depth|world-normal] "
                    "[--verify-prepass] [--depth-range value] [--width pixels] [--height pixels] [--scene "
                    "path.gltf|path.glb] [--frames count] [--stress-count "
                    "1..10000] [--benchmark-culling output.csv] [--benchmark-warmup 30] [--benchmark-samples "
                    "120] [--benchmark-repeats 3] [--benchmark-captures] [--mixed-scene] [--occlusion-scene] "
                    "[--inspect-group index] [--hiz-inspector] [--hiz-mip -1..11] [--inspect-instance "
                    "offset] [--culling-observer] [--no-occlusion] [--no-culling] [--verify-culling] "
                    "[--capture-every-frame] [--camera-sweep-start-at frame] [--camera-sweep-stop-at frame] "
                    "[--camera-distance value] [--target-offset-x value] [--material-view 0..5] "
                    "[--lighting-view 0..3] [--environment-degrees angle]");
        }
        if(walkLoopStartProvided || walkLoopEndProvided || walkLoopPreview){
            if(!workbench || !workbenchCharacter || workbenchLoopTest || workbenchContactTest || workbenchFootLockTest || workbenchRouteTest || workbenchCharacterTest || workbenchMirrorTest || workbenchLightTest || workbenchAsTest || workbenchSmoke || workbenchLabTest || workbenchRoughTest || workbenchVisibilityTest)
                throw std::runtime_error("Walk loop options require --workbench-character without automated tests");
            if(walkLoopStartProvided!=walkLoopEndProvided || !std::isfinite(walkLoopStart) || !std::isfinite(walkLoopEnd) || (walkLoopStartProvided && (walkLoopStart<0 || walkLoopEnd<=walkLoopStart)))throw std::runtime_error("Provide both finite walk loop endpoints");
        }
        auto selectShowcase = [&](int scene) {
            const auto& preset=SelectShowcase(*workbenchState,scene);
            scenePath.clear(); legIkSide=scene>=4?"control":"";
            animatedPath=preset.asset; animationName=preset.animation; animationFrozen=-1;
            rayScene=preset.rayQuery; roughRayScene=preset.roughReflections;
            mixedScene=occlusionScene=preset.mixedGeometry; stressCount=preset.instances;
            prepassMode=workbenchState->ao?7:0; temporalAo=workbenchState->temporalAo;
            halfAo=workbenchState->halfAo; animationPanel=false;
            aoSamples=workbenchState->aoSamples; aoRadius=workbenchState->radius; aoBias=workbenchState->bias; aoHistoryView=0;
            shadowMode=workbenchState->shadow; paused=true; yaw=preset.yaw; pitch=preset.pitch;
            yawSpecified=pitchSpecified=true; rayEnabled=workbenchState->reflections; mirrorStyles=workbenchState->styles;
            reflectionDenoise=workbenchState->denoising; reflectionSamples=workbenchState->reflectionSamples;
            reflectionMotionScene=scene==3;
            reflectionReprojection=reflectionTemporal=scene==3;reflectionHitReprojection=scene==3;
            reflectionAdaptive=false;reflectionAdaptiveTemporal=true;reflectionHistoryBilinear=false;
            reflectionHistorySupport=-1;reflectionFixedPhase=false;reflectionDisplay=0;
            hiZInspector=false; culling=true; occlusion=true;
        };
        if(stairInspectMove!=-1){
            if(!workbenchStairsInspect || stairInspectMove<0 || stairInspectMove>StairCourse::Count || !std::isfinite(stairInspectPhase) || stairInspectPhase<0 || stairInspectPhase>1)throw std::runtime_error("Invalid stair inspection move/phase");
            stairInspectTime=StairCourse::Delay+(stairInspectMove+stairInspectPhase)*StairCourse::StepSeconds;
        }
        if(stairFlatFoot && !workbenchStairsInspect)throw std::runtime_error("Flat-foot comparison requires stair inspection");
        if(!std::isfinite(stairInspectTime) || stairInspectTime<0 || stairInspectTime>StairCourse::Duration)throw std::runtime_error("Invalid stair inspection time");
        if(motionReview && (workbenchStairsInspect || workbenchStairsTest || workbenchRouteTest || workbenchFootLockTest || workbenchCharacterTest || workbenchLoopTest || workbenchContactTest || workbenchMirrorTest || workbenchLightTest || workbenchAsTest || workbenchSmoke || workbenchLabTest || workbenchVisibilityTest || workbenchRoughTest || taa))throw std::runtime_error("Motion review cannot combine other workbench test/inspection modes");
        if(reviewFootLock && motionReview!=1)throw std::runtime_error("Review foot locking requires walking review");
        if(reviewStartStop && (motionReview!=1 || !reviewFootLock))throw std::runtime_error("Start/stop review requires grounded walking review");
        if(reviewTurnStop && (motionReview!=1 || !reviewFootLock || reviewStartStop))throw std::runtime_error("Turn/stop review requires exclusive grounded walking review");
        if(reviewSourceClip && (motionReview!=1 || reviewFootLock || reviewStartStop || reviewTurnStop))throw std::runtime_error("Original clip review requires exclusive authored walking review");
        if(reviewKeyframes && (!motionReview || capturePath.empty() || captureEveryFrame))throw std::runtime_error("Review keyframes require an exclusive captured motion review");
        if(reviewContinuousStairs && (motionReview!=2 || reviewManualStairs))throw std::runtime_error("Continuous stair review requires an exclusive stair route");
        if(reviewSkinningOnly && !reviewManualStairs && !reviewContinuousStairs)throw std::runtime_error("Skinning-only review requires manual stair review");
        if(reviewManualStairs && motionReview!=2)throw std::runtime_error("Manual stairs review requires stairs review");
        if(reviewPhaseStop && (motionReview!=1 || reviewSourceClip || reviewFootLock || reviewStartStop || reviewTurnStop))throw std::runtime_error("Phase stop review requires exclusive controlled walking review");
        if (workbench) {
            if(motionReview && !frameLimit)frameLimit=motionReview==1?360:330;
            if(int(workbenchMirrorTest)+int(workbenchLightTest)+int(workbenchAsTest)+int(workbenchStairs)+int(workbenchSmoke)+int(workbenchVisibilityTest)+int(workbenchRoughTest)+int(workbenchLabTest)+int(workbenchCharacterTest)+int(workbenchLoopTest)+int(workbenchContactTest)+int(workbenchFootLockTest)+int(workbenchRouteTest)>1) throw std::runtime_error("Workbench test modes cannot be combined");
            if (!rayTimingPath.empty() || !aoTimingPath.empty() || !benchmarkPath.empty() ||
                verifyRay || (verifyPrepass && !reviewSourceClip) || verifyCulling || !legIkSide.empty() ||
                aoCycleTest || temporalCycle || aoResolutionCycle || rayCycle || reflectionTemporalCycle)
                throw std::runtime_error("Workbench uses curated showcases. Use --no-workbench for automated diagnostics and benchmarks.");
            selectShowcase(workbenchStairs?5:workbenchCharacter?4:workbenchLab?3:workbenchVisibilityTest?2:workbenchRoughTest?1:0);
            if(workbenchContactTest)workbenchState->contactInspector=true;
            if(workbenchLoopTest)workbenchState->loopInspector=true;
            if(workbenchCharacterTest || workbenchFootLockGpuTest || workbenchRouteGpuTest)verifyPrepass=true;
            if(workbenchFootLockGpuTest || workbenchRouteGpuTest)verifyRay=true;
            bool explicitWidth=false, explicitHeight=false;
            for(int i=1;i<argc;++i) { explicitWidth|=std::string(argv[i])=="--width"; explicitHeight|=std::string(argv[i])=="--height"; }
            if(!explicitWidth) width=1600;
            if(!explicitHeight) height=900;
            if(workbenchStairsTest && !frameLimit)frameLimit=workbenchStairsInspect?600:540;
            if(workbenchRouteTest && !frameLimit)frameLimit=workbenchRouteGpuTest?150:800;
            if(workbenchFootLockTest && !frameLimit)frameLimit=workbenchFootLockGpuTest?150:480;
            if(workbenchContactTest && !frameLimit)frameLimit=80;
            if(workbenchLoopTest && !frameLimit)frameLimit=80;
            if(workbenchCharacterTest && !frameLimit)frameLimit=145;
            if(workbenchSmoke && !frameLimit) frameLimit=32;
            if(workbenchVisibilityTest && !frameLimit) frameLimit=24;
            if(workbenchRoughTest && !frameLimit) frameLimit=32;
            if(workbenchLabTest && !frameLimit) frameLimit=40;
            if(workbenchAsTest && !frameLimit) frameLimit=40;
            if(workbenchLightTest && !frameLimit) frameLimit=136;
            if(workbenchMirrorTest && !frameLimit) frameLimit=52;
        }
        if (!aoTimingPath.empty())
        {
            if (aoWarmup < 0 || aoWarmup > 10000 || aoMeasure < 2 || aoMeasure > 10000)
                throw std::runtime_error("Invalid AO timing counts");
            if (verifyPrepass || verifyCulling || aoCycleTest || aoResolutionCycle || resizeAfter ||
                cameraSweep != 0 || !capturePath.empty() || !benchmarkPath.empty() || cullingObserver ||
                hiZInspector || renderdocCapture)
                throw std::runtime_error("AO timing cannot combine verification, capture, resize, sweep, "
                                         "observer or other benchmarks");
            if (prepassMode == 0)
                prepassMode = 7;
            if (prepassMode != 7 || materialView || lightingView)
                throw std::runtime_error("AO timing requires final composition");
            if (!frameLimit)
                frameLimit = aoWarmup + aoMeasure + 1;
            if (frameLimit < aoWarmup + aoMeasure + 1)
                throw std::runtime_error("--frames too small for AO timing capture");
            paused = true;
        }
        if (captureEveryFrame && (capturePath.empty() || !frameLimit || captureFrame != 1 || aoCycleTest ||
                                  aoResolutionCycle || temporalCycle || resizeAfter || !aoTimingPath.empty()))
            throw std::runtime_error("--capture-every-frame requires --capture, bounded --frames and no "
                                     "cycle/resize/timing/capture-frame options");
        if (sweepStart < 0 || sweepStop < -1 || (sweepStop >= 0 && sweepStop < sweepStart) ||
            ((sweepStart != 0 || sweepStop != -1) && (!frameLimit || !aoTimingPath.empty())))
            throw std::runtime_error("Invalid camera sweep interval (zero-based bounded frame indices)");
        if (captureFrame < 1 || (frameLimit && captureFrame > frameLimit) ||
            (captureFrame != 1 && capturePath.empty()))
            throw std::runtime_error("Invalid --capture-frame (1-based, requires --capture)");
        if ((motionInstanceTest || motionResetAt >= 0) &&
            (!frameLimit || motionResetAt >= frameLimit || !aoTimingPath.empty()))
            throw std::runtime_error("Motion diagnostics require bounded --frames and no AO timing");
        if (width < 64 || height < 64 || width > 4096 || height > 4096 || resizeWidth < 64 ||
            resizeHeight < 64 || resizeWidth > 4096 || resizeHeight > 4096 || resizeAfter < 0)
            throw std::runtime_error("Invalid window/resize dimensions (64..4096)");
        if (resizeAfter && (!frameLimit || resizeAfter >= frameLimit))
            throw std::runtime_error("--resize-after requires a larger --frames limit");
        if (!benchmarkPath.empty())
        {
            if (prepassMode || resizeAfter || !scenePath.empty() || cullingObserver || hiZInspector ||
                verifyCulling || frameLimit || cameraSweep != 0 || !capturePath.empty())
                throw std::runtime_error("Culling benchmark cannot combine scene, observer, verification, "
                                         "frames, sweep or capture");
            if (benchmarkWarmup < 1 || benchmarkSamples < 2 || benchmarkRepeats < 1 ||
                benchmarkRepeats > 20 || benchmarkWarmup > 10000 || benchmarkSamples > 10000)
                throw std::runtime_error(
                    "Invalid benchmark warmup (1..10000), samples (2..10000), repeats (1..20)");
            occlusionScene = true;
            paused = true;
        }
        if (aoResolutionCycle && (frameLimit < 6 || !benchmarkPath.empty()))
            throw std::runtime_error("AO resolution cycle requires --frames >=6 and no benchmark");
        if (aoCycleTest && (!frameLimit || frameLimit < 8 || !benchmarkPath.empty()))
            throw std::runtime_error("--ao-cycle-test requires --frames >=8 and no benchmark");
        if (cameraSweep != 0.0f && !frameLimit)
            throw std::runtime_error("--camera-sweep requires a bounded --frames run");
        if (occlusionScene && !stressCount)
            stressCount = 1600;
        if (occlusionScene && !pitchSpecified)
            pitch = 25.0f;
#ifdef _WIN32
        RENDERDOC_API_1_0_0 *renderdoc = nullptr;
        if (renderdocCapture)
        {
            auto module = GetModuleHandleA("renderdoc.dll");
            auto get = module
                           ? reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI"))
                           : nullptr;
            if (!get || !get(eRENDERDOC_API_Version_1_0_0, reinterpret_cast<void **>(&renderdoc)))
                throw std::runtime_error("Launch under RenderDoc to use --renderdoc-capture");
        }
#endif
        if (temporalCycle && (frameLimit < 6 || !aoTimingPath.empty()))
            throw std::runtime_error("Temporal cycle requires --frames >= 6 and no AO timing");
        if (aoMotionScene &&
            (!scenePath.empty() || stressCount || motionInstanceTest || !aoTimingPath.empty()))
            throw std::runtime_error(
                "AO motion scene is standalone and cannot use other scenes/instance tests/timing");
        if (aoBoxStep && (!aoMotionScene || !frameLimit))
            throw std::runtime_error("Box step requires bounded AO motion scene");
        if (!animatedPath.empty() && (!scenePath.empty() || stressCount || aoMotionScene ||
                                      motionInstanceTest || aoBoxStep || !aoTimingPath.empty()))
            throw std::runtime_error(
                "Animated scene is standalone; no stress/other scene/instance tests/timing");
        if(!legIkSide.empty() && (animatedPath.empty() || animationName!="Idle" || animationControlsTest))
            throw std::runtime_error("Leg IK requires --animated-scene and uses a fixed Idle base; omit other --animation clips and animation-controls-test");
        if(legIkCycle && (legIkSide.empty() || frameLimit<6))throw std::runtime_error("Leg IK cycle needs --leg-ik and --frames >=6");
        if(showBones && legIkSide.empty())throw std::runtime_error("--show-bones requires --leg-ik");
        if(posePanelTest && (legIkSide!="control" || frameLimit<40))throw std::runtime_error("Pose panel test needs --leg-ik control and --frames >=40");
        if(characterControlTest && (legIkSide!="control" || frameLimit<1))throw std::runtime_error("Character test needs --leg-ik control and --frames");
        if(legIkSide=="control" && (animationFrozen>=0 || legIkCycle))throw std::runtime_error("Interactive control uses live movement, not animation-time or IK cycle tests");
        if(walkControlsTest && (legIkSide!="walk" || frameLimit<9 || legIkCycle))throw std::runtime_error("Walk controls test needs --leg-ik walk, --frames >=9 and no IK cycle");
        if(reflectionReference){
            if(!roughRayScene)throw std::runtime_error("Reflection reference requires --rough-reflection-scene");
            reflectionSamples=256;reflectionDenoise=false;reflectionTemporal=false;paused=true;cameraSweep=0;
            if(!animatedPath.empty() && animationFrozen<0)animationFrozen=.52f;
        }
        if(reflectionMotionScene && (!animatedPath.empty() || (workbench && workbenchState->scene!=3) || (!reflectionReprojection && (!std::isfinite(reflectionObjectOffset) || reflectionHitReprojection)) || cameraSweep!=0 || !paused || !rayTimingPath.empty()))throw std::runtime_error("Rigid reflection experiment requires fixed camera/light, motion temporal mode, no character/workbench/ray timing");
        if(reflectionMotionScene && (temporalAo || prepassMode==8))throw std::runtime_error("Rigid reflection experiment does not supply primary vertex motion; temporal AO/motion view are unavailable");
        if(reflectionVarianceCycle && (!roughRayScene || frameLimit<12))throw std::runtime_error("Variance cycle requires rough reflections and --frames >=12");
        if(reflectionHitCycle && ((!reflectionMotionScene && !(roughRayScene && !animatedPath.empty())) || frameLimit<12))throw std::runtime_error("Hit cycle requires rigid/skinned rough reflections and --frames >=12");
        if(reflectionSupportCycle && (!reflectionMotionScene || frameLimit<12))throw std::runtime_error("Support cycle requires rigid scene and --frames >=12");
        if((reflectionHistorySupport>=0 || reflectionFixedPhase) && !reflectionMotionScene)throw std::runtime_error("Support/fixed phase options require rigid experiment");
        if(reflectionFixedPhase && (!frameLimit || !std::isfinite(reflectionObjectOffset)))throw std::runtime_error("Fixed phase requires bounded frames and held object offset");
        if(!reflectionDumpFrames.empty() && (reflectionDump.empty() || !frameLimit || *std::max_element(reflectionDumpFrames.begin(),reflectionDumpFrames.end())>frameLimit))throw std::runtime_error("Selected dumps require a prefix and frames within the bounded run");
        if(reflectionHistoryCycle && (!reflectionMotionScene || frameLimit<12))throw std::runtime_error("History cycle requires rigid motion scene and --frames >=12");
        if(reflectionObjectStep && (!reflectionMotionScene || frameLimit<8 || std::isfinite(reflectionObjectOffset)))throw std::runtime_error("Object step requires rigid motion scene, --frames >=8 and no fixed offset");
        if((reflectionHitReprojection || reflectionHistoryBilinear) && !reflectionMotionScene && !(roughRayScene && !animatedPath.empty()))throw std::runtime_error("Hit history requires a rigid motion scene or animated rough reflections");
        if((!reflectionMotionTiming.empty() || std::isfinite(reflectionObjectOffset)) && !reflectionMotionScene)throw std::runtime_error("Rigid reflection options require --reflection-motion-scene");
        if(!reflectionMotionTiming.empty() && (!frameLimit || verifyRay || resizeAfter || aoResolutionCycle || reflectionHitCycle || reflectionHistoryCycle || reflectionObjectStep || reflectionSupportCycle || reflectionFixedPhase))throw std::runtime_error("Rigid timing requires bounded frames without validation readback or rebuilding");
        if(reflectionTemporalCycle && (!roughRayScene || frameLimit<8))throw std::runtime_error("Reflection temporal cycle requires rough scene and --frames >=8");
        if(reflectionSamples<1 || reflectionSamples>256)throw std::runtime_error("Reflection samples must be 1..256");
        if(reflectionAdaptive && (!reflectionMotionScene || reflectionSamples>4 || reflectionFurnace || reflectionReference))throw std::runtime_error("Adaptive sampling requires rigid scene, budget 1..4 and no reference/furnace mode");
        if((reflectionDisplay==4 || reflectionDisplay==5) && !reflectionMotionScene)throw std::runtime_error("Sampling heatmap requires rigid reflection lab");
        if(!reflectionDump.empty() && (!roughRayScene || !verifyRay))throw std::runtime_error("Reflection dumps require rough scene and --verify-ray-query");
        if(rayScene && (!scenePath.empty() || stressCount || aoMotionScene || motionInstanceTest || !aoTimingPath.empty() || !benchmarkPath.empty()))throw std::runtime_error("Ray Query scene cannot combine other scenes or timing harnesses");
        if((verifyRay || rayCycle || rayView) && !rayScene)throw std::runtime_error("Ray diagnostics require --ray-query-scene");
        if(rayView<0 || rayView>2 || (rayCycle && frameLimit<4))throw std::runtime_error("Ray view must be 0..2; cycle test needs --frames >=4");
        if(rayScene && !pitchSpecified)pitch=14.f;
        if(rayScene && !animatedPath.empty() && !yawSpecified)yaw=roughRayScene?0.f:20.f;
        if(animationControlsTest && (animatedPath.empty() || frameLimit<13))
            throw std::runtime_error("--animation-controls-test requires --animated-scene and --frames >=13");
        if (!animatedPath.empty() && !rayScene && !yawSpecified)
            yaw = legIkSide.empty()?90.f:legIkSide=="right"?45.f:135.f;
        if(taa && (workbenchStairsTest || reflectionMotionScene || !rayTimingPath.empty() || !aoTimingPath.empty() || !benchmarkPath.empty() || workbenchMirrorTest || workbenchLightTest || workbenchAsTest || workbenchSmoke || workbenchRoughTest || workbenchVisibilityTest || workbenchLabTest || workbenchCharacterTest || workbenchLoopTest || workbenchContactTest || workbenchFootLockTest || workbenchRouteTest))throw std::runtime_error("Basic TAA cannot combine rigid experiments, benchmark captures or workbench smoke modes");
        if(!taaDump.empty() && (!frameLimit || !taa))throw std::runtime_error("TAA dumps require bounded frames and --taa on");
        if(taaCycle && (!taa || frameLimit<12))throw std::runtime_error("TAA cycle requires --taa on and at least 12 frames");
        if(taaResetFrame>=0 && (!taa || !frameLimit || taaResetFrame>=frameLimit))throw std::runtime_error("TAA reset frame must be within a bounded TAA run");
        Window window(width, height, workbench?"Vulkan Rendering Lab | Renderer Workbench":"Vulkan Rendering Lab");
        if(workbench)glfwSetWindowSizeLimits(window.GetHandle(),1000,640,GLFW_DONT_CARE,GLFW_DONT_CARE);
        unsigned taaGeneration=0;
        auto createContext = [&]() {
            auto result = std::make_unique<VulkanContext>(window, scenePath, stressCount, verifyCulling,
                                                          occlusionScene, mixedScene, verifyPrepass, halfAo,
                                                          aoMotionScene, animatedPath,rayScene,verifyRay,roughRayScene,legIkSide,splitRayBlas,deviceLocalRayTriangles,deviceLocalSkinningOutput,deviceLocalSkinningInput,deviceLocalSkinningDelta,reflectionMotionScene,workbench && workbenchState->scene==5,reviewSkinningOnly);
            if(rayScene)result->SetRayBlasRebuild(rebuildRayBlas);
            if(reflectionMotionScene){result->SetReflectionHitReprojection(reflectionHitReprojection);result->SetReflectionHistoryBilinear(reflectionHistoryBilinear);result->SetReflectionHistorySupport(reflectionHistorySupport);result->SetReflectionFixedPhase(reflectionFixedPhase);result->SetReflectionAdaptive(reflectionAdaptive);result->SetReflectionAdaptiveTemporal(reflectionAdaptiveTemporal);}
            if(rayScene){result->SetRayReflections(rayEnabled,rayView);result->SetMirrorStyles(mirrorStyles);result->SetReflectionDenoise(reflectionDenoise);result->SetReflectionHitGuidance(reflectionHitGuidance);result->ConfigureReflectionSampling(reflectionSamples,reflectionDump,reflectionFurnace);result->SetReflectionDisplay(reflectionDisplay);result->SetReflectionReprojection(reflectionReprojection);result->SetReflectionTemporal(reflectionTemporal);}
            if(!reflectionMotionScene && roughRayScene){result->SetReflectionHitReprojection(reflectionHitReprojection);result->SetReflectionHistoryBilinear(reflectionHistoryBilinear);}
            result->SetReflectionBoundaryFilter(reflectionBoundaryFilter);
            result->ConfigureReflectionVariance(reflectionVariance,reflectionVarianceStrength,reflectionVarianceFloor,reflectionVarianceNoiseAware);
            if (!animatedPath.empty())
            {
                if(legIkSide.empty())result->SetAnimationClip(animationName);
                result->SetDualQuaternionSkinning(skinningMode == "dual-quaternion");
                result->SetSurfaceSkinningNormals(skinningNormals == "surface");
                if(animationFrozen>=0)result->SetAnimationTime(animationFrozen);
                result->Playback()->visible=animationPanel && legIkSide!="control";
                if(posePanelTest)result->SetPostureConfigPath("build/pose-panel-validation/session.cfg");
                result->SetSkeletonDebug(showBones);
            }
            result->SetOcclusion(occlusion);
            result->SetCulling(culling, verifyCulling);
            result->SetInspection(materialView, lightingView, environmentDegrees);
            result->ConfigureShadowDiagnostic(shadowMode, yaw, pitch, paused);
            result->ConfigureCullingCamera(cameraDistance, targetOffsetX);
            result->ConfigureAo(aoRadius, aoBias, aoSamples, planeAwareBlur);
            result->ConfigurePrepass(prepassMode, depthRange);
            result->SetTemporalAo(temporalAo);
            result->SetVaryingAoSampling(varyingSampling);
            result->SetAoHistoryView(aoHistoryView);
            result->SetAdaptiveAo(adaptiveAo);
            result->ConfigureHiZInspector(hiZInspector, inspectInstance, inspectMip, inspectGroup);
            if (cullingObserver)
                result->StartCullingObserver();
            result->ConfigureTaa(taa,taaJitter,taaDump.empty()?"":taaDump+".generation"+std::to_string(taaGeneration++));
            if(workbench) result->EnableWorkbench(workbenchState);
            if(workbench && workbenchState->scene==5 && (workbenchStairsTest || workbenchStairsInspect || motionReview==2))result->StartStairCourse(workbenchState->stairIK);
            if(workbenchStairsInspect && workbenchState->scene==5){result->SetStairInspectionView(true);result->SetSkeletonDebug(true);workbenchState->skeleton=true;result->SeekStairCourse(stairInspectTime);if(stairFlatFoot)result->SetStairToeOff(false);}
            if(workbench && workbenchState->scene==4){
                if(walkLoopStart!=-1)result->SetWalkLoopRange(walkLoopStart,walkLoopEnd);
                if(walkLoopPreview)result->SetWalkLoopPreview(true);
                if(walkLoopStart!=-1 || walkLoopPreview)workbenchState->loopInspector=true;
            }
            if(motionReview){
                workbenchState->motionReview=motionReview;
                result->SetMotionReviewView(motionReview==2,reviewView,reviewFreeNavigation);result->SetSkeletonDebug(true);workbenchState->skeleton=true;
                result->Playback()->speed=1;result->Playback()->playing=true;
                if(motionReview==1){result->SetPhaseStopping(false);result->SetAuthoredFootLock(reviewFootLock);if(!reviewFootLock)result->SetContactLabels(false);result->SetPhaseStopping(reviewPhaseStop);}
                if(reviewSourceClip)result->StartWalkSourcePreview();
                if(reviewManualStairs)result->StartManualStairCourse(true);
                if(reviewContinuousStairs)result->StartContinuousStairCourse(true,reviewTerrainWalk);
            }
            if(workbenchSmoke && result->Playback()) { result->SetAnimationTime(.5f); result->Playback()->playing=false; }
            return result;
        };
        if (!rayTimingPath.empty()) {
            if (!rayScene || !aoTimingPath.empty() || verifyRay || verifyPrepass || rayCycle || resizeAfter ||
                captureEveryFrame || !capturePath.empty() || animationControlsTest || temporalCycle ||
                aoResolutionCycle || aoCycleTest || legIkCycle || characterControlTest || posePanelTest ||
                walkControlsTest || cameraSweep != 0)
                throw std::runtime_error("Ray timing requires a Ray Query scene without diagnostics, captures or state cycling");
            if (rayWarmup < 0 || rayWarmup > 10000 || rayMeasure < 2 || rayMeasure > 10000)
                throw std::runtime_error("Invalid ray timing warmup (0..10000) or samples (2..10000)");
            frameLimit = rayWarmup + rayMeasure + 1; // Readback consumes the previous submission.
            paused = true;
        }
        if (!rayUpdateMode.empty()) {
            if (!rayScene || animatedPath.empty() || animationFrozen < 0 || !legIkSide.empty() ||
                verifyRay || verifyPrepass || verifyCulling || rayCycle || reflectionTemporalCycle ||
                animationControlsTest || temporalCycle || aoResolutionCycle || aoCycleTest || resizeAfter ||
                characterControlTest || posePanelTest || walkControlsTest || cameraSweep != 0 ||
                (!rayTimingPath.empty() && rayWarmup < 1))
                throw std::runtime_error("Ray update comparison requires --animation-time, an animated ray scene, at least one warmup frame and no cycling or diagnostics");
            paused = true;
        }
        auto context = createContext();
        context->SetRayGatherAll(rayGatherAll);
        if (!rayUpdateMode.empty()) context->ConfigureFixedRayPose(rayUpdateMode == "reuse");
        if (!rayTimingPath.empty()) {
            context->StartRayTiming(rayTimingPath, rayWarmup, rayMeasure);
            std::ofstream args(rayTimingPath + ".args.txt");
            if (!args) throw std::runtime_error("Cannot create ray timing arguments file");
            for (int i = 0; i < argc; ++i) args << std::quoted(argv[i]) << ' ';
            args << '\n';
            if (!args) throw std::runtime_error("Cannot write ray timing arguments file");
        }
        if (!aoTimingPath.empty())
        {
            context->StartAoTiming(aoTimingPath, aoWarmup, aoMeasure);
            std::ofstream args(aoTimingPath + ".args.txt");
            if (!args)
                throw std::runtime_error("Cannot create AO timing arguments file");
            for (int i = 0; i < argc; ++i)
                args << std::quoted(argv[i]) << ' ';
            args << '\n';
        }
        const bool initialHalfAo = halfAo;
        if (!benchmarkPath.empty())
        {
            context->RunCullingBenchmark(benchmarkPath, benchmarkWarmup, benchmarkSamples, benchmarkRepeats,
                                         benchmarkCaptures);
            return EXIT_SUCCESS;
        }
        if (!capturePath.empty() && captureFrame == 1 && !captureEveryFrame && !reviewKeyframes)
            context->CaptureNextFrame(capturePath);
        std::ofstream rigidTiming;
        if(!reflectionMotionTiming.empty()){rigidTiming.open(reflectionMotionTiming);if(!rigidTiming)throw std::runtime_error("Cannot open rigid reflection timing CSV");rigidTiming<<"frame,trace_ms,temporal_ms,spatial_ms,total_ms\n";rigidTiming<<std::setprecision(10);}
        std::ofstream reviewCsv;
        if(motionReview && !capturePath.empty()){
            reviewCsv.open(capturePath+".motion.csv");if(!reviewCsv)throw std::runtime_error("Cannot write motion review CSV");
            reviewCsv<<"frame,time,body_x,body_y,body_z,speed,phase,blend,left_x,left_y,left_z,right_x,right_y,right_z,left_candidate,right_candidate,left_weight,right_weight,left_error,right_error,stop_stage,stop_swing,move_requested,start_stage,start_swing,yaw,yaw_rate,source_preview,clip_time,phase_stop,landing_side,left_ankle_correction,left_joint_correction,left_contact_residual,left_limited,right_ankle_correction,right_joint_correction,right_contact_residual,right_limited,gather_planned,gather_side,stance_gap,left_planned_travel,right_planned_travel,left_placement_error,right_placement_error,left_clearance,right_clearance,manual_stairs,left_tread,right_tread,stair_active,stair_side,stair_direction,stair_steps,left_stair_clearance,right_stair_clearance,left_stair_error,right_stair_error,stair_heading,turn_sector,stair_kind,left_foot_heading,right_foot_heading,left_pivot_x,left_pivot_y,left_pivot_z,right_pivot_x,right_pivot_y,right_pivot_z,stair_phase,descent_drops,left_support_gap,right_support_gap,left_support_coverage,right_support_coverage,leg_lead,opposite_arm_lead,continuous_stairs,stair_travel_stage,stair_entries,stair_exits,entry_available,ground_blocked,navigation_waypoint,platform,left_surface_clearance,right_surface_clearance,left_platform_overhang,right_platform_overhang,platform_visits,platform_descents\n";
            reviewCsv<<std::setprecision(9);
        }
        int frames = 0;
        const double aoMotionStart = glfwGetTime();

        double lastFrameTime = glfwGetTime();

        while (!window.ShouldClose())
        {
            const double currentFrameTime = glfwGetTime();

            const double deltaTime = currentFrameTime - lastFrameTime;

            lastFrameTime = currentFrameTime;

            window.PollEvents();
            if(motionReview){
                if(workbenchState->scene!=(motionReview==1?4:5))throw std::runtime_error("Motion review scene changed during recording");
                context->SetMotionReviewView(motionReview==2,reviewView,reviewFreeNavigation);context->Playback()->speed=1;context->Playback()->playing=true;
                const auto& reviewState=context->CharacterController()->Current();
                if(!reviewState.authored || (motionReview==1 && reviewState.authoredFootLock!=reviewFootLock) || (motionReview==2 && !(reviewContinuousStairs?reviewState.stairTravel.enabled:reviewState.stairs)))throw std::runtime_error("Motion review configuration changed during capture");
                if(reviewSourceClip && !reviewState.sourcePreview)throw std::runtime_error("Original clip preview changed during capture");
            }
            if(taaResetFrame==frames)context->ResetMotionHistory();
            if(taaCycle && (frames==4 || frames==8))context->SetTaaEnabled(frames==8);

            if(workbench) {
                if(motionReview==1){
                    glm::vec3 input=frames<reviewReleaseFrame?glm::vec3(1,0,0):glm::vec3(0);
                    if(reviewStartStop)input=frames<8 || (frames>=96 && frames<168)?glm::vec3(1,0,0):frames>=258 && frames<330?glm::vec3(0,0,-1):glm::vec3(0);
                    if(reviewTurnStop)input=frames<96 || (frames>=252 && frames<312)?glm::vec3(1,0,0):frames<132?glm::vec3(0,0,-1):glm::vec3(0);
                    if(reviewSourceClip)input={};
                    context->SetCharacterControlInput(input);
                }
                if(reviewManualStairs)context->SetCharacterControlInput(frames>=24 && frames<240?glm::vec3(1,0,0):frames>=300 && frames<540?glm::vec3(-1,0,0):glm::vec3(0));
                if(reviewStairTurn)context->SetCharacterControlInput((frames>=24 && frames<240) || (frames>=630 && frames<1000)?glm::vec3(1,0,0):frames>=270 && frames<590?glm::vec3(0,0,-1):glm::vec3(0));
                if(reviewStairAcceptance)context->SetCharacterControlInput((frames>=24 && frames<240) || (frames>=660 && frames<720) || (frames>=940 && frames<1190)?glm::vec3(1,0,0):(frames>=270 && frames<350) || (frames>=420 && frames<620)?glm::vec3(0,0,-1):frames>=810 && frames<840?glm::vec3(-1,0,0):glm::vec3(0));
                if(reviewContinuousStairs && !reviewTerrainWalk){
                    const auto& state=context->CharacterController()->Current();const auto& stair=state.stairControl;
                    if(reviewContinuousStage==0 && state.stairs && stair.levels[0]==StairCourse::Count && stair.levels[1]==StairCourse::Count && !stair.active)reviewContinuousStage=1;
                    if(reviewContinuousStage==1 && std::abs(stair.sector)==4 && !stair.active && !stair.turnPair)reviewContinuousStage=2;
                    if(reviewContinuousStage==2 && state.stairTravel.exits && state.stairTravel.stage==CharacterLocomotion::State::StairTravel::Ground && ++reviewGroundFrames>120)reviewContinuousStage=3;
                    context->SetCharacterControlInput(frames<24 || reviewContinuousStage==3?glm::vec3(0):reviewContinuousStage==0?glm::vec3(1,0,0):glm::vec3(-1,0,0));
                }
                if(reviewTerrainWalk){
                    const auto& state=context->CharacterController()->Current();
                    const auto target=frames<780?glm::vec3(3.3f,0,.55f):glm::vec3(-1.6f,0,-.35f);
                    auto delta=target-state.position;delta.y=0;
                    context->SetCharacterControlInput(frames<24 || (frames>=700 && frames<780) || glm::length(delta)<.12f?glm::vec3(0):glm::normalize(delta));
                }
                if(reviewTerrainBody){
                    const auto& state=context->CharacterController()->Current();const auto& stair=state.stairControl;
                    if(reviewBodyStage==0 && stair.levels[0]==4 && stair.levels[1]==4 && !stair.active){reviewBodyStage=1;reviewBodyPause=0;}
                    if(reviewBodyStage==2 && state.stairTravel.exits && state.stairTravel.stage==CharacterLocomotion::State::StairTravel::Ground){reviewBodyStage=3;reviewBodyPause=0;}
                    if((reviewBodyStage==1 || reviewBodyStage==3 || reviewBodyStage==4) && ++reviewBodyPause>=180){++reviewBodyStage;reviewBodyPause=0;}
                    context->SetCharacterControlInput(frames<24?glm::vec3(0):reviewBodyStage==0?glm::vec3(1,0,0):reviewBodyStage==2?glm::vec3(-1,0,0):reviewBodyStage==4?glm::vec3(0,0,1):glm::vec3(0));
                }
                if(reviewTerrainStop){
                    const auto& state=context->CharacterController()->Current();const auto& stair=state.stairControl;
                    if(reviewStopStage==0 && stair.levels[0]==4 && stair.levels[1]==4 && !stair.active){reviewStopStage=1;reviewStopFrames=0;}
                    if(reviewStopStage==2 && stair.active && stair.goal.y<stair.start.y-.01f && stair.elapsed/stair.stepDuration>=.5f){reviewStopStage=3;reviewStopFrames=0;}
                    if(reviewStopStage==4 && state.stairTravel.exits && state.stairTravel.stage==CharacterLocomotion::State::StairTravel::Ground){reviewStopStage=5;reviewStopFrames=0;}
                    if((reviewStopStage==1 || reviewStopStage==3 || reviewStopStage==5 || reviewStopStage==6) && ++reviewStopFrames>=180){++reviewStopStage;reviewStopFrames=0;}
                    context->SetCharacterControlInput(frames<24?glm::vec3(0):reviewStopStage==0?glm::vec3(1,0,0):reviewStopStage==2 || reviewStopStage==4?glm::vec3(-1,0,0):reviewStopStage==6?glm::vec3(0,0,1):glm::vec3(0));
                }
                if(reviewFreeNavigation){
                    const auto& state=context->CharacterController()->Current();
                    const glm::vec3 targets[]={{-2,0,2.8f},{7.4f,0,2.8f},{7.4f,0,-2.8f},{-2,0,-2.8f},{-2,0,-.35f}};
                    if(state.stairs && (std::max(state.stairControl.levels[0],state.stairControl.levels[1])>=1 || (state.stairControl.active && state.stairControl.kind==0 && state.stairControl.target==1)))reviewFreeFinished=true;
                    glm::vec3 command(0);
                    if(reviewFreePause>0)--reviewFreePause;
                    else if(frames>=24 && !reviewFreeFinished){
                        if(reviewFreeWaypoint<5){auto delta=targets[reviewFreeWaypoint]-state.position;delta.y=0;const float distance=glm::length(delta);
                            if(distance<.25f){++reviewFreeWaypoint;reviewFreePause=90;}
                            else command=delta/std::max(.65f,distance);
                        }else command={1,0,0};
                    }
                    context->SetCharacterControlInput(command);
                }
                if(reviewPlatformWalk){
                    const auto& state=context->CharacterController()->Current();
                    if(reviewPlatformStage==0 && state.stairTravel.stage==CharacterLocomotion::State::StairTravel::Platform){reviewPlatformStage=1;reviewPlatformFrames=0;}
                    const int durations[]={0,120,60,90,60,180,60};
                    if(reviewPlatformStage>=1 && reviewPlatformStage<=6 && ++reviewPlatformFrames>durations[reviewPlatformStage]){++reviewPlatformStage;reviewPlatformFrames=0;}
                    if(reviewPlatformStage==7 && state.stairTravel.exits && state.stairTravel.stage==CharacterLocomotion::State::StairTravel::Ground){reviewPlatformStage=8;reviewPlatformFrames=0;}
                    if(reviewPlatformStage==8 && ++reviewPlatformFrames>120)reviewPlatformStage=9;
                    const auto command=frames<24 || reviewPlatformStage==2 || reviewPlatformStage==4 || reviewPlatformStage==6 || reviewPlatformStage==9?glm::vec3(0):reviewPlatformStage<=1?glm::vec3(1,0,0):reviewPlatformStage==3?glm::vec3(0,0,1):reviewPlatformStage==5?glm::vec3(0,0,-1):glm::vec3(-1,0,0);
                    context->SetCharacterControlInput(command);
                }
                if(reviewHandling){
                    const auto command=frames>=24 && frames<180?glm::vec3(-1,0,0):frames>=180 && frames<360?glm::vec3(0,0,1):frames>=450 && frames<570?glm::vec3(1,0,0):frames>=660 && frames<840?glm::vec3(0,0,-1):glm::vec3(0);
                    context->SetCharacterControlInput(command);
                }
                if(workbenchLabTest) QueueReflectionLabSmokeRequest(*workbenchState,frames);
                if(workbenchStairsTest){
                    const auto* c=context->CharacterController();
                    if(workbenchStairsInspect){
                        if(frames==4)context->SeekStairCourse(stairInspectTime+1.f/60);
                        if(frames==8)context->SeekStairCourse(stairInspectTime);
                        if(frames==12)context->SeekStairCourse(StairCourse::Delay+.65f*StairCourse::StepSeconds);
                        if(frames==16)context->SeekStairCourse(StairCourse::Delay+.86f*StairCourse::StepSeconds);
                        if(frames==17)context->SetStairToeOff(false);
                        if(frames==18)context->SetStairToeOff(true);
                        if(frames==19 && (!c->Current().stairToeOff || std::abs(c->Current().stairTime-(StairCourse::Delay+.86f*StairCourse::StepSeconds))>1e-5f))throw std::runtime_error("Toe-off toggle changed inspection time");
                        if(frames==20){context->StartStairCourse(true);context->SetStairInspectionView(true);context->Playback()->speed=.5;}
                        if(frames==30 && (c->Current().stairTime<.07f || c->Current().stairTime>.1f))throw std::runtime_error("Stair slow motion clock diverged");
                        if(frames==80)context->Playback()->speed=1;
                        if(frames==3 && (context->Playback()->playing || std::abs(c->Current().stairTime-stairInspectTime)>1e-5f))throw std::runtime_error("Stair inspection did not pause");
                        if(frames==5 && std::abs(c->Current().stairTime-stairInspectTime-1.f/60)>1e-5f)throw std::runtime_error("Stair frame-step missed target");
                    }
                    if(!c || !c->Current().stairs || c->Stairs().clamped || c->Stairs().clearance[0]<-.0005f || c->Stairs().clearance[1]<-.0005f)throw std::runtime_error("Stair replay violated contact/reach limits");
                    if(frames==210)context->SetHalfAo(true);
                    if(frames==215 && c->Current().stairTime<(workbenchStairsInspect?2.6f:3.4f))throw std::runtime_error("Rebuild lost stair progress");
                }
                if(workbenchRouteTest){
                    const auto* c=context->CharacterController();
                    if(frames==0)context->StartCharacterRoute(true,workbenchRouteGpuTest?4.25:0);
                    if(frames==325)context->SetHalfAo(true);
                    if(frames==330 && (!c->Current().routeMode || c->Current().routeTime<5))throw std::runtime_error("Rebuild lost turn replay clock");
                    if(frames==790 && (c->Current().routeTime!=CharacterLocomotion::RouteDuration || c->Current().walkBlend!=0 || c->Current().locks[0].weight!=0 || c->Current().locks[1].weight!=0))throw std::runtime_error("Turn replay did not settle");
                }
                if(workbenchFootLockTest){
                    const auto* c=context->CharacterController();
                    if(frames==0)context->SetAuthoredFootLock(true);
                    context->SetCharacterControlInput(frames<400?glm::vec3(1,0,0):glm::vec3(0));
                    if(frames==170){const auto& d=c->FootLockDiagnostics();std::cout<<"[Authored Lock] weights="<<d.weight[0]<<","<<d.weight[1]<<" errors="<<d.error[0]<<","<<d.error[1]<<std::endl;}
                    if(frames==180)context->SetHalfAo(true);
                    if(frames==185 && !c->Current().authoredFootLock)throw std::runtime_error("Rebuild lost authored lock state");
                    if(frames==290)context->SetAuthoredFootLock(false);
                    if(frames==300)context->SetAuthoredFootLock(true);
                    if(frames==470 && (c->Current().locks[0].weight>0 || c->Current().locks[1].weight>0 || c->Current().lockPelvisY!=0))throw std::runtime_error("Stopped authored foot locks failed to release");
                }
                if(workbenchContactTest){
                    const auto* c=context->CharacterController();
                    if(frames==0){context->SetWalkLoopPreview(true);context->SetContactGround(-.05f);context->SetContactWindow(0,.6f,.2f);context->SetContactWindow(1,.1f,.7f);context->SetContactLabels(true);}
                    if(frames==10)context->SeekWalkLoop(c->Current().loopStart+(c->LoopEnd()-c->Current().loopStart)*.15f);
                    if(frames==11 && (!c->DraftSupport(0) || !c->DraftSupport(1)))throw std::runtime_error("Draft double-support phase failed");
                    if(frames==20)context->SeekWalkLoop(c->Current().loopStart+(c->LoopEnd()-c->Current().loopStart)*.4f);
                    if(frames==21 && (c->DraftSupport(0) || !c->DraftSupport(1)))throw std::runtime_error("Draft right-support phase failed");
                    if(frames==30)context->SeekWalkLoop(c->Current().loopStart+(c->LoopEnd()-c->Current().loopStart)*.8f);
                    if(frames==31 && (!c->DraftSupport(0) || c->DraftSupport(1)))throw std::runtime_error("Draft left-support phase failed");
                    if(frames==40)context->SetContactGround(-.1f);
                    if(frames==50)context->SetHalfAo(true);
                    if(frames==54 && (!c->Current().contactLabels || c->Current().groundOffset!=-.1f))throw std::runtime_error("Rebuild lost contact metadata");
                    if(frames==60)context->SetWalkLoopRange(.4f,1.6f);
                    if(frames==61 && c->Current().contactLabels)throw std::runtime_error("Loop edit retained stale labels");
                    if(frames==65){context->SetContactGround(0);context->SetWalkLoopRange(10.f/24.f,1.875f);context->SetContactLabels(true);context->SeekWalkLoop(c->Current().loopStart+(c->LoopEnd()-c->Current().loopStart)*.4f);}
                }
                if(workbenchLoopTest){
                    if(frames==0){context->SetWalkLoopRange(.4f,1.6f);context->SetWalkLoopPreview(true);context->Playback()->speed=.25;}
                    if(frames==3)context->SeekWalkLoop(1.6f);
                    if(frames==4)context->Playback()->playing=true;
                    if(frames==10){context->SetWalkLoopRange(.65f,1.15f);context->SeekWalkLoop(.65f);}
                    if(frames==12)context->SeekWalkLoop(1.15f);
                    if(frames==14){context->Playback()->playing=true;context->Playback()->speed=2;}
                    if(frames==50)context->ResetCharacterControl();
                    if(frames==55)context->SetHalfAo(true);
                    if(frames==59){const auto* c=context->CharacterController();if(!c || !c->Current().loopPreview || c->Current().loopStart!=.65f || c->LoopEnd()!=1.15f)throw std::runtime_error("Rebuild lost loop preview");}
                    if(frames==65)context->SetWalkLoopPreview(false);
                    if(frames==70){context->SetWalkLoopRange(0,context->CharacterController()->WalkDuration());context->SetWalkLoopPreview(true);context->Playback()->speed=.25;}
                }
                if(workbenchCharacterTest){
                    if(frames==90){
                        const auto* controller=context->CharacterController();
                        if(!controller || !controller->Current().authored || controller->Current().walkTime<=0 || controller->Current().walkBlend<.5f)
                            throw std::runtime_error("Authored workbench movement did not advance");
                    }
                    if(frames==131 && (!context->CharacterController() || !context->CharacterController()->Current().authored))
                        throw std::runtime_error("Scene return lost authored locomotion mode");
                    if(frames==100)ApplyShowcaseTechnique(*context,*workbenchState,ShowcaseTechnique::LegIk,false);
                    if(frames==105)ApplyShowcaseTechnique(*context,*workbenchState,ShowcaseTechnique::LegIk,true);
                    if(frames==110)RequestShowcaseReset(*workbenchState);
                    if(frames==120)RequestShowcase(*workbenchState,0);
                    if(frames==130)RequestShowcase(*workbenchState,4);
                }
                if(workbenchAsTest){
                    if(frames==22)RequestShowcaseReset(*workbenchState);
                    if(frames==26)RequestShowcase(*workbenchState,4);
                    if(frames==34)RequestShowcase(*workbenchState,0);
                }
                if(workbenchLightTest){
                    if(frames==29)RequestShowcaseReset(*workbenchState);
                    if(frames==34)RequestShowcase(*workbenchState,4);
                    if(frames==40)RequestShowcase(*workbenchState,0);
                    if(frames==128)RequestShowcaseReset(*workbenchState);
                    if(frames==132)RequestShowcase(*workbenchState,4);
                }
                if(workbenchMirrorTest){if(frames==42)RequestShowcaseReset(*workbenchState);if(frames==46)RequestShowcase(*workbenchState,4);}
                if(workbenchSmoke) QueueShowcaseSmokeRequest(*workbenchState,frames);
                if(workbenchRoughTest && frames==28) RequestShowcaseReset(*workbenchState);
                if(workbenchVisibilityTest && frames==18) RequestShowcaseReset(*workbenchState);
                if(workbenchState->requestedScene>=0) {
                    const int scene=workbenchState->requestedScene;
                    context->FinishDiagnostics(); context.reset();
                    selectShowcase(scene); context=createContext();
                    std::cout << "[Workbench] Showcase: " << Workbench::SceneName(scene) << std::endl;
                    lastFrameTime=glfwGetTime();
                }
                if(workbenchSmoke) ExerciseShowcaseSmokeFrame(*context,*workbenchState,frames,capturePath);
                if(workbenchVisibilityTest) ExerciseVisibilitySmokeFrame(*context,*workbenchState,frames,capturePath);
                if(workbenchRoughTest) ExerciseRoughReflectionSmokeFrame(*context,*workbenchState,frames,capturePath);
                if(workbenchLabTest) ExerciseReflectionLabSmokeFrame(*context,*workbenchState,frames,capturePath);
                if(workbenchAsTest) ExerciseRayAsSmokeFrame(*context,*workbenchState,frames,capturePath);
                if(workbenchLightTest) ExerciseLightSmokeFrame(*context,*workbenchState,frames,capturePath);
                if(workbenchMirrorTest) ExerciseMirrorToolSmokeFrame(*context,*workbenchState,frames,capturePath);
                AdvanceReflectionLab(*context,*workbenchState,frameLimit?(frames?1./60.:0.):deltaTime);
            }

            if (aoResolutionCycle)
                context->SetHalfAo(frames >= 2 && frames < 4 ? !initialHalfAo : initialHalfAo);
            int framebufferWidth = 0, framebufferHeight = 0;
            glfwGetFramebufferSize(window.GetHandle(), &framebufferWidth, &framebufferHeight);
            if (framebufferWidth == 0 || framebufferHeight == 0)
            {
                if (context->AoTimingActive())
                    throw std::runtime_error("Window minimized during AO timing; rerun at fixed size");
                glfwWaitEventsTimeout(.05);
                continue;
            }
            const auto extent = context->Extent();
            if (uint32_t(framebufferWidth) != extent.width || uint32_t(framebufferHeight) != extent.height ||
                context->NeedsRebuild())
            {
                // Wait for a short quiet interval to avoid rebuilding on every mouse movement.
                double stable = glfwGetTime();
                int previousWidth = framebufferWidth, previousHeight = framebufferHeight;
                while (!window.ShouldClose() && glfwGetTime() - stable < .15)
                {
                    glfwWaitEventsTimeout(.025);
                    glfwGetFramebufferSize(window.GetHandle(), &framebufferWidth, &framebufferHeight);
                    if (framebufferWidth != previousWidth || framebufferHeight != previousHeight)
                    {
                        stable = glfwGetTime();
                        previousWidth = framebufferWidth;
                        previousHeight = framebufferHeight;
                    }
                }
                if (window.ShouldClose())
                    break;
                if (framebufferWidth == 0 || framebufferHeight == 0)
                    continue;
                if (context->AoTimingActive())
                    throw std::runtime_error("Window changed during AO timing; rerun at fixed size");
                halfAo = context->HalfAo();
                auto restore = context->SaveRuntimeState();
                context->FinishDiagnostics();
                context.reset();
                context = createContext();
                restore(*context);
                if (aoResolutionCycle && !capturePath.empty())
                    context->CaptureNextFrame(capturePath + (halfAo ? ".half.png" : ".full.png"));
                if (resizeAfter && !capturePath.empty())
                    context->CaptureNextFrame(capturePath + ".resized.png");
                std::cout << "[Resize] rebuilt complete renderer at " << context->Extent().width << 'x'
                          << context->Extent().height << std::endl;
                lastFrameTime = glfwGetTime();
                continue;
            }
            if (aoCycleTest)
            {
                const int modes[] = {0, 7, 0, 5, 6, 7, 0, 7};
                const int mode = modes[frames % 8];
                context->ConfigurePrepass(mode, depthRange);
                if (!capturePath.empty())
                    context->CaptureNextFrame(capturePath + ".frame" + std::to_string(frames) + ".mode" +
                                              std::to_string(mode) + ".png");
            }
            if (temporalCycle)
                context->SetTemporalAo(frames < 2 || frames >= 4);
            if (cameraSweep != 0.0f)
                context->ConfigureShadowDiagnostic(
                    shadowMode,
                    yaw + float(std::max(0,
                                         std::min(frames, sweepStop < 0 ? frames : sweepStop) - sweepStart)) *
                              cameraSweep,
                    pitch, paused);
#ifdef _WIN32
            if (renderdocCapture && frames == 0)
                renderdoc->TriggerCapture();
#endif
            if(reviewKeyframes){const std::vector<int> selected=reviewTerrainStop?std::vector<int>{0,60,120,180,240,360,480,600,720,900,1080,1260,1440,1620,1800,2399}:reviewHandling?std::vector<int>{0,30,45,60,90,120,180,240,300,360,450,510,600,720,840,1079}:reviewPlatformWalk?std::vector<int>{0,240,360,480,600,720,840,960,1080,1200,1320,1440,1560,1800,2100,2699}:reviewFreeNavigation?std::vector<int>{0,120,240,360,480,600,720,900,1080,1260,1440,1620,1800,2100,2400,3299}:reviewContinuousStairs?std::vector<int>{0,60,120,180,240,300,360,420,540,660,780,900,1020,1140,1260,1799}:reviewStairAcceptance?std::vector<int>{0,240,330,360,380,450,590,730,790,850,920,1000,1050,1100,1180,1199}:std::vector<int>{0,240,330,380,430,480,590,710,740,780,820,860,905,1019};if(std::find(selected.begin(),selected.end(),frames)!=selected.end())context->CaptureNextFrame(capturePath+".frame"+std::to_string(frames)+".png");}
            if (captureEveryFrame)
                context->CaptureNextFrame(capturePath + ".frame" + std::to_string(frames) + ".png");
            if (!capturePath.empty() && captureFrame > 1 && frames + 1 == captureFrame)
                context->CaptureNextFrame(capturePath);
            if (motionResetAt >= 0 && frames == motionResetAt)
                context->ResetMotionHistory();
            if (motionInstanceTest)
                context->SetMotionTestOffset(float(frames) * .08f);
            if (aoMotionScene)
                context->SetAoBoxOffset(aoBoxStep
                                            ? (frames < 24 ? -.9f : .9f)
                                            : AoBoxOffset(frameLimit ? float(frames) / 60.f
                                                                     : float(glfwGetTime() - aoMotionStart)));
            if(reflectionTemporalCycle){
                context->SetReflectionTemporal(frames<2 || frames>=4);
                if(frames==4)context->ConfigureReflectionSampling(16,reflectionDump,reflectionFurnace);
                if(frames==5)context->ConfigureReflectionSampling(reflectionSamples,reflectionDump,reflectionFurnace);
                if(frames==6)context->SetReflectionHitGuidance(false);
            }
            if(legIkCycle)context->SetLegIkEnabled(frames<2 || frames>=4);
            if(rayCycle){const bool enabled=frames%3!=1;const int view=frames%4==3?2:0;context->SetRayReflections(enabled,view);std::cout<<"[Ray Query Cycle] frame="<<frames<<" enabled="<<enabled<<" view="<<view<<'\n';}
            if(animationControlsTest){
                auto& c=*context->Playback();
                if(frames==1 && c.playing)c.Activate(AnimationControls::Play);
                if(frames==2){c.Press(float(12+300*.52/c.Duration()),146);c.scrubbing=false;}
                if(frames==3)c.Activate(AnimationControls::Faster);
                if(frames==4){c.Activate(AnimationControls::Linear);c.Activate(AnimationControls::Authored);}
                if(frames==5)c.Activate(AnimationControls::Next);
                if(frames==6)c.Activate(AnimationControls::Play);
                if(frames==8)c.Seek(c.Duration());
                if(frames==9)c.Activate(AnimationControls::Restart);
                if(frames==10){c.Activate(AnimationControls::Dual);c.Activate(AnimationControls::Surface);}
                if(frames==11)c.visible=false;
                if(frames==12)c.visible=true;
            }
            if(walkControlsTest){
                auto& c=*context->Playback();
                if(frames==0){c.Seek(7.99);c.playing=true;c.loop=false;}
                if(frames==3){c.Activate(AnimationControls::Restart);c.playing=true;}
                if(frames==4)c.Activate(AnimationControls::Faster);
                if(frames==5)c.Seek(3.2);
                if(frames==6){
                    // Seed the test without Seek's reset flag so AdvanceAnimation
                    // must detect the actual loop wrap itself.
                    c.time=7.99;c.discontinuity=false;c.loop=true;c.playing=true;
                }
                if(frames==8){c.Seek(8);c.loop=false;}
            }
            if(posePanelTest)context->RunPosePanelTest(frames);
            if(characterControlTest){
                const glm::vec3 input=frames<35?glm::vec3(1,0,0):frames<70?glm::vec3(0,0,-1):frames<90?glm::vec3(-1,0,0):glm::vec3(0);
                context->SetCharacterControlInput(input);
                if(!posePanelTest && frames==20)context->Playback()->playing=false;
                if(!posePanelTest && frames==23)context->Playback()->playing=true;
            }
            if(reflectionMotionScene && !workbench){
                const float time=frameLimit?float(frames)/60.f:float(glfwGetTime());
                const float offset=reflectionObjectStep?(frames<4?-2.f:.5f):std::isfinite(reflectionObjectOffset)?reflectionObjectOffset:.7f*std::sin(time*2.094395102f);
                context->SetReflectionObjectOffset(offset);
                if(reflectionSupportCycle){
                    const int expected=frames<4?0:frames<8?1:-1;
                    if(frames==0 || frames==4 || frames==8)context->SetReflectionHistorySupport(expected);
                    if(context->GetRoughReflectionReport().supportPolicy!=expected)throw std::runtime_error("Support policy lost through rebuilding");
                }
                if(reflectionHistoryCycle){
                    const bool expected=frames<4 || frames>=8;
                    if(frames==0 || frames==4 || frames==8)context->SetReflectionHistoryBilinear(expected);
                    if(context->GetRoughReflectionReport().historyBilinear!=expected)throw std::runtime_error("History sampling mode lost through rebuilding");
                }
            }
            if(reflectionVarianceCycle && (frames==0 || frames==4 || frames==8))context->ConfigureReflectionVariance(frames!=4);
            if(reflectionHitCycle){
                const bool expected=frames<4 || frames>=8;
                if(frames==0 || frames==4 || frames==8)context->SetReflectionHitReprojection(expected);
                if(context->GetRoughReflectionReport().hitReprojection!=expected)
                    throw std::runtime_error("Hit reprojection mode was not preserved through rebuilding");
            }
            if(!reflectionDumpFrames.empty()){
                const bool selected=std::find(reflectionDumpFrames.begin(),reflectionDumpFrames.end(),frames+1)!=reflectionDumpFrames.end();
                context->ConfigureReflectionSampling(reflectionSamples,selected?reflectionDump+".frame"+std::to_string(frames+1):"",reflectionFurnace);
                if(selected && !capturePath.empty())context->CaptureNextFrame(capturePath+".frame"+std::to_string(frames+1)+".png");
            }
            context->AdvanceAnimation(characterControlTest?1./30.:frameLimit?(frames?1./60.:0.):deltaTime);
            if(reviewCsv.is_open()){
                const auto* c=context->CharacterController();const auto& state=c->Current();const auto feet=c->AuthoredFeet();const auto d=c->FootLockDiagnostics();
                reviewCsv<<frames<<','<<frames/60.<<','<<state.position.x<<','<<state.position.y<<','<<state.position.z<<','<<state.speed<<','<<(motionReview==1?c->WalkPhase():state.stairTime)<<','<<state.walkBlend;
                for(const auto p:feet)reviewCsv<<','<<p.x<<','<<p.y<<','<<p.z;
                for(size_t side=0;side<2;++side)reviewCsv<<','<<(motionReview==1 && state.moveRequested && state.walkBlend>.99f && c->DraftSupport(side));
                for(float w:d.weight)reviewCsv<<','<<w;for(float e:d.error)reviewCsv<<','<<e;
                reviewCsv<<','<<int(state.stop.stage)<<','<<state.stop.swing<<','<<state.moveRequested<<','<<int(state.start.stage)<<','<<state.start.swing<<','<<state.yaw<<','<<state.yawRate<<','<<state.sourcePreview<<','<<state.loopStart+state.walkTime;
                const auto& stopDiagnostics=c->PhaseStopDiagnostics();
                reviewCsv<<','<<int(state.phaseStop.stage)<<','<<state.phaseStop.landingSide;
                for(size_t side=0;side<2;++side)reviewCsv<<','<<stopDiagnostics.ankleCorrection[side]<<','<<stopDiagnostics.jointCorrection[side]<<','<<stopDiagnostics.contactError[side]<<','<<stopDiagnostics.limited[side];
                reviewCsv<<','<<state.phaseStop.gatherPlanned<<','<<state.phaseStop.gatherSide<<','<<stopDiagnostics.stanceGap<<','<<stopDiagnostics.plannedTravel[0]<<','<<stopDiagnostics.plannedTravel[1]<<','<<stopDiagnostics.placementError[0]<<','<<stopDiagnostics.placementError[1]<<','<<stopDiagnostics.clearance[0]<<','<<stopDiagnostics.clearance[1];
                const auto& stair=state.stairControl;const auto& stairDiagnostics=c->Stairs();
                reviewCsv<<','<<state.manualStairs<<','<<stair.levels[0]<<','<<stair.levels[1]<<','<<stair.active<<','<<stair.side<<','<<stair.direction<<','<<stair.steps<<','<<stairDiagnostics.clearance[0]<<','<<stairDiagnostics.clearance[1]<<','<<stairDiagnostics.error[0]<<','<<stairDiagnostics.error[1];
                reviewCsv<<','<<stair.heading<<','<<stair.sector<<','<<stair.kind<<','<<stair.footYaw[0]<<','<<stair.footYaw[1];
                for(const auto point:stairDiagnostics.forefootActual)reviewCsv<<','<<point.x<<','<<point.y<<','<<point.z;
                reviewCsv<<','<<(stair.active?stair.elapsed/stair.stepDuration:1)<<','<<stair.descentDrops<<','<<stairDiagnostics.supportGap[0]<<','<<stairDiagnostics.supportGap[1]<<','<<stairDiagnostics.supportCoverage[0]<<','<<stairDiagnostics.supportCoverage[1]<<','<<stairDiagnostics.legLead<<','<<stairDiagnostics.oppositeArmLead;
                reviewCsv<<','<<state.stairTravel.enabled<<','<<int(state.stairTravel.stage)<<','<<state.stairTravel.entries<<','<<state.stairTravel.exits<<','<<state.stairTravel.entryAvailable<<','<<state.stairTravel.blocked<<','<<reviewFreeWaypoint;
                const auto& surface=c->SurfaceContacts();reviewCsv<<','<<state.stairTravel.platform<<','<<surface.clearance[0]<<','<<surface.clearance[1]<<','<<surface.outside[0]<<','<<surface.outside[1]<<','<<state.stairTravel.platformVisits<<','<<state.stairTravel.descents<<'\n';
            }
            if(walkControlsTest){
                const auto& c=*context->Playback();
                std::cout<<"[Walk Controls] frame="<<frames<<" time="<<std::setprecision(10)<<c.time
                    <<" playing="<<c.playing<<" loop="<<c.loop<<" speed="<<c.speed<<" reset="<<c.discontinuity<<std::endl;
            }
            if(animationControlsTest){const auto& c=*context->Playback();std::ostringstream state;state<<std::setprecision(10)<<"[Animation Controls] frame="<<frames<<" clip="<<c.clip<<" time="<<c.time<<" speed="<<c.speed<<" playing="<<c.playing<<" dual="<<c.dual<<" surface="<<c.surface<<" panel="<<c.visible<<'\n';std::cout<<state.str();}
            context->UpdateUniformBuffer();
            context->DrawFrame();
            if(rigidTiming.is_open()){const auto timing=context->GetRoughReflectionReport();if(timing.timingValid)rigidTiming<<(frames-1)<<','<<timing.traceMs<<','<<timing.temporalMs<<','<<timing.spatialMs<<','<<timing.totalMs<<'\n';}
            if(!workbench) context->UpdateWindowTitle(deltaTime);
            ++frames;
            if (resizeAfter && frames == resizeAfter)
                glfwSetWindowSize(window.GetHandle(), resizeWidth, resizeHeight);
            if (frameLimit && frames >= frameLimit)
                break;
        }
        context->FinishDiagnostics();
        if(motionReview && frames<frameLimit)throw std::runtime_error("Motion review closed before all frames were captured");
        if(workbenchStairsTest){
            const auto* c=context->CharacterController();
            if(frames<frameLimit || !c || !c->Current().stairs || c->Current().stairTime<StairCourse::Duration || c->Stairs().clamped)throw std::runtime_error("Stair replay did not complete");
            std::cout<<"[Stair Complete] frames="<<frames<<" time="<<c->Current().stairTime<<std::endl;
        }
        if(workbenchRouteTest){
            if(frames<frameLimit)throw std::runtime_error("Route test closed before completion");
            const auto& state=context->CharacterController()->Current();
            if(workbenchRouteGpuTest && frameLimit>=150 && (state.turnReleases==0 || state.routeTime<6.7))throw std::runtime_error("GPU replay did not exercise turning release");
            std::cout<<"[Route Complete] frames="<<frames<<" time="<<state.routeTime<<" turn_release="<<state.turnReleases<<" stop_release="<<state.stopReleases<<" gpu_reference="<<workbenchRouteGpuTest<<std::endl;
        }
        if(workbenchFootLockTest){
            if(frames<frameLimit)throw std::runtime_error("Authored foot lock test closed before completion");
            std::cout<<"[Authored Lock Complete] frames="<<frames<<" gpu_reference="<<workbenchFootLockGpuTest<<std::endl;
        }
    }
    catch (const std::exception &e)
    {
        std::cerr << "Application error: " << e.what() << std::endl;

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
