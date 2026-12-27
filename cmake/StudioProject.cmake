# Top-level setup shared by every studio product. A product's CMakeLists.txt is:
#
#   cmake_minimum_required(VERSION 3.25)
#   set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
#   project(<Name> VERSION <x.y.z> LANGUAGES C CXX)
#   include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProject.cmake")
#   hba_product_setup(<NS>)            # NS: the product's namespace prefix, e.g. DT for Kick Stencil
#   add_subdirectory(core)             # the product's own JUCE-free targets
#   add_subdirectory(engine)
#   hba_product_plugin(<NS> ui plugin) # only when <NS>_BUILD_PLUGIN
#   hba_product_tests(<NS>)            # tests/, only when <NS>_BUILD_TESTS
#
# Options, per product:
#   <NS>_BUILD_PLUGIN   the interface and plugin (fetches JUCE and Visage). Off under HBA_RTSAN, under
#                       HBA_ENGINE_ONLY (the shared `engine` preset), and when another project includes the
#                       product with add_subdirectory.
#   <NS>_BUILD_TESTS    the tests. Off when another project includes the product.
#   <NS>_INSTALL_PLUGIN copy the built plugins into ~/Library/Audio/Plug-Ins.
# The macros run in the caller's scope, so the language settings and Catch's module path reach the
# product's subdirectories.

# No include_guard: each product's directory scope needs HBA_STUDIO_ROOT, and several products can share
# one configure. Redefining the macros is harmless.
set(HBA_STUDIO_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")

include("${CMAKE_CURRENT_LIST_DIR}/CPM.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/StudioHelpers.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/StudioDependencies.cmake")
include(CMakeDependentOption)

macro(hba_product_setup ns)
    # The engine and UI libraries are linked into loadable plugin modules.
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    if(APPLE)
        # Visage's and JUCE's macOS sources are Objective-C++.
        enable_language(OBJC OBJCXX)
        # Line tables name the file and line in a crash, a sample or a backtrace, for a third of the disk that full
        # debug information takes. For variables and types in lldb, build the assertions preset (Debug), or pass -g2.
        foreach(_hba_lang IN ITEMS C CXX OBJC OBJCXX)
            string(REGEX REPLACE "(^| )-g( |$)" "\\1-gline-tables-only\\2" CMAKE_${_hba_lang}_FLAGS_RELWITHDEBINFO
                "${CMAKE_${_hba_lang}_FLAGS_RELWITHDEBINFO}")
        endforeach()
        unset(_hba_lang)
    endif()
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    # Windows: every target, JUCE, Visage and each CPM dependency included, links the C and C++ runtimes statically,
    # so a plug-in or app needs no Visual C++ Redistributable. The MSVC headers stop a link that mixes in a DLL-runtime
    # C++ object (LNK2038), and windows-test.ps1 fails an installed binary that imports the runtime.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

    cmake_dependent_option(${ns}_BUILD_PLUGIN "Build the interface and the plugin (fetches JUCE and Visage)" ON
        "PROJECT_IS_TOP_LEVEL;NOT HBA_RTSAN;NOT HBA_ENGINE_ONLY" OFF)
    option(${ns}_BUILD_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})
    option(${ns}_INSTALL_PLUGIN "Copy the plugins into ~/Library/Audio/Plug-Ins after building" OFF)

    # Warnings for the product's own targets only; dependencies keep their own flags.
    string(TOLOWER "${ns}" _hba_ns)
    add_library(${_hba_ns}_warnings INTERFACE)
    target_compile_options(${_hba_ns}_warnings INTERFACE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
    unset(_hba_ns)

    hba_enable_ccache()
    hba_add_nlohmann_json()
    add_subdirectory("${HBA_STUDIO_ROOT}/modules/dsp" "${PROJECT_BINARY_DIR}/studio-dsp")
    add_subdirectory("${HBA_STUDIO_ROOT}/modules/core" "${PROJECT_BINARY_DIR}/studio-core")
endmacro()

# JUCE, Visage and the shared plugin modules. Call inside `if(<NS>_BUILD_PLUGIN)` when the product
# declares plugin targets itself; hba_product_plugin does both.
macro(hba_add_plugin_modules)
    hba_add_visage()
    hba_add_juce()
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
        hba_add_clap_juce_extensions()
    endif()
    hba_add_mts_esp()
    add_subdirectory("${HBA_STUDIO_ROOT}/modules/visage-ui" "${PROJECT_BINARY_DIR}/studio-visage-ui")
    hba_share_lint(hba_studio_kit)
    hba_share_lint(hba_visage_ui)
    add_subdirectory("${HBA_STUDIO_ROOT}/modules/plugin-host" "${PROJECT_BINARY_DIR}/studio-plugin-host")
endmacro()

macro(hba_product_plugin ns)
    if(${ns}_BUILD_PLUGIN)
        hba_add_plugin_modules()
        foreach(_hba_dir ${ARGN})
            add_subdirectory(${_hba_dir})
        endforeach()
        unset(_hba_dir)
    endif()
endmacro()

# Catch2 plus catch_discover_tests, and a CLAP host test for every CLAP the product builds. Call inside
# `if(<NS>_BUILD_TESTS)` when the product declares its test targets itself; hba_product_tests does both.
macro(hba_enable_catch2_tests)
    enable_testing()
    hba_add_catch2()
    list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
    include(Catch)
    # Livecut declares plug-ins at the top level, so their deferred targets are only known at directory end.
    cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL hba_add_clap_host_tests)
    cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL hba_add_sealed_plugin_tests)
    cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL hba_add_vst3_program_tests)
endmacro()

function(hba_add_vst3_program_tests)
    get_property(plugins DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_CLAP_TARGETS)
    get_property(product DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_PLUGIN_NAME)
    foreach(plugin IN LISTS plugins)
        set(vst3 "${plugin}_VST3")
        # The factory bank is the product's own plug-in's: a companion has none to expose.
        get_target_property(name ${plugin} JUCE_PRODUCT_NAME)
        if(NOT TARGET ${vst3} OR NOT name STREQUAL product)
            continue()
        endif()
        if(NOT TARGET hba_vst3_probe)
            add_executable(hba_vst3_probe "${HBA_STUDIO_ROOT}/modules/plugin-host/testing/vst3_probe.cpp")
            target_include_directories(hba_vst3_probe SYSTEM PRIVATE
                "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
            target_link_libraries(hba_vst3_probe PRIVATE hba_studio_ui ${CMAKE_DL_LIBS})
            if(APPLE)
                target_link_libraries(hba_vst3_probe PRIVATE "-framework CoreFoundation")
            endif()
            hba_build_for_host_only(hba_vst3_probe)
        endif()
        set(bundle)
        if(APPLE)
            set(bundle "$<TARGET_BUNDLE_DIR:${vst3}>")
        endif()
        add_test(NAME "${vst3} exposes non-automatable programs" COMMAND hba_vst3_probe "$<TARGET_FILE:${vst3}>" ${bundle})
    endforeach()
endfunction()

function(hba_add_sealed_plugin_tests)
    get_property(_hba_sealed DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_SEALED_PLUGINS)
    get_property(_hba_companions DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_COMPANIONS)
    foreach(_hba_bundle IN LISTS _hba_sealed)
        if(TARGET hba_visage_ui)
            string(REGEX REPLACE "_(VST3|AU|CLAP)$" "" _hba_plugin "${_hba_bundle}")
            set(_hba_companion OFF)
            if(_hba_plugin IN_LIST _hba_companions)
                set(_hba_companion ON)
            endif()
            add_test(NAME "${_hba_bundle} isolates its editor classes" COMMAND "${CMAKE_COMMAND}"
                "-Dbinary=$<TARGET_FILE:${_hba_bundle}>" "-Dproduct=${PROJECT_NAME}" "-Dcompanion=${_hba_companion}"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CheckVisageClasses.cmake")
        endif()
        add_test(NAME "${_hba_bundle} is sealed" COMMAND sh -c "codesign --verify --deep --strict \"$1\" || { echo \
\"$1 does not verify, so Live will not list it. Build the plug-in again: hba_seal_plugins in cmake/StudioProduct.cmake \
signs it ad hoc after JUCE's last POST_BUILD step. If it still fails, a step added after that one changed the bundle.\" \
>&2; exit 1; }" sh "$<TARGET_BUNDLE_DIR:${_hba_bundle}>")
    endforeach()
endfunction()

function(hba_add_clap_host_tests)
    get_property(plugins DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_CLAP_TARGETS)
    if(NOT plugins)
        return()
    endif()
    if(NOT TARGET hba_clap_probe)
        add_executable(hba_clap_probe "${HBA_STUDIO_ROOT}/modules/plugin-host/testing/clap_probe.cpp")
        target_compile_features(hba_clap_probe PRIVATE cxx_std_20)
        target_link_libraries(hba_clap_probe PRIVATE clap-core ${CMAKE_DL_LIBS})
        hba_build_for_host_only(hba_clap_probe)
        hba_share_lint(hba_clap_probe)
    endif()
    # The generated parameter reference has one object per line. HBA-2X9 labels its Quality
    # "Oversample", as does Peak Mantle (whose parameter ID is also oversample).
    set(reference "${PROJECT_SOURCE_DIR}/docs/parameters.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${reference}")
    set(quality_args)
    if(EXISTS "${reference}")
        file(STRINGS "${reference}" row REGEX [["id" *: *"(quality|oversample)"]] LIMIT_COUNT 1 ENCODING UTF-8)
        if(row)
            list(GET row 0 row)
            string(REGEX REPLACE ", *$" "" row "${row}")
            string(JSON quality GET "${row}" name)
            set(quality_args --quality "${quality}")
        endif()
    endif()
    get_property(product DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_PLUGIN_NAME)
    foreach(plugin IN LISTS plugins)
        set(clap ${plugin}_CLAP)
        if(APPLE)
            set(path "$<TARGET_BUNDLE_DIR:${clap}>")
        else()
            set(path "$<TARGET_FILE:${clap}>")
        endif()
        set(checks)
        get_target_property(name ${plugin} JUCE_PRODUCT_NAME)
        if(name STREQUAL product)
            list(APPEND checks ${quality_args})
        endif()
        get_property(fixture TARGET ${plugin} PROPERTY HBA_CLAP_TAIL_STATE_TEST)
        if(fixture)
            add_test(NAME "${clap} saves finite session" COMMAND ${fixture} "[.clap-tail]")
            set_tests_properties("${clap} saves finite session" PROPERTIES FIXTURES_SETUP "${clap}_tail")
            list(APPEND checks --tail-state "${plugin}.tail-state")
        endif()
        get_property(finite TARGET ${plugin} PROPERTY HBA_CLAP_FINITE_TAIL)
        if(finite)
            list(APPEND checks --finite "${finite}")
        endif()
        get_property(settings TARGET ${plugin} PROPERTY HBA_CLAP_INFINITE_TAIL)
        foreach(setting IN LISTS settings)
            list(APPEND checks --infinite "${setting}")
        endforeach()
        add_test(NAME "${clap} plays in a CLAP host" COMMAND hba_clap_probe "$<TARGET_FILE:${clap}>" "${path}" ${checks})
        if(fixture)
            set_tests_properties("${clap} plays in a CLAP host" PROPERTIES FIXTURES_REQUIRED "${clap}_tail")
        endif()
    endforeach()
endfunction()

function(hba_add_recall_tests target)
    get_filename_component(key "${PROJECT_SOURCE_DIR}" NAME)
    get_filename_component(fixtures "${HBA_STUDIO_ROOT}/factory/release/fixtures" ABSOLUTE)
    if(EXISTS "${fixtures}/${key}.vststate")
        set(reader "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/RecallTests.cpp")
        target_sources(${target} PRIVATE "${reader}")
        set_property(SOURCE "${reader}" APPEND PROPERTY COMPILE_DEFINITIONS CATCH_CONFIG_NO_COUNTER)
        target_compile_definitions(${target} PRIVATE HBA_RECALL_KEY="${key}" HBA_RECALL_FIXTURES="${fixtures}")
    endif()
endfunction()

function(hba_processor_test_target result)
    get_property(directory DIRECTORY PROPERTY HBA_PLUGIN_DIRECTORY)
    get_property(name DIRECTORY PROPERTY HBA_PLUGIN_NAME)
    set(matches)
    if(directory)
        get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach(target IN LISTS targets)
            get_target_property(formats ${target} JUCE_ACTIVE_PLUGIN_TARGETS)
            get_target_property(product ${target} JUCE_PRODUCT_NAME)
            if(formats AND "${product}" STREQUAL "${name}")
                list(APPEND matches "${target}")
            endif()
        endforeach()
    endif()
    list(LENGTH matches count)
    if(NOT count EQUAL 1)
        message(FATAL_ERROR "${PROJECT_NAME}: shared processor tests need exactly one plug-in. Call hba_product "
            "beside the juce_add_plugin for '${name}' before hba_product_tests. Found ${count}: ${matches}")
    endif()
    set(${result} "${matches}" PARENT_SCOPE)
endfunction()

macro(hba_product_tests ns)
    if(${ns}_BUILD_TESTS)
        hba_enable_catch2_tests()
        add_subdirectory(tests)
        # What the `assertions` preset builds: the harness the ui.script tests run.
        string(TOLOWER "${ns}" _hba_ns)
        if(TARGET ${_hba_ns}-ui-snapshot)
            add_custom_target(editor-harness DEPENDS ${_hba_ns}-ui-snapshot)
        endif()
        unset(_hba_ns)
        if(${ns}_BUILD_PLUGIN)
            hba_processor_test_target(_hba_plugin)
            add_executable(hba_program_tests "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/ProgramListTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/AboutTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/MidiLearnTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/HostFormatTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/StereoAnalysisTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/UndoTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/ModelEditTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/EditorDialogTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/EditorMenuTests.cpp"
                                             "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/RenderTests.cpp")
            hba_build_for_host_only(hba_program_tests)
            target_link_libraries(hba_program_tests PRIVATE ${_hba_plugin} hba_plugin_host_testing Catch2::Catch2WithMain)
            hba_realtime_probe(hba_program_tests "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/RenderTests.cpp")
            hba_add_recall_tests(hba_program_tests)
            catch_discover_tests(hba_program_tests DISCOVERY_MODE PRE_TEST)
        endif()
        unset(_hba_plugin)
        add_subdirectory("${HBA_STUDIO_ROOT}/cmake/test-budget" "${PROJECT_BINARY_DIR}/test-budget")
    endif()
endmacro()
