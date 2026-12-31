cmake_minimum_required(VERSION 3.24)
project(VulkanSandbox LANGUAGES CXX C)
find_package(Vulkan 1.3 REQUIRED COMPONENTS glslc)
# Optional offline step. Neither Python nor texconv is needed to run prebuilt DDS files.
find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_custom_target(BistroTextures
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/CompressTextures.py"
        VERBATIM)
endif()

include(FetchContent)
set(deps "${CMAKE_CURRENT_SOURCE_DIR}/../../Deps")
set(GLFW_BUILD_DOCS OFF)
set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_INSTALL OFF)
FetchContent_Declare(glfw
    URL https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4
    URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01)
FetchContent_MakeAvailable(glfw)
include("${deps}/native/Meshoptimizer.cmake")
find_package(assimp CONFIG QUIET)
if(NOT TARGET assimp::assimp)
    set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "")
    set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "")
    set(ASSIMP_INSTALL OFF CACHE BOOL "")
    set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "")
    set(ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT OFF CACHE BOOL "")
    set(ASSIMP_BUILD_GLTF_IMPORTER ON CACHE BOOL "")
    set(ASSIMP_BUILD_MD5_IMPORTER ON CACHE BOOL "")
    set(ASSIMP_BUILD_COLLADA_IMPORTER ON CACHE BOOL "")
    set(ASSIMP_BUILD_OBJ_IMPORTER ON CACHE BOOL "")
    set(ASSIMP_NO_EXPORT ON CACHE BOOL "")
    set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "")
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "")
    FetchContent_Declare(assimp
        URL https://codeload.github.com/assimp/assimp/tar.gz/refs/tags/v5.4.3
        URL_HASH SHA256=66dfbaee288f2bc43172440a55d0235dfc7bf885dda6435c038e8000e79582cb)
    FetchContent_MakeAvailable(assimp)
endif()
set(FT_DISABLE_ZLIB ON CACHE BOOL "")
set(FT_DISABLE_BZIP2 ON CACHE BOOL "")
set(FT_DISABLE_PNG ON CACHE BOOL "")
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "")
set(FT_DISABLE_BROTLI ON CACHE BOOL "")
add_subdirectory("${deps}/freetype" freetype)
set(imgui "${deps}/imgui")
file(GLOB_RECURSE headers CONFIGURE_DEPENDS App/*.h Render/*.h Tests/*.h Tests/*.inl)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${headers})
file(GLOB runnerSources CONFIGURE_DEPENDS Tests/Runner/*.cpp Tests/Runner/Groups/*.cpp)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${runnerSources})
set(runtimeSources
    App/SandboxApp.cpp
    Tests/Runtime/VulkanSampleApp.cpp Tests/Runtime/SampleTools.cpp Tests/Runtime/LegacySampleApp.cpp)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${runtimeSources})
add_executable(VulkanSandbox Tests/main.cpp ${runnerSources} ${runtimeSources}
    Render/Capture/Writer.cpp ${headers}
    ${deps}/vendors.cpp ${deps}/json11/json11.cpp ${imgui}/imgui.cpp ${imgui}/imgui_widgets.cpp
    ${imgui}/imgui_tables.cpp ${imgui}/imgui_draw.cpp
    ${imgui}/backends/imgui_impl_glfw.cpp ${imgui}/backends/imgui_impl_vulkan.cpp)
# The runner and standalone header checks must see the same math and asset configuration.
add_library(SandboxBuildConfig INTERFACE)
target_compile_features(SandboxBuildConfig INTERFACE cxx_std_23)
target_link_libraries(SandboxBuildConfig INTERFACE Vulkan::Vulkan glfw assimp::assimp freetype meshoptimizer)
target_include_directories(SandboxBuildConfig INTERFACE . .. ../Engine ${imgui} ${deps}/stb ${deps}/glm ${deps})
# Compile the SDK C source with the same runtime as the application in both configurations.
get_filename_component(vulkanBin "${Vulkan_GLSLC_EXECUTABLE}" DIRECTORY)
find_path(SPIRV_REFLECT_DIR spirv_reflect.c HINTS "$ENV{VULKAN_SDK}/Source/SPIRV-Reflect"
          "${vulkanBin}/../Source/SPIRV-Reflect" REQUIRED)
add_library(SandboxDevice OBJECT
    "${SPIRV_REFLECT_DIR}/spirv_reflect.c" Render/Vulkan/ShaderReflection.cpp Render/Vulkan/ShaderModule.cpp
    Render/Vulkan/AccelerationStructure.cpp
    Render/Vulkan/Context.cpp Render/Vulkan/DeviceDispatch.cpp Render/Vulkan/Debug.cpp Render/Vulkan/DeviceMemory.cpp
    Render/Vulkan/TransferEncoder.cpp Render/Vulkan/Buffer.cpp Render/Vulkan/Image.cpp Render/Vulkan/Texture.cpp Render/Vulkan/Sampler.cpp
    Render/Vulkan/FrameSubmission.cpp Render/Vulkan/UploadBatch.cpp Render/Vulkan/Swapchain.cpp Render/Vulkan/Presentation.cpp
    Render/Vulkan/Material.cpp Render/Vulkan/MaterialVariants.cpp
    Render/Vulkan/Pipeline.cpp Render/Vulkan/DescriptorSets.cpp Render/Vulkan/RenderPass.cpp
    Render/Vulkan/RenderingEncoder.cpp)
target_include_directories(SandboxDevice PRIVATE "${SPIRV_REFLECT_DIR}")
target_link_libraries(SandboxDevice PUBLIC SandboxBuildConfig)
target_link_libraries(VulkanSandbox PRIVATE SandboxDevice)
set(defaultAssets "${CMAKE_CURRENT_SOURCE_DIR}/../../Bin/x64")
if(NOT DEFINED assetRoot AND NOT IS_DIRECTORY "${defaultAssets}")
    # Basic samples also run in a fresh checkout without a local asset pack.
    set(defaultAssets "${CMAKE_CURRENT_BINARY_DIR}/assets")
    file(MAKE_DIRECTORY "${defaultAssets}")
endif()
set(assetRoot "${defaultAssets}" CACHE PATH "Runtime assets (models, textures and scenes)")
set(shaderRoot "${CMAKE_CURRENT_SOURCE_DIR}/Shaders")
set(shaderDir "${shaderRoot}/Tutorials")
set(shaderOutput "${CMAKE_CURRENT_BINARY_DIR}/spv")
# Preserve the GLSL source tree in IDEs. ShaderBuild.cmake owns compilation.
file(GLOB_RECURSE shaderFiles CONFIGURE_DEPENDS "${shaderRoot}/*")
set_source_files_properties(${shaderFiles} PROPERTIES HEADER_FILE_ONLY TRUE)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${shaderFiles})
target_sources(VulkanSandbox PRIVATE ${shaderFiles})
target_include_directories(SandboxBuildConfig INTERFACE "${shaderDir}")
target_compile_definitions(SandboxBuildConfig INTERFACE
    TUTORIAL_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/../OpenGLSandbox/Assets"
    SANDBOX_ASSETS="${assetRoot}" TUTORIAL_FONT="${imgui}/misc/fonts/Roboto-Medium.ttf"
    SANDBOX_SHADER_SOURCE="${shaderRoot}" TUTORIAL_SPV="${shaderOutput}"
    GLM_FORCE_DEPTH_ZERO_TO_ONE)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT VulkanSandbox)
if(IS_DIRECTORY "${assetRoot}")
    set_property(TARGET VulkanSandbox PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${assetRoot}")
endif()
if(MSVC)
    target_link_options(VulkanSandbox PRIVATE /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll)
    target_compile_options(SandboxBuildConfig INTERFACE /bigobj /wd4819)
    target_compile_options(VulkanSandbox PRIVATE /MP)
endif()
# All front ends use the same stage selection, compiler options and dependency records.
set(shaderBuild "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Original/CompileShaders.cmake")
foreach(group IN ITEMS LegacyShaders TutorialShaders DebugDrawShaders OriginalShaders)
    set(selection)
    if(NOT group STREQUAL "OriginalShaders")
        set(selection "-DGROUP=${group}")
    endif()
    add_custom_target(${group}
        COMMAND "${CMAKE_COMMAND}" "-DGLSLC=${Vulkan_GLSLC_EXECUTABLE}" ${selection}
                "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/OriginalShaders" "-DOUTPUT=${shaderOutput}"
                -P "${shaderBuild}"
        SOURCES Tests/ShaderBuild.cmake Tests/Original/CompileShaders.cmake VERBATIM)
    add_dependencies(VulkanSandbox ${group})
endforeach()

# Use the same numerical IDs for the CLI, shaders and GPU smoke tests.
include(CTest)
if(BUILD_TESTING)
    if(Python3_Interpreter_FOUND)
        add_test(NAME ShaderBuild COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/Tests/ShaderBuildChecks.py")
        set_tests_properties(ShaderBuild PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
    endif()

    # Compile each boundary as the first include, without relying on Tests/main.cpp.
    add_library(SandboxHeaderChecks OBJECT EXCLUDE_FROM_ALL)
    target_link_libraries(SandboxHeaderChecks PRIVATE SandboxBuildConfig)
    foreach(header IN ITEMS Render/Vulkan/DeviceInfo.h Render/Vulkan/Context.h
                            Render/Vulkan/DeviceMemory.h Render/Vulkan/Buffer.h Render/Vulkan/Image.h
                            Render/Vulkan/GpuLifetime.h Render/Vulkan/FrameContext.h Render/Vulkan/FrameSubmission.h Render/Vulkan/UploadBatch.h
                            Render/Vulkan/Material.h Render/Vulkan/MaterialVariants.h
                            Render/Vulkan/Swapchain.h Render/Vulkan/Presentation.h
                            Render/Vulkan/Pipeline.h Render/Vulkan/ShaderModule.h Render/Vulkan/ShaderReflection.h Tests/ShaderReload.h
                            Render/Vulkan/DescriptorSets.h Render/Vulkan/DescriptorCache.h Render/Vulkan/RenderPass.h
                            Render/Vulkan/AccelerationStructure.h
                            Render/Vulkan/DeviceDispatch.h Render/Vulkan/RayTracingEncoder.h
                            Render/Vulkan/ProfilingEncoder.h Render/Vulkan/GpuTimestamps.h
                            Render/Vulkan/RenderingEncoder.h Render/Vulkan/RenderPassScope.h Render/Vulkan/DescriptorHeaps.h Render/Vulkan/TextureTable.h
                            Render/Vulkan/Texture.h Render/Vulkan/Sampler.h Render/Vulkan/Resources.h
                            App/SandboxApp.h Tests/VulkanSampleApp.h Tests/LegacySampleApp.h
                            Tests/Runner/TestRunner.h Tests/Runtime/CommandEncoder.h Tests/Tutorials/PassBindings.h
                            Tests/Tutorials/ResourceBindingEncoder.h Tests/Tutorials/ResourceStateTracker.h
                            Render/Vulkan/BarrierEncoder.h Render/Vulkan/TransferEncoder.h
                            Tests/Tutorials/SceneRenderer.h Tests/GltfViewerApp.h Tests/GfxBenchmark/GfxBenchmark.h)
        get_filename_component(stem "${header}" NAME_WE)
        set(probe "${CMAKE_CURRENT_BINARY_DIR}/HeaderChecks/${stem}.cpp")
        file(GENERATE OUTPUT "${probe}" CONTENT "#include \"${header}\"\n")
        target_sources(SandboxHeaderChecks PRIVATE "${probe}")
    endforeach()

    target_sources(VulkanSandbox PRIVATE Tests/RenderStatsChecks.cpp)
    foreach(mode IN ITEMS auto compute portable)
        add_test(NAME VectorProduct_${mode} COMMAND VulkanSandbox 82 --frames 146)
        set_tests_properties(VectorProduct_${mode} PROPERTIES
            ENVIRONMENT "EUGENIX_VK_VECTOR=${mode};VK_LAYER_VALIDATE_SYNC=1"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;\\[Error\\];mismatch at vector"
            PASS_REGULAR_EXPRESSION "Vector verified compute .*1048576 values"
            RUN_SERIAL TRUE TIMEOUT 60)
    endforeach()
    set_tests_properties(VectorProduct_compute PROPERTIES
        PASS_REGULAR_EXPRESSION "NV off.*Vector verified compute .*1048576 values")
    set_tests_properties(VectorProduct_auto PROPERTIES
        PASS_REGULAR_EXPRESSION "Vector verified NV .*1048576 values"
        SKIP_REGULAR_EXPRESSION "Vector product .*NV off")
    set_tests_properties(VectorProduct_portable PROPERTIES
        PASS_REGULAR_EXPRESSION "baseline FP32 .*NV off.*Vector verified compute .*1048576 values")

    add_executable(PresentationChecks Tests/PresentationChecks.cpp)
    target_link_libraries(PresentationChecks PRIVATE SandboxDevice)
    add_test(NAME Presentation COMMAND PresentationChecks)
    set_tests_properties(Presentation PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(UploadChecks Tests/UploadChecks.cpp)
    target_link_libraries(UploadChecks PRIVATE SandboxDevice)
    add_test(NAME Uploads COMMAND UploadChecks)
    set_tests_properties(Uploads PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(FrameSubmissionChecks Tests/FrameSubmissionChecks.cpp)
    target_link_libraries(FrameSubmissionChecks PRIVATE SandboxDevice)
    add_test(NAME FrameSubmission COMMAND FrameSubmissionChecks)
    set_tests_properties(FrameSubmission PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(VulkanResourceChecks Tests/VulkanResourceChecks.cpp)
    target_link_libraries(VulkanResourceChecks PRIVATE SandboxDevice)
    add_test(NAME VulkanResources COMMAND VulkanResourceChecks)
    set_tests_properties(VulkanResources PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(DeviceContextChecks Tests/DeviceContextChecks.cpp)
    target_link_libraries(DeviceContextChecks PRIVATE SandboxDevice)
    add_test(NAME DeviceContext COMMAND DeviceContextChecks)
    set_tests_properties(DeviceContext PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(DeviceFaultChecks Tests/DeviceFaultChecks.cpp)
    target_compile_features(DeviceFaultChecks PRIVATE cxx_std_23)
    target_link_libraries(DeviceFaultChecks PRIVATE Vulkan::Headers)
    add_test(NAME DeviceFault COMMAND DeviceFaultChecks)

    add_executable(SamplerChecks Tests/SamplerChecks.cpp)
    target_link_libraries(SamplerChecks PRIVATE SandboxDevice)
    add_test(NAME Samplers COMMAND SamplerChecks)
    set_tests_properties(Samplers PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(RenderPassChecks Tests/RenderPassChecks.cpp)
    target_link_libraries(RenderPassChecks PRIVATE SandboxDevice)
    add_test(NAME RenderPass COMMAND RenderPassChecks)
    set_tests_properties(RenderPass PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(DescriptorSetChecks Tests/DescriptorSetChecks.cpp)
    target_link_libraries(DescriptorSetChecks PRIVATE SandboxDevice)
    add_test(NAME DescriptorSets COMMAND DescriptorSetChecks)
    set_tests_properties(DescriptorSets PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(ResourceBindingEncoderChecks Tests/ResourceBindingEncoderChecks.cpp)
    target_link_libraries(ResourceBindingEncoderChecks PRIVATE SandboxDevice)
    add_test(NAME ResourceBindingEncoder COMMAND ResourceBindingEncoderChecks)
    set_tests_properties(ResourceBindingEncoder PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(BarrierEncoderChecks Tests/BarrierEncoderChecks.cpp)
    target_link_libraries(BarrierEncoderChecks PRIVATE SandboxDevice)
    add_test(NAME BarrierEncoder COMMAND BarrierEncoderChecks)
    set_tests_properties(BarrierEncoder PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(DescriptorCacheChecks Tests/DescriptorCacheChecks.cpp)
    target_compile_features(DescriptorCacheChecks PRIVATE cxx_std_23)
    target_include_directories(DescriptorCacheChecks PRIVATE .)
    target_link_libraries(DescriptorCacheChecks PRIVATE Vulkan::Headers)
    add_test(NAME DescriptorCache COMMAND DescriptorCacheChecks)

    add_executable(DynamicUniformBufferChecks Tests/DynamicUniformBufferChecks.cpp)
    target_compile_features(DynamicUniformBufferChecks PRIVATE cxx_std_23)
    target_link_libraries(DynamicUniformBufferChecks PRIVATE Vulkan::Headers)
    add_test(NAME DynamicUniformBuffer COMMAND DynamicUniformBufferChecks)

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${shaderDir}/lessons.glsl")
    file(STRINGS "${shaderDir}/lessons.glsl" tests REGEX "^const int ")
    foreach(entry IN LISTS tests)
        if(entry MATCHES "const int ([a-zA-Z0-9_]+) = ([0-9]+)")
            set(testName "${CMAKE_MATCH_1}")
            add_test(NAME "${testName}" COMMAND VulkanSandbox "${CMAKE_MATCH_2}" --frames 4)
            set_tests_properties("${testName}" PROPERTIES
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
                TIMEOUT 45 RUN_SERIAL TRUE)
        endif()
    endforeach()

    foreach(id IN ITEMS gl1 gl2 gl3 gl4 gl5 6 7 8 9 10 11 12 50 51 52 71)
        add_test(NAME Original${id} COMMAND VulkanSandbox "${id}" --frames 6)
        set_tests_properties(Original${id} PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 45 RUN_SERIAL TRUE)
    endforeach()

    # Exercise the shared headers with both sandbox GLM configurations.
    foreach(target IN ITEMS MathChecks MathChecksZO)
        add_executable(${target} ../SandboxCommon/Math/Tests/MathChecks.cpp)
        target_compile_features(${target} PRIVATE cxx_std_23)
        target_include_directories(${target} PRIVATE .. ${deps}/glm)
        add_test(NAME ${target} COMMAND ${target})
    endforeach()
    target_compile_definitions(MathChecksZO PRIVATE GLM_FORCE_DEPTH_ZERO_TO_ONE)

    add_executable(GameChecks ../SandboxCommon/Games/Tests/GameChecks.cpp)
    target_compile_features(GameChecks PRIVATE cxx_std_23)
    target_include_directories(GameChecks PRIVATE .. ${deps}/glm)
    target_compile_definitions(GameChecks PRIVATE
        LEVEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../OpenGLSandbox/Assets/LearnBreakout")
    add_test(NAME SharedGamesAndSimulation COMMAND GameChecks)

    add_executable(RenderQueueChecks ../SandboxCommon/Scenes/Tests/RenderQueueChecks.cpp)
    target_compile_features(RenderQueueChecks PRIVATE cxx_std_23)
    target_include_directories(RenderQueueChecks PRIVATE .. ${deps}/glm)
    add_test(NAME SharedRenderQueue COMMAND RenderQueueChecks)

    add_executable(SceneGraphChecks ../Engine/Scene/Tests/SceneGraphChecks.cpp)
    target_compile_features(SceneGraphChecks PRIVATE cxx_std_23)
    target_include_directories(SceneGraphChecks PRIVATE .. ${deps}/glm)
    add_test(NAME SceneGraph COMMAND SceneGraphChecks)

    add_executable(SceneChecks ../SandboxCommon/Scenes/Tests/SceneChecks.cpp)
    target_compile_features(SceneChecks PRIVATE cxx_std_23)
    target_include_directories(SceneChecks PRIVATE .. ${deps}/glm)
    add_test(NAME SharedScenes COMMAND SceneChecks)

    add_executable(PanelChecks ../SandboxCommon/UI/Tests/PanelChecks.cpp
        ${imgui}/imgui.cpp ${imgui}/imgui_widgets.cpp ${imgui}/imgui_tables.cpp ${imgui}/imgui_draw.cpp)
    target_compile_features(PanelChecks PRIVATE cxx_std_23)
    target_include_directories(PanelChecks PRIVATE .. ${deps}/glm ${imgui})
    target_compile_definitions(PanelChecks PRIVATE GLFW_INCLUDE_NONE)
    target_link_libraries(PanelChecks PRIVATE glfw)
    add_test(NAME SharedImGuiPanels COMMAND PanelChecks)

    add_executable(AssetChecks ../SandboxCommon/Assets/Tests/AssetChecks.cpp)
    target_compile_features(AssetChecks PRIVATE cxx_std_23)
    target_include_directories(AssetChecks PRIVATE .. ${deps}/glm ${deps}/stb)
    target_link_libraries(AssetChecks PRIVATE assimp::assimp)
    add_test(NAME ImageAndModelLoading COMMAND AssetChecks)
    set_tests_properties(ImageAndModelLoading PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(ImagingChecks ../SandboxCommon/Imaging/Tests/ImagingChecks.cpp)
    target_compile_features(ImagingChecks PRIVATE cxx_std_23)
    target_include_directories(ImagingChecks PRIVATE .. ${deps}/glm)
    add_test(NAME ProceduralImagesAndSSAO COMMAND ImagingChecks)

    add_executable(CameraChecks ../SandboxCommon/Camera/Tests/CameraChecks.cpp)
    target_compile_features(CameraChecks PRIVATE cxx_std_23)
    target_include_directories(CameraChecks PRIVATE .. ${deps}/glm)
    target_compile_definitions(CameraChecks PRIVATE GLFW_INCLUDE_NONE)
    target_link_libraries(CameraChecks PRIVATE glfw)
    add_test(NAME CameraControls COMMAND CameraChecks)

    add_executable(BufferDecodeChecks Tests/BufferDecodeChecks.cpp)
    target_compile_features(BufferDecodeChecks PRIVATE cxx_std_23)
    target_include_directories(BufferDecodeChecks PRIVATE . ${deps}/glm)
    target_link_libraries(BufferDecodeChecks PRIVATE Vulkan::Headers)
    add_test(NAME BufferDecode COMMAND BufferDecodeChecks)

    add_executable(RenderGraphCompilerChecks Tests/RenderGraphCompilerChecks.cpp)
    target_compile_features(RenderGraphCompilerChecks PRIVATE cxx_std_23)
    target_include_directories(RenderGraphCompilerChecks PRIVATE . ..)
    target_link_libraries(RenderGraphCompilerChecks PRIVATE Vulkan::Headers)
    add_test(NAME RenderGraphCompiler COMMAND RenderGraphCompilerChecks)

    add_executable(ResourceLifetimeChecks Tests/ResourceLifetimeChecks.cpp)
    target_compile_features(ResourceLifetimeChecks PRIVATE cxx_std_23)
    target_include_directories(ResourceLifetimeChecks PRIVATE .)
    target_link_libraries(ResourceLifetimeChecks PRIVATE Vulkan::Headers)
    add_test(NAME ResourceLifetime COMMAND ResourceLifetimeChecks)

    add_executable(SyncAnalysisChecks Tests/SyncAnalysisChecks.cpp)
    target_compile_features(SyncAnalysisChecks PRIVATE cxx_std_23)
    target_include_directories(SyncAnalysisChecks PRIVATE .)
    target_link_libraries(SyncAnalysisChecks PRIVATE Vulkan::Headers)
    add_test(NAME SyncAnalysis COMMAND SyncAnalysisChecks)

    add_executable(RenderGraphChecks Tests/RenderGraphChecks.cpp)
    target_compile_features(RenderGraphChecks PRIVATE cxx_std_23)
    target_include_directories(RenderGraphChecks PRIVATE .)
    target_link_libraries(RenderGraphChecks PRIVATE Vulkan::Headers)
    add_test(NAME RenderGraph COMMAND RenderGraphChecks)

    add_executable(ResourceHistoryChecks Tests/ResourceHistoryChecks.cpp)
    target_compile_features(ResourceHistoryChecks PRIVATE cxx_std_23)
    target_include_directories(ResourceHistoryChecks PRIVATE .)
    target_link_libraries(ResourceHistoryChecks PRIVATE Vulkan::Headers)
    add_test(NAME ResourceHistory COMMAND ResourceHistoryChecks)

    add_executable(DrawTraceChecks Tests/DrawTraceChecks.cpp)
    target_compile_features(DrawTraceChecks PRIVATE cxx_std_23)
    target_include_directories(DrawTraceChecks PRIVATE .)
    target_link_libraries(DrawTraceChecks PRIVATE Vulkan::Headers)
    add_test(NAME DrawTrace COMMAND DrawTraceChecks)

    add_executable(AccelerationStructureChecks Tests/AccelerationStructureChecks.cpp)
    target_link_libraries(AccelerationStructureChecks PRIVATE SandboxDevice)
    add_test(NAME AccelerationStructure COMMAND AccelerationStructureChecks)
    set_tests_properties(AccelerationStructure PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" SKIP_RETURN_CODE 77 TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(RayTracingEncoderChecks Tests/RayTracingEncoderChecks.cpp)
    target_link_libraries(RayTracingEncoderChecks PRIVATE SandboxDevice)
    add_test(NAME RayTracingEncoder COMMAND RayTracingEncoderChecks)

    add_executable(ProfilingEncoderChecks Tests/ProfilingEncoderChecks.cpp)
    target_link_libraries(ProfilingEncoderChecks PRIVATE SandboxBuildConfig)
    add_test(NAME ProfilingEncoder COMMAND ProfilingEncoderChecks)

    add_executable(CommandEncoderChecks Tests/CommandEncoderChecks.cpp)
    target_link_libraries(CommandEncoderChecks PRIVATE SandboxBuildConfig)
    add_test(NAME CommandEncoder COMMAND CommandEncoderChecks)

    add_executable(PassBindingsChecks Tests/PassBindingsChecks.cpp)
    target_link_libraries(PassBindingsChecks PRIVATE SandboxDevice)
    add_test(NAME PassBindings COMMAND PassBindingsChecks)

    add_executable(MaterialChecks Tests/MaterialChecks.cpp)
    target_link_libraries(MaterialChecks PRIVATE SandboxDevice)
    add_dependencies(MaterialChecks OriginalShaders)
    add_test(NAME Materials COMMAND MaterialChecks)

    add_executable(ShaderReflectionChecks Tests/ShaderReflectionChecks.cpp)
    target_link_libraries(ShaderReflectionChecks PRIVATE SandboxDevice)
    add_dependencies(ShaderReflectionChecks LegacyShaders TutorialShaders DebugDrawShaders OriginalShaders)
    add_test(NAME ShaderReflection COMMAND ShaderReflectionChecks)

    add_executable(PipelineLibraryChecks Tests/PipelineLibraryChecks.cpp)
    target_link_libraries(PipelineLibraryChecks PRIVATE SandboxDevice)
    add_dependencies(PipelineLibraryChecks LegacyShaders)
    add_test(NAME PipelineLibrary COMMAND PipelineLibraryChecks)
    set_tests_properties(PipelineLibrary PROPERTIES RUN_SERIAL TRUE TIMEOUT 45
        ENVIRONMENT "EUGENIX_VK_PIPELINE_CACHE=memory;VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

    add_executable(PipelineCatalogChecks Tests/PipelineCatalogChecks.cpp)
    target_compile_features(PipelineCatalogChecks PRIVATE cxx_std_23)
    target_include_directories(PipelineCatalogChecks PRIVATE .)
    target_link_libraries(PipelineCatalogChecks PRIVATE Vulkan::Headers)
    add_test(NAME PipelineCatalog COMMAND PipelineCatalogChecks)

    add_executable(MemoryTrackerChecks Tests/MemoryTrackerChecks.cpp)
    target_compile_features(MemoryTrackerChecks PRIVATE cxx_std_23)
    target_include_directories(MemoryTrackerChecks PRIVATE .)
    target_link_libraries(MemoryTrackerChecks PRIVATE Vulkan::Headers)
    add_test(NAME MemoryTracker COMMAND MemoryTrackerChecks)

    add_executable(GpuFrameHistoryChecks Tests/GpuFrameHistoryChecks.cpp)
    target_compile_features(GpuFrameHistoryChecks PRIVATE cxx_std_23)
    add_test(NAME GpuFrameHistory COMMAND GpuFrameHistoryChecks)

    add_executable(PropellerWashChecks Tests/PropellerWashChecks.cpp)
    target_compile_features(PropellerWashChecks PRIVATE cxx_std_23)
    target_include_directories(PropellerWashChecks PRIVATE ${deps}/glm)
    add_test(NAME PropellerWash COMMAND PropellerWashChecks)

    add_executable(BoatRouteChecks Tests/BoatRouteChecks.cpp)
    target_compile_features(BoatRouteChecks PRIVATE cxx_std_23)
    target_include_directories(BoatRouteChecks PRIVATE ${deps}/glm)
    add_test(NAME BoatRoute COMMAND BoatRouteChecks)

    add_executable(HullCollisionChecks Tests/HullCollisionChecks.cpp)
    target_compile_features(HullCollisionChecks PRIVATE cxx_std_23)
    target_include_directories(HullCollisionChecks PRIVATE ${deps}/glm)
    add_test(NAME HullCollision COMMAND HullCollisionChecks)

    add_executable(CameraTrackChecks Tests/CameraTrackChecks.cpp)
    target_compile_features(CameraTrackChecks PRIVATE cxx_std_23)
    target_include_directories(CameraTrackChecks PRIVATE . .. ${deps}/glm)
    target_link_libraries(CameraTrackChecks PRIVATE Vulkan::Vulkan)
    add_test(NAME CameraTrack COMMAND CameraTrackChecks)

    add_executable(GeometryChecks ../Engine/Geometry/Tests/PrimitivesChecks.cpp)
    target_compile_features(GeometryChecks PRIVATE cxx_std_23)
    target_include_directories(GeometryChecks PRIVATE .. ${deps}/glm)
    add_test(NAME GeometryPrimitives COMMAND GeometryChecks)

    add_executable(MeshOptimizerChecks ../Engine/Geometry/Tests/MeshOptimizerChecks.cpp)
    target_compile_features(MeshOptimizerChecks PRIVATE cxx_std_23)
    target_include_directories(MeshOptimizerChecks PRIVATE .. ${deps}/glm)
    target_link_libraries(MeshOptimizerChecks PRIVATE meshoptimizer)
    add_test(NAME MeshOptimizerGeometry COMMAND MeshOptimizerChecks)

    add_executable(BistroTextureChecks Tests/GfxBenchmark/TextureCompressionChecks.cpp)
    target_compile_features(BistroTextureChecks PRIVATE cxx_std_23)
    target_include_directories(BistroTextureChecks PRIVATE .)
    target_link_libraries(BistroTextureChecks PRIVATE Vulkan::Headers)
    add_test(NAME BistroTextureCodec COMMAND BistroTextureChecks)

    add_executable(BistroPackingChecks Tests/GfxBenchmark/PackingChecks.cpp)
    target_compile_features(BistroPackingChecks PRIVATE cxx_std_23)
    target_link_libraries(BistroPackingChecks PRIVATE meshoptimizer)
    target_include_directories(BistroPackingChecks PRIVATE ${deps}/glm)
    add_test(NAME BistroPackingCodec COMMAND BistroPackingChecks)

    add_executable(BistroMeshletChecks Tests/GfxBenchmark/MeshletChecks.cpp)
    target_compile_features(BistroMeshletChecks PRIVATE cxx_std_23)
    target_include_directories(BistroMeshletChecks PRIVATE .. ${deps}/glm)
    target_link_libraries(BistroMeshletChecks PRIVATE assimp::assimp meshoptimizer)
    add_test(NAME BistroMeshletBuilder COMMAND BistroMeshletChecks)

    add_executable(BistroIndexFilterChecks Tests/GfxBenchmark/IndexFilterChecks.cpp)
    target_compile_features(BistroIndexFilterChecks PRIVATE cxx_std_23)
    target_include_directories(BistroIndexFilterChecks PRIVATE .. ${deps}/glm)
    target_link_libraries(BistroIndexFilterChecks PRIVATE assimp::assimp meshoptimizer)
    add_test(NAME BistroIndexFilter COMMAND BistroIndexFilterChecks)

    add_executable(DebugDrawChecks Tests/DebugDrawChecks.cpp)
    target_compile_features(DebugDrawChecks PRIVATE cxx_std_23)
    target_compile_definitions(DebugDrawChecks PRIVATE GLM_FORCE_DEPTH_ZERO_TO_ONE)
    target_include_directories(DebugDrawChecks PRIVATE . .. ${deps}/glm)
    add_test(NAME DebugDrawGeometry COMMAND DebugDrawChecks)

    foreach(frames IN ITEMS 1 2)
        add_test(NAME DebugDraw${frames} COMMAND VulkanSandbox 80 --frames-in-flight ${frames} --frames 8)
        set_tests_properties(DebugDraw${frames} PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 45 RUN_SERIAL TRUE)
    endforeach()

    # The external Bistro export is optional and is never copied into the source tree.
    if(EXISTS "$ENV{EUGENIX_BISTRO}/bistro.gltf" OR EXISTS "${assetRoot}/Niagara/Bistro/bistro.gltf"
       OR EXISTS "${assetRoot}/../../../Repo/Bin/x64/Niagara/Bistro/bistro.gltf")
        if(Python3_Interpreter_FOUND)
            add_test(NAME BistroLodPixelBudget COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/LodPixelBudgetChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            add_test(NAME BistroLodSphere COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/LodPixelBudgetChecks.py" "$<TARGET_FILE:VulkanSandbox>" sphere)
            add_test(NAME BistroFrustumSphere COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/LodPixelBudgetChecks.py" "$<TARGET_FILE:VulkanSandbox>" frustum)
            set_tests_properties(BistroLodPixelBudget BistroLodSphere BistroFrustumSphere PROPERTIES
                TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

            add_test(NAME BistroHiZSphere COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/HiZBoundsChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            add_test(NAME BistroFrustumSymmetric COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/HiZBoundsChecks.py" "$<TARGET_FILE:VulkanSandbox>" --symmetric)
            set_tests_properties(BistroHiZSphere BistroFrustumSymmetric PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

            add_test(NAME BistroCullingProfiler COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/CullingProfilerChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(BistroCullingProfiler PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

            add_test(NAME BistroShadowProfiler COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ShadowProfilerChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(BistroShadowProfiler PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

            add_test(NAME BistroRayBuild COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/RayBuildChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(BistroRayBuild PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

            add_test(NAME BistroShadowAlpha COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ShadowAlphaChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(BistroShadowAlpha PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

            if(WIN32)
                add_test(NAME BistroOcclusionScope COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/OcclusionScopeChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                add_test(NAME BistroOcclusionScopeIndexed COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/OcclusionScopeChecks.py" "$<TARGET_FILE:VulkanSandbox>"
                    --submission meshlets --pyramid mips)
                set_tests_properties(BistroOcclusionScope BistroOcclusionScopeIndexed PROPERTIES
                    TIMEOUT 360 RUN_SERIAL TRUE ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

                add_test(NAME BistroNeuralSSR COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/NeuralSSRChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                add_test(NAME BistroStochasticSSR COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/NeuralSSRChecks.py" "$<TARGET_FILE:VulkanSandbox>" --stochastic)
                set_tests_properties(BistroNeuralSSR BistroStochasticSSR PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

                add_test(NAME BistroBarriers COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/BarrierChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroBarriers PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroAliasing COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/AliasingChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroAliasing PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroRenderGraph COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/GraphChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroRenderGraph PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroComputeGraph COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ComputeGraphChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroComputeGraph PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroBufferGraph COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/BufferGraphChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroBufferGraph PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroSubresources COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/SubresourceChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroSubresources PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroTransientBuffers COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/TransientBufferChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroTransientBuffers PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroBufferBudget COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/BufferBudgetChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroBufferBudget PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroGraphMemory COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/GraphMemoryChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroGraphMemory PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroUnifiedGraph COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/UnifiedGraphChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroUnifiedGraph PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroImageLayouts COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ImageLayoutChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroImageLayouts PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroPassDecomposition COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/PassDecompositionChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroPassDecomposition PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroCameraPasses COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/CameraPassChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroCameraPasses PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroPassCulling COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/PassCullingChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroPassCulling PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroImageAliasing COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ImageAliasingChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroImageAliasing PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroImageHeap COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ImageHeapChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroImageHeap PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroMultiAliasing COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/MultiAliasingChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroMultiAliasing PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroImageOptimization COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ImageOptimizationChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroImageOptimization PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroTransientAllocation COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/TransientAllocationChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroTransientAllocation PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroPipelineCache COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/PipelineCacheChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroPipelineCache PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroImageCache COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ImageCacheChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroImageCache PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroImageBudget COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ImageBudgetChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroImageBudget PROPERTIES TIMEOUT 390 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

                add_test(NAME BistroLighting COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/LightingChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroLighting PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1")

                get_filename_component(sdkBin "${Vulkan_GLSLC_EXECUTABLE}" DIRECTORY)
                if(EXISTS "${sdkBin}/VkLayer_screenshot.json")
                    add_test(NAME BistroMotion COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/MotionChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroContacts COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ContactChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroVolumetrics COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/VolumetricChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroPhysicalSky COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/PhysicalSkyChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroBloom COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/BloomChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroDRS COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/DRSChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    set_tests_properties(BistroDRS PROPERTIES SKIP_RETURN_CODE 77)
                    add_test(NAME BistroParallaxShadows COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ParallaxShadowChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroParallax COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ParallaxChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroTextureFiltering COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/TextureFilteringChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroSpecularAA COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/SpecularAAChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroTemporalStability COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/TemporalStabilityChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroTSR COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/TSRChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroShadowCache COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ShadowCacheChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroWind COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/WindChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroDroplets COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/DropletChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroGodRays COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/GodRaysChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroClouds COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/CloudChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroRain COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/RainChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroNightLighting COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/NightLightingChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroLocalShadows COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/LocalShadowChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroCSM COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/CSMChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroPCSS COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/PCSSChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroSSGI COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/SSGIChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroMotionBlur COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/MotionBlurChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroDepthOfField COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/DepthOfFieldChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroGrading COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/GradingChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    set_tests_properties(BistroMotion BistroContacts BistroVolumetrics BistroPhysicalSky BistroBloom
                        BistroGrading BistroDepthOfField BistroMotionBlur BistroSSGI BistroPCSS BistroCSM BistroLocalShadows BistroNightLighting BistroRain BistroClouds BistroGodRays BistroDroplets BistroWind BistroShadowCache BistroTSR BistroDRS
                        BistroTemporalStability BistroSpecularAA BistroTextureFiltering BistroParallax BistroParallaxShadows
                        PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
                        ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")
                endif()

                add_test(NAME BistroExposure COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ExposureChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroExposure PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

                add_test(NAME BistroPerformanceTours COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/PerformanceTuning.py" "$<TARGET_FILE:VulkanSandbox>"
                    --cases direct:forward performance --warmup 1 --runs 2)
                set_tests_properties(BistroPerformanceTours PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

                add_test(NAME BistroMeshletHistory COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/MeshletHistoryChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                add_test(NAME BistroMeshletHistoryIndexed COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/MeshletHistoryChecks.py" "$<TARGET_FILE:VulkanSandbox>"
                    --submission meshlets --pyramid mips --scope meshlet)
                set_tests_properties(BistroMeshletHistory BistroMeshletHistoryIndexed PROPERTIES
                    TIMEOUT 240 RUN_SERIAL TRUE ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

                add_test(NAME BistroMeshletView COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/MeshletViewChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroMeshletView PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

                add_test(NAME BistroVisibility COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/VisibilityChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroVisibility PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)

                add_test(NAME BistroCamera COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/CameraChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                set_tests_properties(BistroCamera PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE
                    ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1")

                find_program(BISTRO_SPIRV_CROSS spirv-cross HINTS "$ENV{VULKAN_SDK}/Bin")
                find_program(BISTRO_SPIRV_VAL spirv-val HINTS "$ENV{VULKAN_SDK}/Bin")
                if(BISTRO_SPIRV_CROSS AND BISTRO_SPIRV_VAL)
                    add_test(NAME BistroShaderReload COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ShaderReloadChecks.py" "$<TARGET_FILE:VulkanSandbox>")
                    add_test(NAME BistroSpecialization COMMAND Python3::Interpreter
                        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/ShaderReloadChecks.py" "$<TARGET_FILE:VulkanSandbox>" --groups)
                    set_tests_properties(BistroShaderReload BistroSpecialization PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE
                        ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" SKIP_RETURN_CODE 77)
                endif()
            endif()

            add_test(NAME BistroGeometryCache COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GfxBenchmark/GeometryCacheChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(BistroGeometryCache PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1")
        endif()

        add_test(NAME BistroDescriptorHeaps COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroDescriptorHeapsDirect COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        add_test(NAME BistroDescriptorHeapsUncached COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroDescriptorHeapsFallback COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set(heap_env "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_DESCRIPTOR_HEAP=on;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_PACKING=full")
        set(heap_result "Bistro descriptor heaps on.*600 frames.*Bistro descriptor heap peak [|] [1-9][0-9]* / [0-9]+ rows")
        set(heap_cached "Bistro persistent descriptor cache on.*600 frames.*Bistro heap cache [|] [1-9][0-9]* binds [|] [1-9][0-9]* resource hits [|] [1-9][0-9]* UBO hits")
        set_tests_properties(BistroDescriptorHeaps PROPERTIES
            ENVIRONMENT "${heap_env};EUGENIX_BISTRO_HEAP_CACHE=on;EUGENIX_BISTRO_HEAP_MEMORY=local;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_CLAS=on;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "${heap_cached}.*Bistro submission meshshader.*Bistro shading compute.*Bistro shadows checkerboard"
            SKIP_REGULAR_EXPRESSION "persistent descriptor cache unavailable;descriptor heaps unavailable;Bistro (GPU indirect|meshshader|ray queries) unavailable")
        set_tests_properties(BistroDescriptorHeapsDirect PROPERTIES
            ENVIRONMENT "${heap_env};EUGENIX_BISTRO_HEAP_CACHE=on;EUGENIX_BISTRO_HEAP_MEMORY=host;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_SHADING=forward;EUGENIX_BISTRO_SHADOWS=pcf;EUGENIX_BISTRO_RAY_QUERY=off;EUGENIX_BISTRO_MESH_SHADER=off"
            PASS_REGULAR_EXPRESSION "${heap_cached}.*Bistro submission direct.*Bistro shading forward.*Bistro shadows pcf"
            SKIP_REGULAR_EXPRESSION "persistent descriptor cache unavailable;descriptor heaps unavailable")
        set_tests_properties(BistroDescriptorHeapsUncached PROPERTIES
            ENVIRONMENT "${heap_env};EUGENIX_BISTRO_HEAP_CACHE=off;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADOWS=pcf"
            PASS_REGULAR_EXPRESSION "${heap_result}.*Bistro heap cache [|] [1-9][0-9]* binds [|] 0 resource hits [|] 0 UBO hits [|] [1-9][0-9]* write calls"
            SKIP_REGULAR_EXPRESSION "descriptor heaps unavailable")
        set_tests_properties(BistroDescriptorHeapsFallback PROPERTIES
            ENVIRONMENT "${heap_env};EUGENIX_BISTRO_DESCRIPTOR_HEAP_EXTENSION=off;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_SHADOWS=pcf"
            PASS_REGULAR_EXPRESSION "Bistro descriptor sets [|] descriptor heaps unavailable.*600 frames.*Bistro submission direct")
        set_tests_properties(BistroDescriptorHeaps BistroDescriptorHeapsDirect BistroDescriptorHeapsUncached
            BistroDescriptorHeapsFallback PROPERTIES FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;[[]Error[]]" TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroPerformanceProfile COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroPerformanceProfile PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_PROFILE=performance"
            PASS_REGULAR_EXPRESSION "Bistro startup profile performance.*Bistro packing full [|] 16 bytes/vertex.*Bistro textures full.*Bistro camera LOD budget [|] 1 px.*Bistro submission bindless [|] 1[.]0 camera calls.*Bistro shading deferred.*Bistro shadows pcss"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|bindless) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroPerformanceOverrides COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set_tests_properties(BistroPerformanceOverrides PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_PROFILE=performance;EUGENIX_BISTRO_DESCRIPTOR_HEAP=off;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_SHADING=forward;EUGENIX_BISTRO_PACKING=vertices"
            PASS_REGULAR_EXPRESSION "Bistro startup profile performance.*Bistro descriptor sets.*Bistro packing vertices.*Bistro textures full.*Bistro submission direct.*Bistro shading forward"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroBenchmark COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set_tests_properties(BistroBenchmark PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_SUBMISSION=mdi"
            PASS_REGULAR_EXPRESSION "Bistro [0-9]+x[0-9]+ [|] 600 frames.*Bistro culling [|] Primitives on [|].*scene triangles [|] [1-9][0-9]*[.][0-9]+% rejected.*Bistro LOD auto [|].*[|] [1-9][0-9]*[.][0-9]+% saved.*Bistro submission (mdi|direct) [|] [1-9][0-9]*[.][0-9]+ camera calls"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroCompact COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroCompact PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_SUBMISSION=compact"
            PASS_REGULAR_EXPRESSION "Bistro LOD auto [|].*[|] [1-9][0-9]*[.][0-9]+% saved.*Bistro submission compact [|] [1-9][0-9]*[.][0-9]+ camera calls [|] [1-9][0-9]*[.][0-9]+ indirect commands"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|compact) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroBindless COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroBindless PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_SUBMISSION=bindless"
            PASS_REGULAR_EXPRESSION "Bistro texture table [|] [1-9][0-9]* / 512 maps.*Bistro submission bindless [|] 1[.]0 camera calls [|] [1-9][0-9]*[.][0-9]+ indirect commands"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|bindless) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroHiZ COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroHiZ PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_SUBMISSION=hiz;EUGENIX_BISTRO_PYRAMID=mips"
            PASS_REGULAR_EXPRESSION "Bistro Hi-Z on [|] [1-9][0-9]*[.][0-9]+ hidden [|] [1-9][0-9]* triangles skipped [|] [1-9][0-9]* depth triangles.*Bistro submission hiz [|] 1[.]0 camera calls"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|hiz) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroTemporal COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroTemporal PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_SUBMISSION=temporal;EUGENIX_BISTRO_PYRAMID=mips"
            PASS_REGULAR_EXPRESSION "Bistro temporal on [|] [1-9][0-9]* early [|] [1-9][0-9]* late [|] [1-9][0-9]*[.][0-9]+ hidden.*Bistro submission temporal [|] 2[.]0 camera calls"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|temporal) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroSpd COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroSpd PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_SUBMISSION=temporal;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "Bistro temporal on [|] [1-9][0-9]* early [|] [1-9][0-9]* late [|] [1-9][0-9]*[.][0-9]+ hidden.*Bistro pyramid spd [|] dispatches 1.*Bistro submission temporal [|] 2[.]0 camera calls"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|temporal|spd) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroHiZMipCoarse COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        add_test(NAME BistroHiZMipAdaptive COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        add_test(NAME BistroHiZMipAdaptiveSpd COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroHiZHybrid COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set(hiz_mip_env "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto")
        set_tests_properties(BistroHiZMipCoarse PROPERTIES
            ENVIRONMENT "${hiz_mip_env};EUGENIX_BISTRO_SUBMISSION=hiz;EUGENIX_BISTRO_PYRAMID=mips;EUGENIX_BISTRO_HIZ_MIP=coarse"
            PASS_REGULAR_EXPRESSION "Bistro Hi-Z on .* [1-9][0-9]* triangles skipped.*Bistro pyramid mips.*Bistro Hi-Z mip coarse.*Bistro submission hiz")
        set_tests_properties(BistroHiZMipAdaptive PROPERTIES
            ENVIRONMENT "${hiz_mip_env};EUGENIX_BISTRO_SUBMISSION=hiz;EUGENIX_BISTRO_PYRAMID=mips;EUGENIX_BISTRO_HIZ_MIP=adaptive"
            PASS_REGULAR_EXPRESSION "Bistro Hi-Z on .* [1-9][0-9]* triangles skipped.*Bistro pyramid mips.*Bistro Hi-Z mip adaptive.*Bistro submission hiz")
        set_tests_properties(BistroHiZMipAdaptiveSpd PROPERTIES
            ENVIRONMENT "${hiz_mip_env};EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_PYRAMID=spd;EUGENIX_BISTRO_HIZ_MIP=adaptive"
            PASS_REGULAR_EXPRESSION "Bistro temporal on .* [1-9][0-9]* triangles skipped.*Bistro pyramid spd [|] dispatches 1.*Bistro Hi-Z mip adaptive.*Bistro submission meshshader"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader|spd) unavailable")
        set_tests_properties(BistroHiZHybrid PROPERTIES
            ENVIRONMENT "${hiz_mip_env};EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_PYRAMID=spd;EUGENIX_BISTRO_HIZ_MIP=adaptive;EUGENIX_BISTRO_HIZ_BOUNDS=hybrid"
            PASS_REGULAR_EXPRESSION "Bistro temporal on .* [1-9][0-9]* triangles skipped.*Bistro pyramid spd .*Bistro Hi-Z mip adaptive.*Bistro Hi-Z bounds [|] hybrid.*Bistro submission meshshader"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader|spd) unavailable")
        set_tests_properties(BistroHiZMipCoarse BistroHiZMipAdaptive PROPERTIES
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|hiz) unavailable")
        set_tests_properties(BistroHiZMipCoarse BistroHiZMipAdaptive BistroHiZMipAdaptiveSpd BistroHiZHybrid PROPERTIES
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroMeshlets COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroMeshlets PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_SUBMISSION=meshlets;EUGENIX_BISTRO_PYRAMID=mips"
            PASS_REGULAR_EXPRESSION "Bistro meshlet culling on .* [1-9][0-9]* outside [|] [1-9][0-9]* rendered triangles.*Bistro temporal on [|] [1-9][0-9]* early [|] [1-9][0-9]* late [|] [1-9][0-9]*[.][0-9]+ hidden.*Bistro submission meshlets [|] 2[.]0 camera calls"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshlets) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroMeshShader COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroMeshShader PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_CULLING=primitive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_PYRAMID=mips"
            PASS_REGULAR_EXPRESSION "Bistro meshlet culling on .* [1-9][0-9]* outside [|] [1-9][0-9]* rendered triangles.*Bistro temporal on [|] [1-9][0-9]* early [|] [1-9][0-9]* late [|] [1-9][0-9]*[.][0-9]+ hidden.*Bistro submission meshshader [|] 2[.]0 camera calls [|] 2[.]0 indirect commands"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroMeshQueries COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        add_test(NAME BistroTaskQueries COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set(mesh_query_base "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_MESH_QUERIES=on;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_PYRAMID=spd")
        set(mesh_query_env "${mesh_query_base};EUGENIX_BISTRO_PACKING=full")
        set(mesh_query_result "Bistro mesh queries on [|] 600 samples [|] [1-9][0-9]* generated [|] [1-9][0-9]* early [|] [1-9][0-9]* late")
        set_tests_properties(BistroMeshQueries PROPERTIES
            ENVIRONMENT "${mesh_query_env};EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_TASK_SHADER=off;EUGENIX_BISTRO_TRIANGLES=off"
            PASS_REGULAR_EXPRESSION "${mesh_query_result} [|] 0 frames differ from visibility.*Bistro submission meshshader"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader|mesh queries) unavailable")
        set_tests_properties(BistroTaskQueries PROPERTIES
            ENVIRONMENT "${mesh_query_env};EUGENIX_BISTRO_SUBMISSION=taskshader;EUGENIX_BISTRO_CONES=single;EUGENIX_BISTRO_TRIANGLES=stats"
            PASS_REGULAR_EXPRESSION "${mesh_query_result}.*Bistro primitives .*[|] 0 mismatched frames.*Bistro submission taskshader"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|taskshader|mesh queries|triangle counters) unavailable")
        set_tests_properties(BistroMeshQueries BistroTaskQueries PROPERTIES
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro mesh query read failed"
            TIMEOUT 180 RUN_SERIAL TRUE)

        function(add_bistro_fetch_test name packing storage submission expected)
            set(env "${mesh_query_base};EUGENIX_BISTRO_SUBMISSION=${submission};EUGENIX_BISTRO_PACKING=${packing}")
            list(APPEND env "EUGENIX_BISTRO_MESHLET_FETCH=native" "EUGENIX_BISTRO_NARROW_STORAGE=${storage}")
            set(skip "Bistro (GPU indirect|meshshader|mesh queries) unavailable")
            set(check "Bistro meshlet fetch ${expected}.*${mesh_query_result} [|] 0 frames differ from visibility")
            if(expected STREQUAL "native")
                list(APPEND skip "Bistro native meshlet fetch unavailable")
            endif()
            if(submission STREQUAL "taskshader")
                list(APPEND env "EUGENIX_BISTRO_TASK_PAYLOAD=packed" "EUGENIX_BISTRO_TRIANGLES=stats"
                                "EUGENIX_BISTRO_CONES=single" "EUGENIX_BISTRO_MESHLET_ORDER=level1")
                list(APPEND skip "Bistro (taskshader|triangle counters) unavailable")
                string(APPEND check ".*Bistro primitives .*[|] 0 mismatched frames")
            else()
                list(APPEND env "EUGENIX_BISTRO_TASK_SHADER=off" "EUGENIX_BISTRO_TRIANGLES=off"
                                "EUGENIX_BISTRO_MESHLET_TRIANGLES=96")
            endif()
            add_test(NAME ${name} COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
            set_tests_properties(${name} PROPERTIES
                ENVIRONMENT "${env}"
                PASS_REGULAR_EXPRESSION "${check}.*Bistro submission ${submission}"
                SKIP_REGULAR_EXPRESSION "${skip}"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro mesh query read failed"
                TIMEOUT 180 RUN_SERIAL TRUE)
        endfunction()
        add_bistro_fetch_test(BistroNativeMeshFetch meshlets on meshshader native)
        add_bistro_fetch_test(BistroNativeTaskFetch full on taskshader native)
        add_bistro_fetch_test(BistroFetchNoStorage full off meshshader words)
        add_bistro_fetch_test(BistroFetchUnpacked vertices on meshshader words)

        add_test(NAME BistroMeshletOrder COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroMeshletOrder PROPERTIES
            ENVIRONMENT "${mesh_query_env};EUGENIX_BISTRO_MESHLET_ORDER=level1;EUGENIX_BISTRO_SUBMISSION=taskshader;EUGENIX_BISTRO_CONES=single;EUGENIX_BISTRO_TRIANGLES=stats"
            PASS_REGULAR_EXPRESSION "Bistro meshlet order level1 [|] [1-9][0-9]* meshlets [|] [1-9][0-9]* words.*${mesh_query_result}.*Bistro primitives .*[|] 0 mismatched frames.*Bistro submission taskshader"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|taskshader|mesh queries|triangle counters) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro mesh query read failed"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroMeshShaderFallback COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set_tests_properties(BistroMeshShaderFallback PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_MESH_SHADER=off;EUGENIX_BISTRO_MESH_QUERIES=on;EUGENIX_BISTRO_MESHLET_ORDER=level1"
            PASS_REGULAR_EXPRESSION "Bistro mesh queries unavailable.*Bistro meshshader unavailable, using meshlets.*Bistro meshlet order unavailable.*Bistro submission meshlets [|] 2[.]0 camera calls"
            SKIP_REGULAR_EXPRESSION "Bistro GPU indirect unavailable;Bistro meshshader unavailable, using (temporal|bindless|compact|mdi)"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro mesh shader [|]"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroTaskShader COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroTaskShader PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=taskshader;EUGENIX_BISTRO_CONES=single;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "Bistro cones single [|] [1-9][0-9]*[.][0-9]+ rejected [|] [1-9][0-9]* triangles skipped [|] [1-9][0-9]*[.][0-9]+ emitted.*Bistro submission taskshader [|] 2[.]0 camera calls [|] 2[.]0 indirect commands"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|taskshader) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroTaskShaderFallback COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set_tests_properties(BistroTaskShaderFallback PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=taskshader;EUGENIX_BISTRO_TASK_SHADER=off"
            PASS_REGULAR_EXPRESSION "Bistro taskshader unavailable, using meshshader.*Bistro submission meshshader [|] 2[.]0 camera calls"
            SKIP_REGULAR_EXPRESSION "Bistro GPU indirect unavailable;Bistro taskshader unavailable, using (meshlets|temporal|bindless|compact|mdi)"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro task shader [|]"
            TIMEOUT 180 RUN_SERIAL TRUE)

        function(add_bistro_shadow_tests name mode)
            set(env "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_OMM=off;EUGENIX_BISTRO_SHADOWS=${mode}")
            set(expected "Bistro shadows ${mode}")
            if(NOT mode STREQUAL "ray")
                string(APPEND expected ".*Bistro denoise [|] 0[.]50 deg radius [|] 16 samples max [|] 5x5")
            endif()
            if(mode STREQUAL "checkerboard")
                string(APPEND expected ".*Bistro checkerboard [|] [1-9][0-9]*x[1-9][0-9]* groups/pass [|] alternating parity [|] 1 fill")
            endif()

            add_test(NAME ${name} COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
            set_tests_properties(${name} PROPERTIES
                ENVIRONMENT "${env};EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
                PASS_REGULAR_EXPRESSION "Bistro ray scene.*600 frames.*Bistro shading compute .*${expected}")

            add_test(NAME ${name}Direct COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
            set_tests_properties(${name}Direct PROPERTIES
                ENVIRONMENT "${env};EUGENIX_BISTRO_SHADING=deferred;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_TEXTURES=rgba;EUGENIX_BISTRO_MESH_SHADER=off"
                PASS_REGULAR_EXPRESSION "Bistro ray scene.*600 frames.*Bistro submission direct.*Bistro shading deferred .*${expected}")
            set_tests_properties(${name} ${name}Direct PROPERTIES
                SKIP_REGULAR_EXPRESSION "Bistro ray queries unavailable"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME ${name}Fallback COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
            set_tests_properties(${name}Fallback PROPERTIES
                ENVIRONMENT "${env};EUGENIX_BISTRO_RAY_QUERY=off;EUGENIX_BISTRO_SHADING=deferred"
                PASS_REGULAR_EXPRESSION "Bistro ray queries unavailable.*600 frames.*Bistro shading deferred .*Bistro shadows pcf [|] AS 0.00 MiB [|] mask 0.00 MiB"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro ray scene;Bistro denoise;Bistro checkerboard")
            set_tests_properties(${name} ${name}Direct ${name}Fallback PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
        endfunction()

        add_bistro_shadow_tests(BistroRayShadows ray)
        add_bistro_shadow_tests(BistroSoftShadows soft)
        add_bistro_shadow_tests(BistroCheckerboardShadows checkerboard)

        add_test(NAME BistroOpacityMicromap COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroOpacityMicromapDirect COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        add_test(NAME BistroOpacityMicromapFallback COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set(omm_env "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_OMM=on")
        set(omm_bake "Bistro OMM bake [|] [1-9][0-9]* opaque [|] [0-9]+ transparent [|] [1-9][0-9]* unknown")
        set_tests_properties(BistroOpacityMicromap PROPERTIES
            ENVIRONMENT "${omm_env};EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "${omm_bake}.*600 frames.*Bistro shading compute .*Bistro shadows checkerboard.*Bistro OMM on")
        set_tests_properties(BistroOpacityMicromapDirect PROPERTIES
            ENVIRONMENT "${omm_env};EUGENIX_BISTRO_SHADOWS=ray;EUGENIX_BISTRO_SHADING=deferred;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_TEXTURES=rgba"
            PASS_REGULAR_EXPRESSION "${omm_bake}.*600 frames.*Bistro submission direct.*Bistro shadows ray.*Bistro OMM on")
        set_tests_properties(BistroOpacityMicromap BistroOpacityMicromapDirect PROPERTIES
            SKIP_REGULAR_EXPRESSION "Bistro ray queries unavailable;Bistro OMM unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro OMM initialization failed")
        set_tests_properties(BistroOpacityMicromapFallback PROPERTIES
            ENVIRONMENT "${omm_env};EUGENIX_BISTRO_OMM_EXTENSION=off;EUGENIX_BISTRO_SHADOWS=ray;EUGENIX_BISTRO_SHADING=deferred"
            PASS_REGULAR_EXPRESSION "Bistro OMM unavailable.*600 frames.*Bistro shadows ray.*Bistro OMM off"
            SKIP_REGULAR_EXPRESSION "Bistro ray queries unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro OMM bake")
        set_tests_properties(BistroOpacityMicromap BistroOpacityMicromapDirect BistroOpacityMicromapFallback
            PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroBlasCompaction COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroBlasCompactionDirect COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        add_test(NAME BistroBlasCompactionOmm COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroBlasCompactionFallback COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set(blas_env "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_BLAS_COMPACTION=on;EUGENIX_BISTRO_TEXTURES=full")
        set(blas_compute "${blas_env};EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd")
        set(blas_result "Bistro BLAS compacted .* saved [0-9.]+ MiB.*600 frames")
        set_tests_properties(BistroBlasCompaction PROPERTIES
            ENVIRONMENT "${blas_compute};EUGENIX_BISTRO_OMM=off"
            PASS_REGULAR_EXPRESSION "${blas_result}.*Bistro shadows checkerboard.*Bistro OMM off.*Bistro BLAS compaction on")
        set_tests_properties(BistroBlasCompactionOmm PROPERTIES
            ENVIRONMENT "${blas_compute};EUGENIX_BISTRO_OMM=on"
            PASS_REGULAR_EXPRESSION "Bistro OMM bake.*${blas_result}.*Bistro shadows checkerboard.*Bistro OMM on.*Bistro BLAS compaction on")
        set_tests_properties(BistroBlasCompactionDirect PROPERTIES
            ENVIRONMENT "${blas_env};EUGENIX_BISTRO_OMM=off;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_SHADING=deferred;EUGENIX_BISTRO_SHADOWS=ray;EUGENIX_BISTRO_PACKING=off"
            PASS_REGULAR_EXPRESSION "${blas_result}.*Bistro submission direct.*Bistro shadows ray.*Bistro BLAS compaction on")
        set_tests_properties(BistroBlasCompaction BistroBlasCompactionDirect BistroBlasCompactionOmm PROPERTIES
            SKIP_REGULAR_EXPRESSION "Bistro ray queries unavailable;Bistro OMM unavailable;Bistro BLAS compaction skipped [|] no (size|allocation) reduction"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro OMM initialization failed")
        set_tests_properties(BistroBlasCompactionFallback PROPERTIES
            ENVIRONMENT "${blas_env};EUGENIX_BISTRO_OMM=off;EUGENIX_BISTRO_RAY_QUERY=off;EUGENIX_BISTRO_SHADOWS=ray;EUGENIX_BISTRO_SHADING=deferred"
            PASS_REGULAR_EXPRESSION "Bistro ray queries unavailable.*600 frames.*Bistro shadows pcf .*Bistro BLAS compaction off"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro BLAS compacted;Bistro ray scene")
        set_tests_properties(BistroBlasCompaction BistroBlasCompactionDirect BistroBlasCompactionOmm
            BistroBlasCompactionFallback PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroClas COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroClasRaw COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        add_test(NAME BistroClasFallback COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set(clas_env "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_OMM=off;EUGENIX_BISTRO_BLAS_COMPACTION=off")
        set(clas_built "Bistro CLAS built [|] [1-9][0-9]* clusters [|] payload [1-9][0-9.]* MiB")
        set_tests_properties(BistroClas PROPERTIES
            ENVIRONMENT "${clas_env};EUGENIX_BISTRO_CLAS=on;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "${clas_built}.*Bistro CLAS moved .* saved [0-9.]+ MiB.*600 frames.*Bistro shadows checkerboard.*Bistro CLAS on"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed;Bistro CLAS move skipped")
        set_tests_properties(BistroClasRaw PROPERTIES
            ENVIRONMENT "${clas_env};EUGENIX_BISTRO_CLAS=raw;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_SHADING=deferred;EUGENIX_BISTRO_SHADOWS=ray;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_MESH_SHADER=off"
            PASS_REGULAR_EXPRESSION "${clas_built}.*600 frames.*Bistro submission direct.*Bistro shadows ray.*Bistro CLAS on"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed;Bistro CLAS moved")
        set_tests_properties(BistroClas BistroClasRaw PROPERTIES
            SKIP_REGULAR_EXPRESSION "Bistro CLAS unavailable;Bistro ray queries unavailable")
        set_tests_properties(BistroClasFallback PROPERTIES
            ENVIRONMENT "${clas_env};EUGENIX_BISTRO_CLAS=on;EUGENIX_BISTRO_CLAS_EXTENSION=off;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=ray"
            PASS_REGULAR_EXPRESSION "Bistro CLAS unavailable.*Bistro ray scene.*600 frames.*Bistro shadows ray.*Bistro CLAS off"
            SKIP_REGULAR_EXPRESSION "Bistro ray queries unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS built")
        set_tests_properties(BistroClas BistroClasRaw BistroClasFallback PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroFilteredClas COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroFilteredOmm COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set(filter_env "EUGENIX_BISTRO_INDEX_FILTER=position;EUGENIX_BISTRO_RT_LOD=auto;EUGENIX_BISTRO_RT_LOD_ERROR=0.01")
        set(filter_result "Bistro index filter position .* [1-9][0-9]* duplicates")
        set_tests_properties(BistroFilteredClas PROPERTIES
            ENVIRONMENT "${clas_env};${filter_env};EUGENIX_BISTRO_CLAS=on;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "${filter_result}.*${clas_built}.*Bistro CLAS moved .*600 frames.*Bistro shadows checkerboard.*Bistro CLAS on"
            SKIP_REGULAR_EXPRESSION "Bistro CLAS unavailable;Bistro ray queries unavailable")
        set_tests_properties(BistroFilteredOmm PROPERTIES
            ENVIRONMENT "${blas_env};${filter_env};EUGENIX_BISTRO_CLAS=off;EUGENIX_BISTRO_OMM=on;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_SHADING=deferred;EUGENIX_BISTRO_SHADOWS=ray"
            PASS_REGULAR_EXPRESSION "${filter_result}.*Bistro OMM bake.*${blas_result}.*Bistro shadows ray.*Bistro OMM on.*Bistro BLAS compaction on"
            SKIP_REGULAR_EXPRESSION "Bistro ray queries unavailable;Bistro OMM unavailable;Bistro BLAS compaction skipped [|] no (size|allocation) reduction")
        set_tests_properties(BistroFilteredClas BistroFilteredOmm PROPERTIES
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed;Bistro OMM initialization failed"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroRayLodClas COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroRayLodOmm COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroRayLodDirect COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set(ray_lod_env "EUGENIX_BISTRO_RT_LOD=auto;EUGENIX_BISTRO_RT_LOD_ERROR=0.01")
        set(ray_lod_result "Bistro RT LOD auto [|] error 0[.]01 [|] [1-9][0-9]* / [1-9][0-9]* / [1-9][0-9]* primitives .* [1-9][0-9.]*% saved")
        set_tests_properties(BistroRayLodClas PROPERTIES
            ENVIRONMENT "${clas_env};${ray_lod_env};EUGENIX_BISTRO_CLAS=on;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "${ray_lod_result}.*${clas_built}.*Bistro CLAS moved .*600 frames.*Bistro shadows checkerboard.*Bistro CLAS on"
            SKIP_REGULAR_EXPRESSION "Bistro CLAS unavailable;Bistro ray queries unavailable")
        set_tests_properties(BistroRayLodOmm PROPERTIES
            ENVIRONMENT "${blas_compute};${ray_lod_env};EUGENIX_BISTRO_CLAS=off;EUGENIX_BISTRO_OMM=on"
            PASS_REGULAR_EXPRESSION "${ray_lod_result}.*Bistro OMM bake.*${blas_result}.*Bistro shadows checkerboard.*Bistro OMM on.*Bistro BLAS compaction on"
            SKIP_REGULAR_EXPRESSION "Bistro ray queries unavailable;Bistro OMM unavailable;Bistro BLAS compaction skipped [|] no (size|allocation) reduction")
        set_tests_properties(BistroRayLodDirect PROPERTIES
            ENVIRONMENT "${clas_env};${ray_lod_env};EUGENIX_BISTRO_CLAS_EXTENSION=off;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_SHADING=deferred;EUGENIX_BISTRO_SHADOWS=ray;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_LOD=off"
            PASS_REGULAR_EXPRESSION "${ray_lod_result}.*Bistro ray scene.*600 frames.*Bistro submission direct.*Bistro shadows ray"
            SKIP_REGULAR_EXPRESSION "Bistro ray queries unavailable")
        set_tests_properties(BistroRayLodClas BistroRayLodOmm BistroRayLodDirect PROPERTIES
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed;Bistro OMM initialization failed"
            TIMEOUT 180 RUN_SERIAL TRUE)

        foreach(builder IN ITEMS Spatial Raster Hybrid)
            string(TOLOWER "${builder}" build_mode)
            add_test(NAME Bistro${builder}Indexed COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
            add_test(NAME Bistro${builder}Clas COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
            set(builder_result "Bistro meshlet build ${build_mode} [|] [1-9][0-9]* LOD0 clusters [|] [1-9][0-9.]* triangles/cluster")
            set(builder_mesh_result "${builder_result}.*Bistro LOD0 vertex references [|] [1-9][0-9]* local")
            if(builder STREQUAL "Hybrid")
                set(hybrid_result ".*Bistro hybrid meshlets [|] [1-9][0-9]* spatial [|] [1-9][0-9]* raster")
                string(APPEND builder_result "${hybrid_result}")
                string(APPEND builder_mesh_result "${hybrid_result} [|] spatial LOD 0/1/2 [1-9][0-9]* / [1-9][0-9]* / [1-9][0-9]*")
            endif()
            set_tests_properties(Bistro${builder}Indexed PROPERTIES
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_MESHLET_BUILD=${build_mode};EUGENIX_BISTRO_MESH_SHADER=off;EUGENIX_BISTRO_SUBMISSION=meshlets;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_TEXTURES=full"
                PASS_REGULAR_EXPRESSION "${builder_result}.*600 frames.*Bistro meshlet culling on .*Bistro temporal on .*Bistro submission meshlets"
                SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshlets) unavailable")
            set_tests_properties(Bistro${builder}Clas PROPERTIES
                ENVIRONMENT "${mesh_query_env};${ray_lod_env};EUGENIX_BISTRO_MESHLET_BUILD=${build_mode};EUGENIX_BISTRO_MESHLET_ORDER=level1;EUGENIX_BISTRO_CLAS=on;EUGENIX_BISTRO_OMM=off;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_TRIANGLES=off"
                PASS_REGULAR_EXPRESSION "${ray_lod_result}.*${builder_mesh_result}.*Bistro meshlet order level1.*${clas_built}.*600 frames.*${mesh_query_result} [|] 0 frames differ from visibility.*Bistro submission meshshader.*Bistro CLAS on"
                SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader|mesh queries|CLAS|ray queries) unavailable")
            set_tests_properties(Bistro${builder}Indexed Bistro${builder}Clas PROPERTIES
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed;Bistro mesh query read failed"
                TIMEOUT 180 RUN_SERIAL TRUE)
        endforeach()

        set(group_env "${mesh_query_env};${ray_lod_env};EUGENIX_BISTRO_MESHLET_BUILD=hybrid;EUGENIX_BISTRO_MESHLET_TRIANGLES=96;EUGENIX_BISTRO_MESHLET_ORDER=level1")
        set(group_size_check "Bistro meshlet size [|] 64 vertices / 96 triangles")
        set(group_checks "Bistro meshlet order level1.*${mesh_query_result} [|] 0 frames differ from visibility")
        set(group_errors "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro mesh query read failed")
        set(group_skip "Bistro (GPU indirect|meshshader|mesh queries|mesh group size 64) unavailable")
        add_test(NAME BistroGroupsM64 COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroGroupsM64 PROPERTIES
            ENVIRONMENT "${group_env};EUGENIX_BISTRO_MESH_GROUP_SIZE=64;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_TASK_SHADER=off;EUGENIX_BISTRO_TRIANGLES=off"
            PASS_REGULAR_EXPRESSION "${group_size_check}.*Bistro mesh shader [|] VK_EXT_mesh_shader [|] 64 lanes.*${group_checks}.*Bistro submission meshshader"
            SKIP_REGULAR_EXPRESSION "${group_skip}"
            FAIL_REGULAR_EXPRESSION "${group_errors}"
            TIMEOUT 180 RUN_SERIAL TRUE)

        function(add_bistro_task_groups name mesh_size task_size compaction cones format bounds payload)
            set(env "${group_env};EUGENIX_BISTRO_SUBMISSION=taskshader;EUGENIX_BISTRO_TRIANGLES=stats")
            list(APPEND env "EUGENIX_BISTRO_MESH_GROUP_SIZE=${mesh_size}" "EUGENIX_BISTRO_TASK_GROUP_SIZE=${task_size}"
                            "EUGENIX_BISTRO_TASK_COMPACTION=${compaction}" "EUGENIX_BISTRO_CONES=${cones}")
            list(APPEND env "EUGENIX_BISTRO_CONE_FORMAT=${format}" "EUGENIX_BISTRO_CONE_BOUNDS=${bounds}")
            list(APPEND env "EUGENIX_BISTRO_TASK_PAYLOAD=${payload}")
            if(payload STREQUAL "packed")
                math(EXPR payload_bytes "4 * ${task_size}")
            else()
                math(EXPR payload_bytes "8 * ${task_size}")
            endif()
            set(payload_check "Bistro task payload ${payload} [|] ${payload_bytes} bytes/group [|] ${task_size} lanes")
            set(bytes 28)
            set(saved "0")
            if(format STREQUAL "snorm8")
                set(bytes 16)
                set(saved "[1-9][0-9]*")
            endif()
            if(bounds STREQUAL "sphere")
                math(EXPR bytes "${bytes} + 4")
            endif()
            set(prefix "Bistro cone format ${format} [|] ${bytes} bytes/cone [|] ${saved} bytes saved [|] bounds ${bounds}")
            set(lanes "${prefix}.*Bistro task shader [|] ${task_size} lanes.*Bistro mesh shader [|] VK_EXT_mesh_shader [|] ${mesh_size} lanes")
            if(cones STREQUAL "single")
                set(compact "Bistro task compaction ${compaction}.*Bistro cones single [|] [1-9][0-9]*[.][0-9]+ rejected")
            else()
                set(compact "Bistro task compaction direct.*Bistro cones ${cones} [|] 0[.]0 rejected [|] 0 triangles skipped")
            endif()
            add_test(NAME ${name} COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
            set_tests_properties(${name} PROPERTIES
                ENVIRONMENT "${env}"
                PASS_REGULAR_EXPRESSION "${group_size_check}.*${lanes}.*Bistro meshlet order level1.*${payload_check}.*${compact}.*${mesh_query_result} [|] 0 frames differ from visibility.*Bistro primitives .*[|] 0 mismatched frames.*Bistro submission taskshader"
                SKIP_REGULAR_EXPRESSION "${group_skip};Bistro (taskshader|triangle counters|task group size 64) unavailable"
                FAIL_REGULAR_EXPRESSION "${group_errors}"
                TIMEOUT 180 RUN_SERIAL TRUE)
        endfunction()
        add_bistro_task_groups(BistroMeshlet96 32 32 mask single float apex wide)
        add_bistro_task_groups(BistroConeSnorm8 32 64 mask single snorm8 apex wide)
        add_bistro_task_groups(BistroConeSnorm8Atomic 32 32 atomic single snorm8 apex wide)
        add_bistro_task_groups(BistroConeSphere 32 32 mask single float sphere wide)
        add_bistro_task_groups(BistroConeSphereSnorm8 32 64 mask single snorm8 sphere wide)
        add_bistro_task_groups(BistroConeSphereAtomic 32 32 atomic single snorm8 sphere wide)
        add_bistro_task_groups(BistroGroupsM32T64 32 64 mask single float apex wide)
        add_bistro_task_groups(BistroGroupsM64T32 64 32 mask single float apex wide)
        add_bistro_task_groups(BistroGroupsM64T64 64 64 mask single float apex wide)
        add_bistro_task_groups(BistroTaskAtomic32 32 32 atomic single float apex wide)
        add_bistro_task_groups(BistroTaskAtomic64 32 64 atomic single float apex wide)
        add_bistro_task_groups(BistroTaskDirect32 32 32 mask off float apex wide)
        add_bistro_task_groups(BistroTaskDirect64 64 64 atomic reference float apex wide)
        add_bistro_task_groups(BistroPayloadMask 32 64 mask single float apex packed)
        add_bistro_task_groups(BistroPayloadAtomic 64 32 atomic single snorm8 sphere packed)
        add_bistro_task_groups(BistroPayloadDirect 32 32 mask reference float apex packed)

        add_test(NAME BistroRemapExact COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroRemapPacked COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set(remap_env "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_LOD=auto")
        set_tests_properties(BistroRemapExact PROPERTIES
            ENVIRONMENT "${remap_env};EUGENIX_BISTRO_VERTEX_REMAP=exact;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_MESHOPT=off;EUGENIX_BISTRO_INDEX_FILTER=off;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_SHADOWS=pcf"
            PASS_REGULAR_EXPRESSION "Bistro vertex remap exact [|] .*Bistro meshopt off .*600 frames.*Bistro submission direct")
        set_tests_properties(BistroRemapPacked PROPERTIES
            ENVIRONMENT "${remap_env};${filter_env};EUGENIX_BISTRO_VERTEX_REMAP=packed;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_MESHOPT=full;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_CLAS=on"
            PASS_REGULAR_EXPRESSION "Bistro index filter position .*Bistro vertex remap packed [|] .*Bistro meshopt full .*600 frames.*Bistro submission meshshader.*Bistro shadows checkerboard.*Bistro CLAS on"
            SKIP_REGULAR_EXPRESSION "Bistro (CLAS|ray queries|GPU indirect|meshshader|compute lighting) unavailable")
        set_tests_properties(BistroRemapExact BistroRemapPacked PROPERTIES
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroClampedLod COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroClampedLodRay COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set(clamped_result "Bistro LOD error clamped [|] LOD1 / LOD2 [|] [1-9][0-9]* / [1-9][0-9]* primitives")
        set_tests_properties(BistroClampedLod PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_LOD_ERROR_MODE=clamped;EUGENIX_BISTRO_SHADOWS=pcf"
            PASS_REGULAR_EXPRESSION "${clamped_result}.*600 frames.*Bistro LOD auto .*Bistro submission direct")
        set_tests_properties(BistroClampedLodRay PROPERTIES
            ENVIRONMENT "${clas_env};${filter_env};EUGENIX_BISTRO_LOD_ERROR_MODE=clamped;EUGENIX_BISTRO_CLAS=on;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "${ray_lod_result}.*${clamped_result}.*Bistro index filter position.*${clas_built}.*600 frames.*Bistro LOD auto .*Bistro shadows checkerboard.*Bistro CLAS on"
            SKIP_REGULAR_EXPRESSION "Bistro CLAS unavailable;Bistro ray queries unavailable")
        set_tests_properties(BistroClampedLod BistroClampedLodRay PROPERTIES
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroProgressiveLod COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroProgressiveLodRay COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set(progressive_env "EUGENIX_BISTRO_LOD_GENERATION=progressive;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_TEXTURES=full")
        set(progressive_result "Bistro LOD generation progressive [|] LOD0 [1-9][0-9]* triangles")
        set_tests_properties(BistroProgressiveLod PROPERTIES
            ENVIRONMENT "${progressive_env};VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_LOD_ERROR_MODE=standard;EUGENIX_BISTRO_SHADOWS=pcf;EUGENIX_BISTRO_MESHOPT=off;EUGENIX_BISTRO_VERTEX_REMAP=off"
            PASS_REGULAR_EXPRESSION "${progressive_result}.*Bistro LOD error standard [|] LOD1 / LOD2 [|] [1-9][0-9]* / [1-9][0-9]* primitives.*600 frames.*Bistro LOD auto .*Bistro submission direct")
        set(progressive_ray_env "${clas_env};${filter_env};${progressive_env};EUGENIX_BISTRO_LOD_ERROR_MODE=clamped;EUGENIX_BISTRO_CLAS=on;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_SHADOWS=checkerboard;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_VERTEX_REMAP=packed;EUGENIX_BISTRO_MESHLET_BUILD=hybrid;EUGENIX_BISTRO_MESHLET_TRIANGLES=96;EUGENIX_BISTRO_PYRAMID=spd")
        set_tests_properties(BistroProgressiveLodRay PROPERTIES
            ENVIRONMENT "${progressive_ray_env};EUGENIX_BISTRO_LOD_WEIGHTS=default"
            PASS_REGULAR_EXPRESSION "${ray_lod_result}.*${progressive_result}.*${clamped_result}.*Bistro vertex remap packed.*${clas_built}.*600 frames.*Bistro LOD auto .*Bistro submission meshshader.*Bistro shadows checkerboard.*Bistro CLAS on"
            SKIP_REGULAR_EXPRESSION "Bistro (CLAS|ray queries|GPU indirect|meshshader|compute lighting) unavailable")
        set_tests_properties(BistroProgressiveLod BistroProgressiveLodRay PROPERTIES
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroLodWeightsNiagara COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        add_test(NAME BistroLodWeightsNoUv COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroLodWeightsNiagara PROPERTIES
            ENVIRONMENT "${progressive_ray_env};EUGENIX_BISTRO_LOD_WEIGHTS=niagara"
            PASS_REGULAR_EXPRESSION "${ray_lod_result}.*${progressive_result}.*Bistro LOD weights niagara [|] normal 1[.]0 [|] UV 0[.]0.*${clamped_result}.*${clas_built}.*600 frames.*Bistro submission meshshader.*Bistro CLAS on"
            SKIP_REGULAR_EXPRESSION "Bistro (CLAS|ray queries|GPU indirect|meshshader|compute lighting) unavailable")
        set_tests_properties(BistroLodWeightsNoUv PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_LOD_GENERATION=independent;EUGENIX_BISTRO_LOD_WEIGHTS=no_uv;EUGENIX_BISTRO_LOD_ERROR_MODE=standard;EUGENIX_BISTRO_SHADOWS=pcf;EUGENIX_BISTRO_PACKING=off;EUGENIX_BISTRO_VERTEX_REMAP=off"
            PASS_REGULAR_EXPRESSION "Bistro LOD generation independent .*Bistro LOD weights no_uv [|] normal 0[.]1 [|] UV 0[.]0.*Bistro LOD error standard .*600 frames.*Bistro LOD auto .*Bistro submission direct")
        set_tests_properties(BistroLodWeightsNiagara BistroLodWeightsNoUv PROPERTIES
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-;Bistro CLAS initialization failed"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroComputeLighting COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set_tests_properties(BistroComputeLighting PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_MESH_SHADER=off;EUGENIX_BISTRO_SHADING=compute;EUGENIX_BISTRO_TEXTURES=rgba;EUGENIX_BISTRO_PACKING=off"
            PASS_REGULAR_EXPRESSION "600 frames.*Bistro submission direct.*Bistro shading compute [|] 12 bytes/pixel.*Bistro compute lighting [|] 8x8 local [|] [1-9][0-9]*x[1-9][0-9]* groups [|] 1 dispatch"
            SKIP_REGULAR_EXPRESSION "Bistro compute lighting unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroComputeLighting16 COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroComputeLighting16 PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SHADING=compute16;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_PYRAMID=spd;EUGENIX_BISTRO_LOD=auto"
            PASS_REGULAR_EXPRESSION "600 frames.*Bistro temporal on.*Bistro submission meshshader.*Bistro shading compute16 [|] 12 bytes/pixel.*Bistro compute lighting [|] 16x16 local [|] [1-9][0-9]*x[1-9][0-9]* groups [|] 1 dispatch"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader|compute lighting) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroDeferredDirect COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set_tests_properties(BistroDeferredDirect PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_MESH_SHADER=off;EUGENIX_BISTRO_SHADING=deferred;EUGENIX_BISTRO_TEXTURES=rgba;EUGENIX_BISTRO_PACKING=off"
            PASS_REGULAR_EXPRESSION "600 frames.*Bistro submission direct.*Bistro shading deferred [|] 12 bytes/pixel [|] [1-9][0-9]*[.][0-9]+ MiB"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroDeferredMesh COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroDeferredMesh PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SHADING=deferred;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_PYRAMID=spd;EUGENIX_BISTRO_LOD=auto"
            PASS_REGULAR_EXPRESSION "600 frames.*Bistro temporal on.*Bistro submission meshshader.*Bistro shading deferred [|] 12 bytes/pixel"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroTriangleCulling COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroTriangleCulling PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=taskshader;EUGENIX_BISTRO_CONES=single;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_TRIANGLES=stats;EUGENIX_BISTRO_PYRAMID=spd;EUGENIX_BISTRO_LOD=auto"
            PASS_REGULAR_EXPRESSION "Bistro triangle culling stats.*[1-9][0-9]* kept [|] [1-9][0-9]* outside [|] [1-9][0-9]* subpixel [|] [1-9][0-9]* back-facing [|] 0 mismatched frames.*Bistro submission taskshader"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|taskshader|triangle counters) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroTriangleMesh COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set_tests_properties(BistroTriangleMesh PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_TRIANGLES=on;EUGENIX_BISTRO_TASK_SHADER=off;EUGENIX_BISTRO_LOD=off"
            PASS_REGULAR_EXPRESSION "Bistro triangle culling on.*Bistro submission meshshader"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroTextureFallback COMMAND VulkanSandbox 81 --frames 4)
        set_tests_properties(BistroTextureFallback PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_DDS=${CMAKE_CURRENT_BINARY_DIR}/missing-dds;EUGENIX_BISTRO_SUBMISSION=direct"
            PASS_REGULAR_EXPRESSION "Bistro textures full [|] 0 BC7 sRGB [|] 0 BC7 linear [|] 0 BC5 [|] [1-9][0-9]* RGBA [|] [1-9][0-9]* fallback"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        if(IS_DIRECTORY "${assetRoot}/../../Build/BistroTextures/BC7_UNORM_SRGB" OR DEFINED ENV{EUGENIX_BISTRO_DDS})
            add_test(NAME BistroCompressedTextures COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
            set_tests_properties(BistroCompressedTextures PROPERTIES
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_TEXTURES=full;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
                PASS_REGULAR_EXPRESSION "Bistro textures full [|] [1-9][0-9]* BC7 sRGB [|] [1-9][0-9]* BC7 linear [|] [1-9][0-9]* BC5 [|] 0 RGBA [|] 0 fallback.*600 frames"
                SKIP_REGULAR_EXPRESSION "Bistro BC support incomplete"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
                TIMEOUT 180 RUN_SERIAL TRUE)
        endif()

        add_test(NAME BistroPackedMesh COMMAND VulkanSandbox 81 --frames-in-flight 2 --frames 664)
        set_tests_properties(BistroPackedMesh PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=meshshader;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_LOD=auto;EUGENIX_BISTRO_PYRAMID=spd"
            PASS_REGULAR_EXPRESSION "Bistro packing full [|] 16 bytes/vertex.*Bistro meshlet packing on [|] [1-9][0-9]* / .*Bistro submission meshshader [|] 2[.]0 camera calls"
            SKIP_REGULAR_EXPRESSION "Bistro (GPU indirect|meshshader) unavailable"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME BistroPackedIndexed COMMAND VulkanSandbox 81 --frames-in-flight 1 --frames 664)
        set_tests_properties(BistroPackedIndexed PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1;EUGENIX_BISTRO_SUBMISSION=direct;EUGENIX_BISTRO_PACKING=full;EUGENIX_BISTRO_MESH_SHADER=off"
            PASS_REGULAR_EXPRESSION "Bistro packing full [|] 16 bytes/vertex.*Bistro meshlet packing unavailable.*Bistro submission direct"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 180 RUN_SERIAL TRUE)
    endif()

    # Exercise slot reuse in both the legacy path and a tutorial with persistent GPU state.
    foreach(id IN ITEMS 5 66)
        add_test(NAME SingleFrame${id} COMMAND VulkanSandbox ${id} --frames-in-flight 1 --frames 6)
        set_tests_properties(SingleFrame${id} PROPERTIES
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
            FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-"
            TIMEOUT 45 RUN_SERIAL TRUE)
    endforeach()

    if(WIN32)
        find_package(Python3 QUIET COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_test(NAME LifetimePanel COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/LifetimePanelChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(LifetimePanel PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME SyncInspector COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/SyncInspectorChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(SyncInspector PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME RenderGraphPanel COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/RenderGraphPanelChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(RenderGraphPanel PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME ResourceHistoryPanel COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/ResourceHistoryPanelChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(ResourceHistoryPanel PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME BufferViewer COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/BufferViewerChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(BufferViewer PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME DrawInspector COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/DrawInspectorChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(DrawInspector PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME PipelineInspector COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/PipelineInspectorChecks.py" "$<TARGET_FILE:VulkanSandbox>" "${shaderRoot}")
            set_tests_properties(PipelineInspector PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME MemoryInspector COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/MemoryInspectorChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(MemoryInspector PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GameShadows COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GameShadowChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(GameShadows PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfScene COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(GltfScene PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfTSR COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --tsr)
            set_tests_properties(GltfTSR PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfDRS COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --drs)
            set_tests_properties(GltfDRS PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfStability COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --stability)
            set_tests_properties(GltfStability PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfSpecularAA COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --specular)
            set_tests_properties(GltfSpecularAA PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfFiltering COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --filtering)
            set_tests_properties(GltfFiltering PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfParallax COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --parallax)
            set_tests_properties(GltfParallax PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfLocalLights COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --local-lights)
            set_tests_properties(GltfLocalLights PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfLocalShadows COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --local-shadows)
            set_tests_properties(GltfLocalShadows PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfLocalVolume COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --local-volume)
            set_tests_properties(GltfLocalVolume PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfNight COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --night)
            set_tests_properties(GltfNight PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfSSGI COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --ssgi)
            set_tests_properties(GltfSSGI PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfTerrain COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --terrain)
            set_tests_properties(GltfTerrain PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfTerrainMaps COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --terrain-maps)
            set_tests_properties(GltfTerrainMaps PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfGrove COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --grove)
            set_tests_properties(GltfGrove PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfTerrainStream COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --terrain-stream)
            set_tests_properties(GltfTerrainStream PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfTerrainHorizon COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --terrain-horizon)
            set_tests_properties(GltfTerrainHorizon PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfForest COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --forest)
            set_tests_properties(GltfForest PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBiomes COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --biomes)
            set_tests_properties(GltfBiomes PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWater COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water)
            set_tests_properties(GltfWater PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterOptics COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-optics)
            set_tests_properties(GltfWaterOptics PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfPlanarWater COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --planar-water)
            set_tests_properties(GltfPlanarWater PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfAdaptiveReflections COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --adaptive-reflections)
            set_tests_properties(GltfAdaptiveReflections PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfReflectionReprojection COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --reflection-reprojection)
            set_tests_properties(GltfReflectionReprojection PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterLighting COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-lighting)
            set_tests_properties(GltfWaterLighting PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfUnderwater COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --underwater)
            set_tests_properties(GltfUnderwater PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfUnderwaterCaptures COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --underwater-captures)
            set_tests_properties(GltfUnderwaterCaptures PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterPacing COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-pacing)
            set_tests_properties(GltfWaterPacing PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterResolution COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-resolution)
            set_tests_properties(GltfWaterResolution PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterParticles COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-particles)
            set_tests_properties(GltfWaterParticles PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterShafts COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-shafts)
            set_tests_properties(GltfWaterShafts PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterline COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --waterline)
            set_tests_properties(GltfWaterline PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterExit COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-exit)
            set_tests_properties(GltfWaterExit PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterImpacts COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-impacts)
            set_tests_properties(GltfWaterImpacts PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatWakes COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-wakes)
            set_tests_properties(GltfBoatWakes PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBuoyancy COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --buoyancy)
            set_tests_properties(GltfBuoyancy PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWaterCurrent COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --water-current)
            set_tests_properties(GltfWaterCurrent PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatSteering COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-steering)
            set_tests_properties(GltfBoatSteering PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatCollisions COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-collisions)
            set_tests_properties(GltfBoatCollisions PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatCamera COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-camera)
            set_tests_properties(GltfBoatCamera PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfEngineEffects COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --engine-effects)
            set_tests_properties(GltfEngineEffects PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatHud COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-hud)
            set_tests_properties(GltfBoatHud PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatRadar COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-radar)
            set_tests_properties(GltfBoatRadar PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatRoute COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-route)
            set_tests_properties(GltfBoatRoute PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatAutopilot COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-autopilot)
            set_tests_properties(GltfBoatAutopilot PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatAvoidance COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-avoidance)
            set_tests_properties(GltfBoatAvoidance PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatPathfinding COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-pathfinding)
            set_tests_properties(GltfBoatPathfinding PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatHybrid COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-hybrid)
            set_tests_properties(GltfBoatHybrid PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatDocking COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-docking)
            set_tests_properties(GltfBoatDocking PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatTraffic COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-traffic)
            set_tests_properties(GltfBoatTraffic PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatColregs COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-colregs)
            set_tests_properties(GltfBoatColregs PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatChannel COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-channel)
            set_tests_properties(GltfBoatChannel PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatNetwork COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-network)
            set_tests_properties(GltfBoatNetwork PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatReservations COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-reservations)
            set_tests_properties(GltfBoatReservations PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatScheduling COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-scheduling)
            set_tests_properties(GltfBoatScheduling PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatTurns COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-turns)
            set_tests_properties(GltfBoatTurns PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatTurnRadius COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-radius)
            set_tests_properties(GltfBoatTurnRadius PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatDebug COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-debug)
            set_tests_properties(GltfBoatDebug PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatPursuit COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-pursuit)
            set_tests_properties(GltfBoatPursuit PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatPredictive COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-predictive)
            set_tests_properties(GltfBoatPredictive PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatWave COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-wave)
            set_tests_properties(GltfBoatWave PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatCurrentGuard COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-current-guard)
            set_tests_properties(GltfBoatCurrentGuard PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatRecovery COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-recovery)
            set_tests_properties(GltfBoatRecovery PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatLookahead COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-lookahead)
            set_tests_properties(GltfBoatLookahead PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfBoatAdaptive COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --boat-adaptive)
            set_tests_properties(GltfBoatAdaptive PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfImpostors COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --impostors)
            set_tests_properties(GltfImpostors PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfGrass COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --grass)
            set_tests_properties(GltfGrass PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfFoliage COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --foliage)
            set_tests_properties(GltfFoliage PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfWind COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --wind)
            set_tests_properties(GltfWind PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfDroplets COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --droplets)
            set_tests_properties(GltfDroplets PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME GltfRain COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/GltfSceneChecks.py" "$<TARGET_FILE:VulkanSandbox>" --rain)
            set_tests_properties(GltfRain PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME PassInspector COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/PassInspectorChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(PassInspector PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME ResourceInspector COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/ResourceInspectorChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(ResourceInspector PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME SampleShaderReload COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/ShaderReloadChecks.py" "$<TARGET_FILE:VulkanSandbox>" "${shaderRoot}")
            set_tests_properties(SampleShaderReload PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE
                SKIP_RETURN_CODE 77 ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME RegressionCapture COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Benchmark/RegressionCaptureChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(RegressionCapture PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                SKIP_RETURN_CODE 77 ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME RenderDocChecks COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/RenderDocChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(RenderDocChecks PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                SKIP_RETURN_CODE 77 ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME VisualRegression COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Benchmark/VisualChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(VisualRegression PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME BenchmarkSuite COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Benchmark/Checks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(BenchmarkSuite PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME CameraPlayback COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/CameraPlaybackChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(CameraPlayback PROPERTIES TIMEOUT 100 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")

            add_test(NAME SampleCapture COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/CaptureChecks.py" "$<TARGET_FILE:VulkanSandbox>")
            set_tests_properties(SampleCapture PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
                ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")
        endif()
        get_filename_component(sdkBin "${Vulkan_GLSLC_EXECUTABLE}" DIRECTORY)
        if(Python3_Interpreter_FOUND AND EXISTS "${sdkBin}/VkLayer_screenshot.json")
            add_test(NAME SampleBrowserResize COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/Tests/LegacyWindowTest.py" "$<TARGET_FILE:VulkanSandbox>" --browser)
            set_tests_properties(SampleBrowserResize PROPERTIES TIMEOUT 45 RUN_SERIAL TRUE
                FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")
            foreach(id IN ITEMS 1 2 3 4 5 37 80)
                if(id EQUAL 37 OR id EQUAL 80)
                    set(windowTest TutorialWindow)
                else()
                    set(windowTest LegacyWindow)
                endif()
                add_test(NAME ${windowTest}${id} COMMAND Python3::Interpreter
                    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/LegacyWindowTest.py" "$<TARGET_FILE:VulkanSandbox>" ${id})
                set_tests_properties(${windowTest}${id} PROPERTIES TIMEOUT 45 RUN_SERIAL TRUE
                    FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-")
            endforeach()
        endif()
    endif()

    add_executable(GpuCapabilityChecks Tests/Browser/GpuCapabilityChecks.cpp)
    target_compile_features(GpuCapabilityChecks PRIVATE cxx_std_23)
    target_include_directories(GpuCapabilityChecks PRIVATE .)
    target_link_libraries(GpuCapabilityChecks PRIVATE Vulkan::Headers)
    add_test(NAME GpuCapabilities COMMAND GpuCapabilityChecks)
    add_test(NAME GpuInspector COMMAND VulkanSandbox --gpu --frames 8)
    set_tests_properties(GpuInspector PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(SampleCatalogChecks Tests/Browser/CatalogChecks.cpp)
    target_compile_features(SampleCatalogChecks PRIVATE cxx_std_23)
    add_test(NAME SampleCatalog COMMAND SampleCatalogChecks)
    add_test(NAME SampleBrowser COMMAND VulkanSandbox --browser --frames 8)
    set_tests_properties(SampleBrowser PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "ERROR VALIDATION;SYNC-HAZARD;VUID-" TIMEOUT 45 RUN_SERIAL TRUE)

    add_test(NAME RuntimeInitFailure COMMAND "${CMAKE_COMMAND}"
        "-DAPP=$<TARGET_FILE:VulkanSandbox>" -P "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Runtime/InitFailure.cmake")
    set_tests_properties(RuntimeInitFailure PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        TIMEOUT 75 RUN_SERIAL TRUE)

    add_test(NAME TestRunnerMenu COMMAND "${CMAKE_COMMAND}"
        "-DAPP=$<TARGET_FILE:VulkanSandbox>" -P "${CMAKE_CURRENT_SOURCE_DIR}/Tests/TestRunnerMenu.cmake")
    set_tests_properties(TestRunnerMenu PROPERTIES ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        TIMEOUT 60 RUN_SERIAL TRUE)
endif()
