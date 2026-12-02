#include "Workbench/Workbench.h"
#include "Workbench/ShowcaseSmoke.h"
#include "Core/AnimationRig.h"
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
        bool workbenchLab=false,workbenchLabTest=false;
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
        bool rayGatherAll = false, splitRayBlas = false, deviceLocalRayTriangles = true, deviceLocalSkinningOutput = true, deviceLocalSkinningInput = true, deviceLocalSkinningDelta = true;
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
            if(option=="--workbench-lab"){workbench=true;workbenchLab=true;continue;}
            if(option=="--workbench-lab-test"){workbench=true;workbenchLab=workbenchLabTest=true;continue;}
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
                else throw std::runtime_error("Reflection view must be result|history|rejection|split|samples|variance");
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
                    "Usage: VulkanRenderingLab [--workbench | --no-workbench] [--ray-query-scene | --rough-reflection-scene] [--verify-ray-query] "
                    "[--skinning-delta-memory host|device] [--skinning-input-memory host|device] [--skinning-output-memory host|device] [--ray-triangle-memory host|device] [--ray-blas combined|split] [--ray-gather all|dynamic] [--ray-update-mode every-frame|reuse] [--ray-timing output.csv] [--ray-warmup 300] [--ray-measure 1000] "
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
        auto selectShowcase = [&](int scene) {
            const auto& preset=SelectShowcase(*workbenchState,scene);
            scenePath.clear(); legIkSide.clear();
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
        if (workbench) {
            if(int(workbenchSmoke)+int(workbenchVisibilityTest)+int(workbenchRoughTest)+int(workbenchLabTest)>1) throw std::runtime_error("Workbench test modes cannot be combined");
            if (!rayTimingPath.empty() || !aoTimingPath.empty() || !benchmarkPath.empty() ||
                verifyRay || verifyPrepass || verifyCulling || !legIkSide.empty() ||
                aoCycleTest || temporalCycle || aoResolutionCycle || rayCycle || reflectionTemporalCycle)
                throw std::runtime_error("Workbench uses curated showcases. Use --no-workbench for automated diagnostics and benchmarks.");
            selectShowcase(workbenchLab?3:workbenchVisibilityTest?2:workbenchRoughTest?1:0);
            bool explicitWidth=false, explicitHeight=false;
            for(int i=1;i<argc;++i) { explicitWidth|=std::string(argv[i])=="--width"; explicitHeight|=std::string(argv[i])=="--height"; }
            if(!explicitWidth) width=1600;
            if(!explicitHeight) height=900;
            if(workbenchSmoke && !frameLimit) frameLimit=32;
            if(workbenchVisibilityTest && !frameLimit) frameLimit=24;
            if(workbenchRoughTest && !frameLimit) frameLimit=32;
            if(workbenchLabTest && !frameLimit) frameLimit=40;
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
        if(reflectionHitCycle && (!reflectionMotionScene || frameLimit<12))throw std::runtime_error("Hit cycle requires rigid motion scene and --frames >=12");
        if(reflectionSupportCycle && (!reflectionMotionScene || frameLimit<12))throw std::runtime_error("Support cycle requires rigid scene and --frames >=12");
        if((reflectionHistorySupport>=0 || reflectionFixedPhase) && !reflectionMotionScene)throw std::runtime_error("Support/fixed phase options require rigid experiment");
        if(reflectionFixedPhase && (!frameLimit || !std::isfinite(reflectionObjectOffset)))throw std::runtime_error("Fixed phase requires bounded frames and held object offset");
        if(!reflectionDumpFrames.empty() && (reflectionDump.empty() || !frameLimit || *std::max_element(reflectionDumpFrames.begin(),reflectionDumpFrames.end())>frameLimit))throw std::runtime_error("Selected dumps require a prefix and frames within the bounded run");
        if(reflectionHistoryCycle && (!reflectionMotionScene || frameLimit<12))throw std::runtime_error("History cycle requires rigid motion scene and --frames >=12");
        if(reflectionObjectStep && (!reflectionMotionScene || frameLimit<8 || std::isfinite(reflectionObjectOffset)))throw std::runtime_error("Object step requires rigid motion scene, --frames >=8 and no fixed offset");
        if((reflectionHitReprojection || reflectionHistoryBilinear || !reflectionMotionTiming.empty() || std::isfinite(reflectionObjectOffset)) && !reflectionMotionScene)throw std::runtime_error("Rigid reflection options require --reflection-motion-scene");
        if(!reflectionMotionTiming.empty() && (!frameLimit || verifyRay || resizeAfter || aoResolutionCycle || reflectionHitCycle || reflectionHistoryCycle || reflectionObjectStep || reflectionSupportCycle || reflectionFixedPhase))throw std::runtime_error("Rigid timing requires bounded frames without validation readback or rebuilding");
        if(reflectionTemporalCycle && (!roughRayScene || frameLimit<8))throw std::runtime_error("Reflection temporal cycle requires rough scene and --frames >=8");
        if(reflectionSamples<1 || reflectionSamples>256)throw std::runtime_error("Reflection samples must be 1..256");
        if(reflectionAdaptive && (!reflectionMotionScene || reflectionSamples>4 || reflectionFurnace || reflectionReference))throw std::runtime_error("Adaptive sampling requires rigid scene, budget 1..4 and no reference/furnace mode");
        if(reflectionDisplay>=4 && !reflectionMotionScene)throw std::runtime_error("Sampling heatmap requires rigid reflection lab");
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
        Window window(width, height, workbench?"Vulkan Rendering Lab | Renderer Workbench":"Vulkan Rendering Lab");
        if(workbench)glfwSetWindowSizeLimits(window.GetHandle(),1000,640,GLFW_DONT_CARE,GLFW_DONT_CARE);
        auto createContext = [&]() {
            auto result = std::make_unique<VulkanContext>(window, scenePath, stressCount, verifyCulling,
                                                          occlusionScene, mixedScene, verifyPrepass, halfAo,
                                                          aoMotionScene, animatedPath,rayScene,verifyRay,roughRayScene,legIkSide,splitRayBlas,deviceLocalRayTriangles,deviceLocalSkinningOutput,deviceLocalSkinningInput,deviceLocalSkinningDelta,reflectionMotionScene);
            if(reflectionMotionScene){result->SetReflectionHitReprojection(reflectionHitReprojection);result->SetReflectionHistoryBilinear(reflectionHistoryBilinear);result->SetReflectionHistorySupport(reflectionHistorySupport);result->SetReflectionFixedPhase(reflectionFixedPhase);result->SetReflectionAdaptive(reflectionAdaptive);result->SetReflectionAdaptiveTemporal(reflectionAdaptiveTemporal);}
            if(rayScene){result->SetRayReflections(rayEnabled,rayView);result->SetMirrorStyles(mirrorStyles);result->SetReflectionDenoise(reflectionDenoise);result->SetReflectionHitGuidance(reflectionHitGuidance);result->ConfigureReflectionSampling(reflectionSamples,reflectionDump,reflectionFurnace);result->SetReflectionDisplay(reflectionDisplay);result->SetReflectionReprojection(reflectionReprojection);result->SetReflectionTemporal(reflectionTemporal);}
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
            if(workbench) result->EnableWorkbench(workbenchState);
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
        if (!capturePath.empty() && captureFrame == 1 && !captureEveryFrame)
            context->CaptureNextFrame(capturePath);
        std::ofstream rigidTiming;
        if(!reflectionMotionTiming.empty()){rigidTiming.open(reflectionMotionTiming);if(!rigidTiming)throw std::runtime_error("Cannot open rigid reflection timing CSV");rigidTiming<<"frame,trace_ms,temporal_ms,spatial_ms,total_ms\n";rigidTiming<<std::setprecision(10);}
        int frames = 0;
        const double aoMotionStart = glfwGetTime();

        double lastFrameTime = glfwGetTime();

        while (!window.ShouldClose())
        {
            const double currentFrameTime = glfwGetTime();

            const double deltaTime = currentFrameTime - lastFrameTime;

            lastFrameTime = currentFrameTime;

            window.PollEvents();

            if(workbench) {
                if(workbenchLabTest) QueueReflectionLabSmokeRequest(*workbenchState,frames);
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
                if(reflectionHitCycle){
                    const bool expected=frames<4 || frames>=8;
                    if(frames==0 || frames==4 || frames==8)context->SetReflectionHitReprojection(expected);
                    if(context->GetRoughReflectionReport().hitReprojection!=expected)
                        throw std::runtime_error("Rigid hit reprojection mode was not preserved through rebuilding");
                }
            }
            if(!reflectionDumpFrames.empty()){
                const bool selected=std::find(reflectionDumpFrames.begin(),reflectionDumpFrames.end(),frames+1)!=reflectionDumpFrames.end();
                context->ConfigureReflectionSampling(reflectionSamples,selected?reflectionDump+".frame"+std::to_string(frames+1):"",reflectionFurnace);
                if(selected && !capturePath.empty())context->CaptureNextFrame(capturePath+".frame"+std::to_string(frames+1)+".png");
            }
            context->AdvanceAnimation(characterControlTest?1./30.:frameLimit?(frames?1./60.:0.):deltaTime);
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
    }
    catch (const std::exception &e)
    {
        std::cerr << "Application error: " << e.what() << std::endl;

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
