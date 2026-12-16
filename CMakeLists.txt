cmake_minimum_required(VERSION 3.25)

project(VulkanRenderingLab LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Vulkan REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(tinyobjloader CONFIG REQUIRED)
find_path(STB_INCLUDE_DIRS "stb_image.h" REQUIRED)

# Pinned Dear ImGui 1.92.8, including its GLFW and Vulkan backends.
add_library(renderer_ui STATIC
    third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_glfw.cpp
    third_party/imgui/backends/imgui_impl_vulkan.cpp)
target_include_directories(renderer_ui PUBLIC third_party/imgui third_party/imgui/backends)
target_link_libraries(renderer_ui PUBLIC Vulkan::Vulkan glfw)

add_executable(VulkanRenderingLab
    src/main.cpp
    src/Workbench/Workbench.cpp
    src/Workbench/ReflectionLabPanel.cpp
    src/Workbench/Showcase.cpp
    src/Workbench/ShowcaseController.cpp
    src/Workbench/ShowcaseSmoke.cpp
    src/Core/GLTFLoader.cpp
    src/Core/Cgltf.cpp
    src/Core/LegIK.cpp
    src/Core/CharacterLocomotion.cpp
    src/Core/PhaseStop.cpp
    src/Core/AnimationRig.cpp
    src/Core/GpuSkinning.cpp
    src/Core/AnimationPanel.cpp
    src/Core/RoughReflectionFilter.cpp
    src/Core/FinalTaa.cpp
    src/Core/RayQueryReflections.cpp
    src/Core/InstancedScene.cpp
    src/Core/GpuCulling.cpp
    src/Core/CullingBatches.cpp
    src/Core/HiZ.cpp
    src/Core/ScenePrepass.cpp
    src/Core/TemporalAo.cpp
    src/Core/HiZInspector.cpp
    src/Core/CullingBenchmark.cpp
    src/Core/FrustumDebug.cpp

    src/Core/Window.h
    src/Core/Window.cpp

    src/Core/VulkanContext.h
    src/Core/VulkanContext.cpp

    src/Core/QueueFamily.h

    src/Core/PhysicalDevice.h
    src/Core/PhysicalDevice.cpp

    src/Core/LogicalDevice.h
    src/Core/LogicalDevice.cpp

    src/Core/SwapchainSupport.h
    src/Core/Swapchain.h
    src/Core/Swapchain.cpp

    src/Core/RenderPass.h
    src/Core/RenderPass.cpp

    src/Core/Framebuffer.h
    src/Core/Framebuffer.cpp

    src/Core/CommandManager.h
    src/Core/CommandManager.cpp

    src/Core/Renderer.h
    src/Core/Renderer.cpp

    src/Core/ShaderUtils.h
    src/Core/ShaderUtils.cpp
    src/Core/GraphicsPipeline.h
    src/Core/GraphicsPipeline.cpp

    src/Core/Vertex.h
    src/Core/Buffer.h
    src/Core/Buffer.cpp

    src/Core/Image.h
    src/Core/Image.cpp

    src/Core/UniformBufferObject.h

    src/Core/DescriptorManager.h
    src/Core/DescriptorManager.cpp

    src/Core/MeshData.h
    src/Core/OBJLoader.h
    src/Core/OBJLoader.cpp

    src/Core/TextureData.h
    src/Core/TextureData.cpp

    src/Core/TextureImage.h
    src/Core/TextureImage.cpp

    src/Core/ShadowRenderPass.h
    src/Core/ShadowRenderPass.cpp

    src/Core/ShadowFramebuffer.h
    src/Core/ShadowFramebuffer.cpp
    src/Core/ShadowPipeline.h
    src/Core/ShadowPipeline.cpp

    src/Core/DescriptorSetLayout.cpp
    src/Core/DescriptorSetLayout.h
    src/Core/SkyboxPipeline.cpp
    src/Core/SkyboxPipeline.h

    src/Core/EnvironmentRenderPass.cpp
    src/Core/EnvironmentFramebuffer.cpp
    src/Core/HDRToCubemapPipeline.cpp
    src/Core/HDRToCubemapDescriptorManager.cpp

    src/Core/PrefilterFramebuffer.h
    src/Core/PrefilterFramebuffer.cpp
    src/Core/PrefilterPipeline.h
    src/Core/PrefilterPipeline.cpp
    src/Core/PrefilterDescriptorManager.cpp
    src/Core/PrefilterPipeline.cpp

    src/Core/BRDFLUTRenderPass.cpp
    src/Core/BRDFLUTFramebuffer.cpp
    src/Core/BRDFLUTPipeline.cpp


    src/Core/IrradianceDescriptorManager.cpp
    src/Core/IrradianceFramebuffer.cpp
    src/Core/IrradiancePipeline.cpp
    src/Core/IrradianceRenderPass.cpp
)

target_link_libraries(VulkanRenderingLab
    PRIVATE
    renderer_ui
        Vulkan::Vulkan
        glfw
        glm::glm
        tinyobjloader::tinyobjloader
)

target_compile_definitions(VulkanRenderingLab
    PRIVATE
        GLM_FORCE_DEPTH_ZERO_TO_ONE
)

target_include_directories(VulkanRenderingLab
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${STB_INCLUDE_DIRS}
)
# Pin cgltf v1.15 in-tree; shaders are rebuilt whenever their source changes.
target_include_directories(VulkanRenderingLab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cgltf)
if(NOT Vulkan_GLSLC_EXECUTABLE)
    message(FATAL_ERROR "glslc is required to compile renderer shaders")
endif()


file(GLOB RENDERER_SHADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.comp")
set(SHADER_OUTPUTS)
foreach(SHADER IN LISTS RENDERER_SHADERS)
    get_filename_component(SHADER_NAME "${SHADER}" NAME)
    set(SPIRV "${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER_NAME}.spv")
    set(SHADER_FLAGS)
    if(SHADER_NAME MATCHES "^ray_query")
        list(APPEND SHADER_FLAGS --target-env=vulkan1.2)
    endif()
    add_custom_command(OUTPUT "${SPIRV}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
        COMMAND "${Vulkan_GLSLC_EXECUTABLE}" ${SHADER_FLAGS} "${SHADER}" -o "${SPIRV}"
        DEPENDS "${SHADER}" VERBATIM)
    list(APPEND SHADER_OUTPUTS "${SPIRV}")
endforeach()
set(RAY_SHADER "${CMAKE_CURRENT_BINARY_DIR}/shaders/triangle_ray.frag.spv")
add_custom_command(OUTPUT "${RAY_SHADER}"
    COMMAND "${Vulkan_GLSLC_EXECUTABLE}" --target-env=vulkan1.2 -DENABLE_RAY_QUERY=1 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.frag" -o "${RAY_SHADER}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.frag" VERBATIM)
set(ROUGH_SHADER "${CMAKE_CURRENT_BINARY_DIR}/shaders/rough_trace.comp.spv")
add_custom_command(OUTPUT "${ROUGH_SHADER}"
    COMMAND "${Vulkan_GLSLC_EXECUTABLE}" --target-env=vulkan1.2 -fshader-stage=compute -DENABLE_RAY_QUERY=1 -DROUGH_COMPUTE=1 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.frag" -o "${ROUGH_SHADER}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.frag" VERBATIM)
add_custom_target(RendererShaders DEPENDS ${SHADER_OUTPUTS} "${RAY_SHADER}" "${ROUGH_SHADER}")
add_dependencies(VulkanRenderingLab RendererShaders)

if(MSVC)
    target_compile_options(VulkanRenderingLab PRIVATE /utf-8)
endif()
include(CTest)
if(BUILD_TESTING)
    add_executable(MirrorStyleConfigTests tests/MirrorStyleConfigTests.cpp)
    target_include_directories(MirrorStyleConfigTests PRIVATE src)
    add_test(NAME MirrorStyleConfigTests COMMAND MirrorStyleConfigTests)
    add_executable(FinalTaaMathTests tests/FinalTaaMathTests.cpp)
    target_include_directories(FinalTaaMathTests PRIVATE src)
    target_link_libraries(FinalTaaMathTests PRIVATE glm::glm)
    add_test(NAME FinalTaaMathTests COMMAND FinalTaaMathTests)
endif()
if(BUILD_TESTING)
    add_executable(GLTFLoaderTests tests/GLTFLoaderTests.cpp src/Core/GLTFLoader.cpp src/Core/Cgltf.cpp src/Core/TextureData.cpp)
    target_include_directories(GLTFLoaderTests PRIVATE src/Core third_party/cgltf ${STB_INCLUDE_DIRS})
    target_link_libraries(GLTFLoaderTests PRIVATE Vulkan::Vulkan glfw glm::glm)
    add_test(NAME GLTFLoaderTests COMMAND GLTFLoaderTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/gltf-validation")
endif()

if(BUILD_TESTING)
    add_executable(InstancedSceneTests tests/InstancedSceneTests.cpp src/Core/InstancedScene.cpp)
    target_include_directories(InstancedSceneTests PRIVATE src)
    target_link_libraries(InstancedSceneTests PRIVATE Vulkan::Vulkan glfw glm::glm)
    add_test(NAME InstancedSceneTests COMMAND InstancedSceneTests)
endif()

if(BUILD_TESTING)
    add_executable(FrustumTests tests/FrustumTests.cpp)
    target_include_directories(FrustumTests PRIVATE src)
    target_link_libraries(FrustumTests PRIVATE glm::glm)
    add_test(NAME FrustumTests COMMAND FrustumTests)
endif()

if(BUILD_TESTING)
    add_executable(HiZTests tests/HiZTests.cpp)
    target_include_directories(HiZTests PRIVATE src)
    target_link_libraries(HiZTests PRIVATE glm::glm)
    add_test(NAME HiZTests COMMAND HiZTests)
endif()

if(BUILD_TESTING)
    add_executable(BenchmarkStatsTests tests/BenchmarkStatsTests.cpp)
    target_include_directories(BenchmarkStatsTests PRIVATE src)
    add_test(NAME BenchmarkStatsTests COMMAND BenchmarkStatsTests)
endif()

if(BUILD_TESTING)
    add_executable(CullingBatchesTests tests/CullingBatchesTests.cpp src/Core/CullingBatches.cpp src/Core/InstancedScene.cpp)
    target_include_directories(CullingBatchesTests PRIVATE src)
    target_link_libraries(CullingBatchesTests PRIVATE Vulkan::Vulkan glfw glm::glm)
    add_test(NAME CullingBatchesTests COMMAND CullingBatchesTests)
endif()

if(BUILD_TESTING)
    add_executable(AoBlurMathTests tests/AoBlurMathTests.cpp)
    target_include_directories(AoBlurMathTests PRIVATE src)
    target_link_libraries(AoBlurMathTests PRIVATE glm::glm)
    add_test(NAME AoBlurMathTests COMMAND AoBlurMathTests)
endif()

if(BUILD_TESTING)
    add_executable(MotionMathTests tests/MotionMathTests.cpp)
    target_include_directories(MotionMathTests PRIVATE src)
    target_link_libraries(MotionMathTests PRIVATE glm::glm)
    add_test(NAME MotionMathTests COMMAND MotionMathTests)
endif()

if(BUILD_TESTING)
    add_executable(AoMotionSceneTests tests/AoMotionSceneTests.cpp)
    target_include_directories(AoMotionSceneTests PRIVATE src)
    target_link_libraries(AoMotionSceneTests PRIVATE Vulkan::Vulkan glfw glm::glm)
    add_test(NAME AoMotionSceneTests COMMAND AoMotionSceneTests)
endif()

if(BUILD_TESTING)
    add_executable(AnimationRigTests tests/AnimationRigTests.cpp src/Core/AnimationRig.cpp src/Core/Cgltf.cpp)
    target_include_directories(AnimationRigTests PRIVATE src third_party/cgltf)
    target_link_libraries(AnimationRigTests PRIVATE glm::glm)
    add_test(NAME AnimationRigTests COMMAND AnimationRigTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/animation-validation/rig.gltf")
endif()

if(BUILD_TESTING)
    add_executable(AnimationControlsTests tests/AnimationControlsTests.cpp)
    target_include_directories(AnimationControlsTests PRIVATE src)
    add_test(NAME AnimationControlsTests COMMAND AnimationControlsTests)
endif()

if(BUILD_TESTING)
    add_executable(RayQueryMathTests tests/RayQueryMathTests.cpp)
    target_include_directories(RayQueryMathTests PRIVATE src)
    target_link_libraries(RayQueryMathTests PRIVATE Vulkan::Vulkan glfw glm::glm)
    add_test(NAME RayQueryMathTests COMMAND RayQueryMathTests)
endif()


if(BUILD_TESTING)
    add_executable(RoughReflectionEstimatorTests tests/RoughReflectionEstimatorTests.cpp)
    target_link_libraries(RoughReflectionEstimatorTests PRIVATE glm::glm)
    add_test(NAME RoughReflectionEstimatorTests COMMAND RoughReflectionEstimatorTests)
endif()


if(BUILD_TESTING)
    add_executable(ReflectionHistoryStateTests tests/ReflectionHistoryStateTests.cpp)
    target_include_directories(ReflectionHistoryStateTests PRIVATE src)
    add_test(NAME ReflectionHistoryStateTests COMMAND ReflectionHistoryStateTests)
endif()

if(BUILD_TESTING)
    add_executable(ReflectionMotionTests tests/ReflectionMotionTests.cpp)
    target_include_directories(ReflectionMotionTests PRIVATE src)
    target_link_libraries(ReflectionMotionTests PRIVATE Vulkan::Vulkan glm::glm)
    add_test(NAME ReflectionMotionTests COMMAND ReflectionMotionTests)
endif()

if(BUILD_TESTING)
    add_executable(ReflectionHistorySamplingTests tests/ReflectionHistorySamplingTests.cpp)
    target_include_directories(ReflectionHistorySamplingTests PRIVATE src)
    target_link_libraries(ReflectionHistorySamplingTests PRIVATE glm::glm)
    add_test(NAME ReflectionHistorySamplingTests COMMAND ReflectionHistorySamplingTests)
    add_executable(ReflectionVarianceTests tests/ReflectionVarianceTests.cpp)
    target_include_directories(ReflectionVarianceTests PRIVATE src)
    add_test(NAME ReflectionVarianceTests COMMAND ReflectionVarianceTests)
endif()


if(BUILD_TESTING)
    add_executable(LegIKTests tests/LegIKTests.cpp src/Core/LegIK.cpp src/Core/AnimationRig.cpp src/Core/Cgltf.cpp)
    target_include_directories(LegIKTests PRIVATE src/Core third_party/cgltf)
    target_link_libraries(LegIKTests PRIVATE glm::glm)
    add_test(NAME LegIKTests COMMAND LegIKTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/character.glb")
endif()

if(BUILD_TESTING)
    add_executable(CharacterLocomotionTests tests/CharacterLocomotionTests.cpp src/Core/CharacterLocomotion.cpp src/Core/PhaseStop.cpp src/Core/LegIK.cpp src/Core/AnimationRig.cpp src/Core/Cgltf.cpp)
    target_include_directories(CharacterLocomotionTests PRIVATE src/Core third_party/cgltf)
    target_link_libraries(CharacterLocomotionTests PRIVATE glm::glm)
    add_test(NAME CharacterLocomotionTests COMMAND CharacterLocomotionTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/character.glb")
endif()

if(BUILD_TESTING)
    add_executable(PoseControlsTests tests/PoseControlsTests.cpp)
    target_include_directories(PoseControlsTests PRIVATE src/Core)
    add_test(NAME PoseControlsTests COMMAND PoseControlsTests "${CMAKE_BINARY_DIR}/pose-controls-test.cfg")
endif()
if(BUILD_TESTING)
    add_executable(ShowcaseTests tests/ShowcaseTests.cpp src/Workbench/Showcase.cpp)
    target_include_directories(ShowcaseTests PRIVATE src)
    add_test(NAME ShowcaseTests COMMAND ShowcaseTests)
endif()
if(BUILD_TESTING)
    add_executable(VisibilityStatisticsTests tests/VisibilityStatisticsTests.cpp)
    target_include_directories(VisibilityStatisticsTests PRIVATE src)
    add_test(NAME VisibilityStatisticsTests COMMAND VisibilityStatisticsTests)
endif()

if(BUILD_TESTING)
    add_executable(AuthoredWalkingTests tests/AuthoredWalkingTests.cpp src/Core/CharacterLocomotion.cpp src/Core/PhaseStop.cpp src/Core/LegIK.cpp src/Core/AnimationRig.cpp src/Core/Cgltf.cpp)
    target_include_directories(AuthoredWalkingTests PRIVATE src/Core third_party/cgltf)
    target_link_libraries(AuthoredWalkingTests PRIVATE glm::glm)
    add_test(NAME AuthoredWalkingTests COMMAND AuthoredWalkingTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb")
endif()

if(BUILD_TESTING)
    add_executable(PhaseStopTests tests/PhaseStopTests.cpp src/Core/CharacterLocomotion.cpp src/Core/PhaseStop.cpp src/Core/LegIK.cpp src/Core/AnimationRig.cpp src/Core/Cgltf.cpp)
    target_include_directories(PhaseStopTests PRIVATE src/Core third_party/cgltf)
    target_link_libraries(PhaseStopTests PRIVATE glm::glm)
    add_test(NAME PhaseStopTests COMMAND PhaseStopTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb")
endif()

if(BUILD_TESTING)
    add_executable(ManualStairTests tests/ManualStairTests.cpp src/Core/CharacterLocomotion.cpp src/Core/PhaseStop.cpp src/Core/LegIK.cpp src/Core/AnimationRig.cpp src/Core/Cgltf.cpp)
    target_include_directories(ManualStairTests PRIVATE src/Core third_party/cgltf)
    target_link_libraries(ManualStairTests PRIVATE glm::glm)
    add_test(NAME ManualStairTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb")
    add_test(NAME ContinuousStairTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb" --continuous)
    add_test(NAME FreeStairNavigationTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb" --free-navigation)
    add_test(NAME PlatformLocomotionTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb" --platform)
    add_test(NAME LocomotionHandlingTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb" --handling)
    add_test(NAME TerrainLocomotionTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb" --terrain)
    add_test(NAME TerrainEdgeTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb" --terrain-edges)
    add_test(NAME TerrainBodyTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb" --terrain-body)
    add_test(NAME TerrainReleaseTests COMMAND ManualStairTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/character/final.glb" --terrain-release)
endif()
