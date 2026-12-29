set(TARGET_NAME vsgEngine)

set(RESOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources")

# Local builds: clang-tidy via CMAKE_CXX_CLANG_TIDY (incremental = only
# recompiled TUs). Skipped on GitHub Actions — CI runs tidy/lizard on the
# git-diff file set instead (see .github/workflows/build&test.yml).
# Does not apply to thirdparty/ (configured before this directory).
if(NOT DEFINED ENV{GITHUB_ACTIONS})
    find_program(AEROVISTA_CLANG_TIDY NAMES clang-tidy clang-tidy.exe)
    if(AEROVISTA_CLANG_TIDY)
        set(CMAKE_CXX_CLANG_TIDY "${AEROVISTA_CLANG_TIDY}")
        message(STATUS "Engine clang-tidy: ${AEROVISTA_CLANG_TIDY}")
    else()
        message(STATUS "Engine clang-tidy: not found (build continues without tidy)")
    endif()
else()
    message(STATUS "Engine clang-tidy: skipped on GITHUB_ACTIONS (diff gates in CI)")
endif()

add_library(vsgEngineLib STATIC
    source/engine.cpp
    source/function/entity/Entity.cpp
    source/function/driver/CameraDriver.cpp
    source/function/handler/FrameStatsHandler.cpp
    source/function/handler/CameraDebugHandler.cpp
    source/function/handler/PacketProbeHandler.cpp
    source/function/ui/CameraDebugUi.cpp
    source/function/scene/ShaderCube.cpp
    source/function/scene/GroundGrid.cpp
    source/function/scene/CoordinateAxes.cpp
    source/function/scene/InstanceAttach.cpp
    source/function/scene/LodAttach.cpp
    source/function/plants/PlantGroup.cpp
    source/function/plants/PlantConfig.cpp
    source/function/plants/PlantSystemAttach.cpp
    source/function/plants/ImpostorAttach.cpp
)

target_include_directories(vsgEngineLib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/source)

target_compile_definitions(vsgEngineLib PUBLIC "RESOURCE_DIR=\"${RESOURCE_DIR}\"")

target_link_libraries(vsgEngineLib
    PUBLIC
        vsg::vsg
        vsgXchange::vsgXchange
        vsgImGui::vsgImGui
        aerovistaSync
        AeroVistaConfig
)

add_executable(${TARGET_NAME}
    source/main.cpp
)

target_link_libraries(${TARGET_NAME}
    PRIVATE
        vsgEngineLib
)

if(vsgXchange_FOUND)
    add_subdirectory(Tests)
else()
    message(STATUS "Skipping Tests: vsgXchange not found (PNG I/O required)")
endif()
