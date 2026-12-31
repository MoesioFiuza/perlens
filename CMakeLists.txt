cmake_minimum_required(VERSION 3.21)

project(PerfLens VERSION 0.7.5 LANGUAGES C CXX)

# i18n: fonte pt_BR via qsTr (I18n.qml) e QObject::tr (C++).
# Extração futura: lupdate src -ts src/ui/i18n/perflens_en.ts
# QTranslator carrega perflens_<locale> em :/qt/qml/PerfLens/i18n ou <bindir>/translations.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTORCC OFF)

include(cmake/Qt6DevelHint.cmake)

set(LUA54_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua-5.4.7")
add_library(lua54 STATIC
    "${LUA54_DIR}/lapi.c"
    "${LUA54_DIR}/lcode.c"
    "${LUA54_DIR}/lctype.c"
    "${LUA54_DIR}/ldebug.c"
    "${LUA54_DIR}/ldo.c"
    "${LUA54_DIR}/ldump.c"
    "${LUA54_DIR}/lfunc.c"
    "${LUA54_DIR}/lgc.c"
    "${LUA54_DIR}/llex.c"
    "${LUA54_DIR}/lmem.c"
    "${LUA54_DIR}/lobject.c"
    "${LUA54_DIR}/lopcodes.c"
    "${LUA54_DIR}/lparser.c"
    "${LUA54_DIR}/lstate.c"
    "${LUA54_DIR}/lstring.c"
    "${LUA54_DIR}/ltable.c"
    "${LUA54_DIR}/ltm.c"
    "${LUA54_DIR}/lundump.c"
    "${LUA54_DIR}/lvm.c"
    "${LUA54_DIR}/lzio.c"
    "${LUA54_DIR}/lauxlib.c"
    "${LUA54_DIR}/lbaselib.c"
    "${LUA54_DIR}/lmathlib.c"
    "${LUA54_DIR}/lstrlib.c"
    "${LUA54_DIR}/ltablib.c"
)
target_include_directories(lua54 PUBLIC "${LUA54_DIR}")
target_compile_definitions(lua54 PRIVATE LUA_USE_POSIX)
set_target_properties(lua54 PROPERTIES C_STANDARD 99)

add_library(perflens_core STATIC
    src/platform/linux/SystemIdentity.cpp
    src/platform/linux/ReadFile.cpp
    src/platform/linux/PciIds.cpp
    src/collectors/DemoProvider.cpp
    src/collectors/linux/LinuxTelemetryProvider.cpp
    src/collectors/cpu/CpuCollector.cpp
    src/collectors/memory/MemoryCollector.cpp
    src/collectors/gpu/GpuCollector.cpp
    src/collectors/storage/StorageCollector.cpp
    src/collectors/network/NetworkCollector.cpp
    src/collectors/processes/ProcessCollector.cpp
    src/collectors/sensors/SensorCollector.cpp
    src/core/temporal/TemporalEngine.cpp
    src/diagnostics/LuaRuntime.cpp
    src/diagnostics/DiagnosticEngine.cpp
    src/diagnostics/BuiltinRules.cpp
    src/sessions/Sqlite.cpp
    src/sessions/Paths.cpp
    src/sessions/Fingerprint.cpp
    src/sessions/Database.cpp
    src/sessions/Recorder.cpp
    src/sessions/Comparison.cpp
    src/sessions/FrameCompare.cpp
    src/sessions/Library.cpp
    src/sessions/LibraryStore.cpp
    src/sessions/Export.cpp
    src/apps/Applications.cpp
    src/scripting/Protocol.cpp
    src/scripting/LinuxSandbox.cpp
    src/scripting/WorkerEval.cpp
    src/scripting/WorkerHost.cpp
    src/scripting/ScriptStore.cpp
    src/scripting/Templates.cpp
    src/scripting/PublicApi.cpp
)
target_include_directories(perflens_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${LUA54_DIR}"
)
target_compile_features(perflens_core PUBLIC cxx_std_23)
find_package(SQLite3 REQUIRED)
if(NOT SQLite3_FOUND)
    message(FATAL_ERROR "sqlite-devel em falta. No Fedora: sudo dnf install sqlite-devel")
endif()
find_package(Threads REQUIRED)
target_link_libraries(perflens_core PUBLIC lua54 m SQLite3::SQLite3 Threads::Threads)

add_executable(perflens_core_check src/app/core_check.cpp)
target_link_libraries(perflens_core_check PRIVATE perflens_core)
add_executable(perflens-frame-correlation-check tests/frame_correlation.cpp)
target_link_libraries(perflens-frame-correlation-check PRIVATE perflens_core)
add_executable(perflens-frame-compare-check tests/frame_compare.cpp)
target_link_libraries(perflens-frame-compare-check PRIVATE perflens_core)
add_executable(perflens-application-discovery-check tests/application_discovery.cpp)
target_link_libraries(perflens-application-discovery-check PRIVATE perflens_core)
add_executable(perflens-session-library-check tests/session_library.cpp)
target_link_libraries(perflens-session-library-check PRIVATE perflens_core)
add_executable(perflens-capture-endpoint-check tests/capture_endpoint.cpp)
target_link_libraries(perflens-capture-endpoint-check PRIVATE perflens_core)

option(PERFLENS_NATIVE_CAPTURE "Build the local Vulkan explicit layer and diagnostic receiver" OFF)
if(PERFLENS_NATIVE_CAPTURE)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$"
       OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "Captura nativa: apenas Linux x86-64.")
    endif()
    find_path(PERFLENS_VULKAN_HEADERS vulkan/vk_layer.h REQUIRED)
    set(PERFLENS_LAYER_DIR "${CMAKE_CURRENT_BINARY_DIR}/native-capture")
    add_library(perflens_frame_layer SHARED src/vulkan_layer/Layer.cpp)
    target_include_directories(perflens_frame_layer PRIVATE src "${PERFLENS_VULKAN_HEADERS}")
    target_link_libraries(perflens_frame_layer PRIVATE Threads::Threads)
    set_target_properties(perflens_frame_layer PROPERTIES CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES LIBRARY_OUTPUT_DIRECTORY "${PERFLENS_LAYER_DIR}")
    configure_file(src/vulkan_layer/manifest.json.in
        "${PERFLENS_LAYER_DIR}/VK_LAYER_PERFLENS_frame_capture.json" @ONLY)
    string(REPLACE "'" "'\\''" PERFLENS_LAYER_DIR_SH "${PERFLENS_LAYER_DIR}")
    configure_file(src/vulkan_layer/perflens-run.in "${CMAKE_CURRENT_BINARY_DIR}/perflens-run" @ONLY
        FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    target_sources(perflens_core PRIVATE src/frames/Receiver.cpp)
    target_compile_definitions(perflens_core PUBLIC PERFLENS_NATIVE_CAPTURE_ENABLED=1)
    add_executable(perflens-frame-receiver src/frames/ReceiverMain.cpp)
    target_link_libraries(perflens-frame-receiver PRIVATE perflens_core)
    add_executable(perflens-frame-session-check tests/frame_session.cpp)
    target_link_libraries(perflens-frame-session-check PRIVATE perflens_core)
    add_executable(perflens-frame-check src/vulkan_layer/Check.cpp)
    target_include_directories(perflens-frame-check PRIVATE src "${PERFLENS_VULKAN_HEADERS}")
    target_link_libraries(perflens-frame-check PRIVATE ${CMAKE_DL_LIBS})
endif()

add_executable(perflens-lua-worker src/app/lua_worker.cpp)
target_link_libraries(perflens-lua-worker PRIVATE perflens_core)
install(TARGETS perflens-lua-worker RUNTIME DESTINATION bin)
add_dependencies(perflens_core_check perflens-lua-worker)

find_package(Qt6 6.5 QUIET COMPONENTS Core Gui Qml Quick QuickControls2 Svg)

if(NOT Qt6_FOUND)
    perflens_qt6_devel_hint()
    message(WARNING "Interface Qt não será compilada: faltam os pacotes -devel do Qt 6.")
    return()
endif()

qt_standard_project_setup(REQUIRES 6.5)
qt_policy(SET QTP0004 NEW)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

add_executable(perflens-performance-comparison-check tests/performance_comparison.cpp
    src/ui/models/PerformanceComparisonModel.cpp)
target_link_libraries(perflens-performance-comparison-check PRIVATE perflens_core Qt6::Core)

qt_add_executable(perflens
    src/app/main.cpp
    src/ui/models/SettingsController.cpp
    src/ui/models/SettingsController.hpp
    src/ui/models/TelemetryController.cpp
    src/ui/models/TelemetryController.hpp
    src/ui/models/ProcessTableModel.cpp
    src/ui/models/ProcessTableModel.hpp
    src/ui/models/SessionController.cpp
    src/ui/models/SessionController.hpp
    src/ui/models/FrameTraceModel.cpp
    src/ui/models/FrameTraceModel.hpp
    src/ui/models/ScriptStudioController.cpp
    src/ui/models/ScriptStudioController.hpp
    src/ui/models/CommandController.cpp
    src/ui/models/CommandController.hpp
    src/ui/models/CaptureHubModel.cpp
    src/ui/models/SessionLibraryModel.cpp
    src/ui/models/PerformanceComparisonModel.cpp
    src/ui/models/SessionLibraryModel.hpp
    src/ui/models/CaptureHubModel.hpp
)

set(PERFLENS_QML
    src/ui/Main.qml
    src/ui/pages/FrameTrace.qml
    src/ui/theme/Theme.qml
    src/ui/i18n/I18n.qml
    src/ui/geometry/GeometryTokens.qml
    src/ui/shell/AppHeader.qml
    src/ui/shell/SessionDock.qml
    src/ui/shell/CommandCore.qml
    src/ui/shell/CommandPalette.qml
    src/ui/shell/AppFooter.qml
    src/ui/shell/PanelNavigation.qml
    src/ui/shell/PageScaffold.qml
    src/ui/navigation/KaleidoscopeScene.qml
    src/ui/navigation/KaleidoscopeFragment.qml
    src/ui/navigation/KaleidoscopeGeometry.js
    src/ui/components/BrandMark.qml
    src/ui/components/GeometricFrame.qml
    src/ui/components/GeometricPanel.qml
    src/ui/components/ShapeFrame.qml
    src/ui/components/AxialDivider.qml
    src/ui/components/SymmetricGrid.qml
    src/ui/components/SectionHeader.qml
    src/ui/components/GeometricButton.qml
    src/ui/components/GeometricNavigationItem.qml
    src/ui/Format.js
    src/ui/components/PanelBody.qml
    src/ui/components/MetricCard.qml
    src/ui/components/PanelSection.qml
    src/ui/components/CollapsibleSection.qml
    src/ui/components/MetricDisplay.qml
    src/ui/components/SegmentedGauge.qml
    src/ui/components/PolygonGauge.qml
    src/ui/components/ConcentricIndicator.qml
    src/ui/components/RadialIndicator.qml
    src/ui/components/ModularMatrix.qml
    src/ui/components/CoreTopologyGrid.qml
    src/ui/components/CapacityBar.qml
    src/ui/components/SensorIndicator.qml
    src/ui/components/StatusIndicator.qml
    src/ui/components/GeometricEmptyState.qml
    src/ui/components/GeometricLoadingState.qml
    src/ui/components/TechnicalTable.qml
    src/ui/components/OverviewInstrument.qml
    src/ui/components/DiagnosticNotes.qml
    src/ui/charts/TelemetryChart.qml
    src/ui/charts/BidirectionalChart.qml
    src/ui/pages/OverviewPage.qml
    src/ui/pages/DiagnosticsSection.qml
    src/ui/pages/TemporalAnalysis.qml
    src/ui/pages/OverviewWings.qml
    src/ui/pages/ProcessorPage.qml
    src/ui/pages/GpuPage.qml
    src/ui/pages/MemoryPage.qml
    src/ui/pages/StoragePage.qml
    src/ui/pages/NetworkPage.qml
    src/ui/pages/ProcessesPage.qml
    src/ui/pages/SensorsPage.qml
    src/ui/pages/SystemPage.qml
    src/ui/pages/SessionLibrary.qml
    src/ui/pages/SessionReplay.qml
    src/ui/pages/SessionCompare.qml
    src/ui/pages/PerformanceComparison.qml
    src/ui/pages/CaptureHub.qml
    src/ui/pages/LuaStudio.qml
)

set_source_files_properties(
    src/ui/theme/Theme.qml
    src/ui/i18n/I18n.qml
    src/ui/geometry/GeometryTokens.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE
)

set_source_files_properties(resources/icons/perflens.svg PROPERTIES QT_RESOURCE_ALIAS icons/perflens.svg)
set_source_files_properties(resources/branding/mark.svg PROPERTIES QT_RESOURCE_ALIAS branding/mark.svg)
set_source_files_properties(resources/fonts/BarlowCondensed-Regular.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/BarlowCondensed-Regular.ttf)
set_source_files_properties(resources/fonts/BarlowCondensed-Medium.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/BarlowCondensed-Medium.ttf)
set_source_files_properties(resources/fonts/BarlowCondensed-SemiBold.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/BarlowCondensed-SemiBold.ttf)
set_source_files_properties(resources/fonts/BarlowCondensed-Bold.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/BarlowCondensed-Bold.ttf)
set_source_files_properties(resources/fonts/BarlowCondensed-ExtraBold.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/BarlowCondensed-ExtraBold.ttf)
set_source_files_properties(resources/fonts/Inter-Variable.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/Inter-Variable.ttf)
set_source_files_properties(resources/fonts/IBMPlexMono-Regular.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/IBMPlexMono-Regular.ttf)
set_source_files_properties(resources/fonts/IBMPlexMono-Medium.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/IBMPlexMono-Medium.ttf)
set_source_files_properties(resources/fonts/IBMPlexMono-SemiBold.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/IBMPlexMono-SemiBold.ttf)
set_source_files_properties(resources/fonts/IBMPlexMono-Bold.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/IBMPlexMono-Bold.ttf)

qt_add_qml_module(perflens
    URI PerfLens
    VERSION 1.0
    QML_FILES ${PERFLENS_QML}
    SOURCES
        src/ui/charts/SparklineItem.cpp
        src/ui/charts/SparklineItem.hpp
        src/ui/editors/LuaHighlighter.cpp
        src/ui/editors/LuaHighlighter.hpp
    RESOURCES
        resources/icons/perflens.svg
        resources/branding/mark.svg
        resources/fonts/BarlowCondensed-Regular.ttf
        resources/fonts/BarlowCondensed-Medium.ttf
        resources/fonts/BarlowCondensed-SemiBold.ttf
        resources/fonts/BarlowCondensed-Bold.ttf
        resources/fonts/BarlowCondensed-ExtraBold.ttf
        resources/fonts/Inter-Variable.ttf
        resources/fonts/IBMPlexMono-Regular.ttf
        resources/fonts/IBMPlexMono-Medium.ttf
        resources/fonts/IBMPlexMono-SemiBold.ttf
        resources/fonts/IBMPlexMono-Bold.ttf
        resources/fonts/licenses/BarlowCondensed-OFL.txt
        resources/fonts/licenses/Inter-OFL.txt
        resources/fonts/licenses/IBMPlexMono-OFL.txt
)

target_include_directories(perflens PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/charts"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/editors"
)
find_package(Threads REQUIRED)
target_link_libraries(perflens PRIVATE
    perflens_core
    Threads::Threads
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Svg
)

target_compile_definitions(perflens PRIVATE $<$<CONFIG:Debug>:QT_QML_DEBUG>)
add_dependencies(perflens perflens-lua-worker)
if(PERFLENS_NATIVE_CAPTURE)
    add_dependencies(perflens perflens-frame-receiver perflens_frame_layer)
    include(GNUInstallDirs)
    install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/perflens-run" DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(TARGETS perflens_frame_layer LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/perflens/native-capture)
    install(FILES "${PERFLENS_LAYER_DIR}/VK_LAYER_PERFLENS_frame_capture.json"
            DESTINATION ${CMAKE_INSTALL_LIBDIR}/perflens/native-capture)
    option(PERFLENS_INSTALL_HEROIC "Install optional Heroic capture files under $HOME/Games/Heroic/perflens" OFF)
    if(PERFLENS_INSTALL_HEROIC)
        if(NOT DEFINED ENV{HOME} OR "$ENV{HOME}" STREQUAL "")
            message(FATAL_ERROR "PERFLENS_INSTALL_HEROIC requer HOME")
        endif()
        set(PERFLENS_HEROIC_PREFIX "$ENV{HOME}/Games/Heroic/perflens")
        install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/perflens-run" DESTINATION "${PERFLENS_HEROIC_PREFIX}")
        install(TARGETS perflens_frame_layer LIBRARY DESTINATION "${PERFLENS_HEROIC_PREFIX}/native-capture")
        install(FILES "${PERFLENS_LAYER_DIR}/VK_LAYER_PERFLENS_frame_capture.json"
                DESTINATION "${PERFLENS_HEROIC_PREFIX}/native-capture")
    endif()
endif()

install(TARGETS perflens RUNTIME DESTINATION bin)
