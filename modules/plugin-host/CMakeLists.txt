add_subdirectory(core)

if(NOT TARGET hba_plugin_host_headers)
    add_library(hba_plugin_host_headers INTERFACE)
    target_include_directories(hba_plugin_host_headers INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_features(hba_plugin_host_headers INTERFACE cxx_std_20)
    # hba_studio_ui comes later in the same configure, from hba_product() in the product's plugin directory; CMake
    # resolves the name when it generates. JUCE is left to each product: its modules add their sources to every
    # target that links them, so the product links them PRIVATE to its shared code, once.
    target_link_libraries(hba_plugin_host_headers INTERFACE hba_host_core hba_studio_kit hba_studio_ui)
    if(TARGET hba_mts_esp_client)
        target_link_libraries(hba_plugin_host_headers INTERFACE hba_mts_esp_client)
    endif()
endif()

# The checks every product's plug-in tests share (the effect buses, Mutate, the on-render Quality), kept off the
# plug-in's own include path so shipped code cannot reach them.
if(NOT TARGET hba_plugin_host_testing)
    add_library(hba_plugin_host_testing INTERFACE)
    target_include_directories(hba_plugin_host_testing INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/testing/include")
    target_link_libraries(hba_plugin_host_testing INTERFACE hba_plugin_host_headers)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(hba_plugin_host_testing INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/testing/src/x11_errors.cpp")
        target_link_libraries(hba_plugin_host_testing INTERFACE ${CMAKE_DL_LIBS})
    endif()
    # The sessions a release must still open (hba/host/recall_fixture.h).
    get_filename_component(_hba_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/../../factory/release/fixtures" ABSOLUTE)
    target_compile_definitions(hba_plugin_host_testing INTERFACE HBA_RECALL_FIXTURES="${_hba_fixtures}")
    unset(_hba_fixtures)
endif()

# INTERFACE sources (linked PRIVATE by each plugin's SharedCode static archive)
# so JUCE modules are compiled exactly once per product rather than duplicated.
if(NOT TARGET hba_plugin_host)
    add_library(hba_plugin_host INTERFACE)
    target_sources(hba_plugin_host INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/about_page.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/accessible_controls.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/audio_file_loader.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/curve_store.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/editor_dock.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/editor_scale.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/directory.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/effect_buses.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/external_file_drag.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/host_programs.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/juce_menu.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/kit_menu.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/kit_model_host.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/legacy_lanes.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/host_transport.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/midi_expression.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/depth_automation.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/midi_learn.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/mpe.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/mutate_amount.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/offline_export.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/parameter_gestures.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/parameters.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/plugin_editor.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/preset_bank.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/preset_library.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/preset_save_dialog.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/realtime_updater.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/render_midi_block.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/render_quality.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/route_store.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/sidechain.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/session_processor.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/state_mailbox.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/stereo_analysis.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/stereo_analysis_channel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/studio_dialog.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/studio_plugin_model.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/studio_preset_bank.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/studio_processor.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/studio_text.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/system_trash.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/telemetry_channel.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/tuning.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/user_library.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/hba/host/visage_surface.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/midi_expression.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/system_trash.cpp")
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        target_sources(hba_plugin_host INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/IosSurface.mm")
    elseif(APPLE)
        target_sources(hba_plugin_host INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/MacSurface.mm")
    endif()
    if(WIN32)
        target_link_libraries(hba_plugin_host INTERFACE ole32 shell32) # system_trash.cpp
    endif()
    target_link_libraries(hba_plugin_host INTERFACE hba_plugin_host_headers)
endif()
