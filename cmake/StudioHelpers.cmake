# Every checkout compiles the same sources under its own path. ccache 4.13 and later reads this file from the folder it
# runs in, which lets checkouts, products and presets share each object. An older ccache ignores it, and CI's own
# CCACHE_BASEDIR stands. A debugger can name the checkout that compiled an object first.
function(hba_share_ccache)
    if(NOT DEFINED ENV{CCACHE_BASEDIR})
        cmake_path(GET CMAKE_CURRENT_FUNCTION_LIST_DIR PARENT_PATH checkout)
        file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/ccache.conf"
            CONTENT "base_dir = @checkout@\nhash_dir = false\nabsolute_paths_in_stderr = true\n" @ONLY)
    endif()
endfunction()

macro(hba_enable_ccache)
    # ccache cannot cache a compilation that uses a precompiled header, and glslang (Visage's shader compiler) would
    # make one for its 40-odd sources, which would then compile in every build however warm the cache.
    set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)
    find_program(HBA_CCACHE ccache HINTS /opt/homebrew/bin /usr/local/bin)
    if(HBA_CCACHE)
        hba_share_ccache()
    endif()
    if(HBA_CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
        set(CMAKE_C_COMPILER_LAUNCHER "${HBA_CCACHE}")
        set(CMAKE_CXX_COMPILER_LAUNCHER "${HBA_CCACHE}")
        if(APPLE)
            set(CMAKE_OBJC_COMPILER_LAUNCHER "${HBA_CCACHE}")
            set(CMAKE_OBJCXX_COMPILER_LAUNCHER "${HBA_CCACHE}")
        endif()
    endif()
endmacro()

function(hba_test_input target definition file)
    target_compile_definitions(${target} PRIVATE ${definition}="${PROJECT_SOURCE_DIR}/${file}")
endfunction()

function(hba_require_nonblocking target)
    if(NOT DEFINED HBA_NONBLOCKING_VERIFIED)
        include(CheckCXXSourceCompiles)
        block()
            set(CMAKE_REQUIRED_FLAGS "-Werror=function-effects")
            set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
            check_cxx_source_compiles("
                #if !__has_cpp_attribute(clang::nonblocking)
                #error nonblocking attribute unavailable
                #endif
                int value() [[clang::nonblocking]] { return 1; }
            " HBA_HAS_NONBLOCKING)
            if(HBA_HAS_NONBLOCKING)
                check_cxx_source_compiles("
                    int* allocate() [[clang::nonblocking]] { return new int; }
                " HBA_ACCEPTS_NONBLOCKING_ALLOCATION)
            endif()
        endblock()
        if(NOT HBA_HAS_NONBLOCKING OR HBA_ACCEPTS_NONBLOCKING_ALLOCATION)
            message(FATAL_ERROR "${PROJECT_NAME} requires Clang with enforced [[clang::nonblocking]] checks.")
        endif()
        set(HBA_NONBLOCKING_VERIFIED TRUE CACHE INTERNAL "Verified clang::nonblocking enforcement")
    endif()
    target_compile_options(${target} PRIVATE -Wfunction-effects -Werror=function-effects)
endfunction()

# Compiles `source` of `target` with RealtimeSanitizer, which then checks every [[clang::nonblocking]] function in it as
# it runs: a call under it that allocates, locks or calls the system ends the test with its stack, in code built
# without the sanitizer too, as its runtime intercepts those calls everywhere. So a test checks a plug-in built as it
# ships. Clang on Linux has it with its runtime installed (libclang-rt-<version>-dev); Apple's clang has none.
function(hba_realtime_probe target source)
    block(SCOPE_FOR VARIABLES)
        include(CheckCXXSourceCompiles)
        set(CMAKE_REQUIRED_FLAGS -fsanitize=realtime)
        set(CMAKE_REQUIRED_LINK_OPTIONS -fsanitize=realtime)
        set(CMAKE_REQUIRED_QUIET ON)
        check_cxx_source_compiles("void f() [[clang::nonblocking]] {} int main() { f(); }" HBA_HAS_REALTIME_SANITIZER)
    endblock()
    if(HBA_HAS_REALTIME_SANITIZER)
        set_source_files_properties("${source}" TARGET_DIRECTORY ${target} PROPERTIES COMPILE_OPTIONS -fsanitize=realtime)
        target_link_options(${target} PRIVATE -fsanitize=realtime)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        unset(HBA_HAS_REALTIME_SANITIZER CACHE) # checked again once the runtime is installed
        message(FATAL_ERROR "${target} plays the plug-in under RealtimeSanitizer on Linux: install the compiler's "
                            "runtime (libclang-rt-<version>-dev, as cmake/ubuntu-26.04-packages.txt does).")
    endif()
endfunction()

function(hba_lint_inputs target mode)
    foreach(prop IN ITEMS COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FLAGS COMPILE_FEATURES
                          INCLUDE_DIRECTORIES LINK_LIBRARIES SOURCES PRECOMPILE_HEADERS
                          CXX_STANDARD CXX_EXTENSIONS POSITION_INDEPENDENT_CODE)
        get_property(current TARGET ${target} PROPERTY ${prop})
        if(mode STREQUAL "capture")
            set_property(TARGET ${target} PROPERTY HBA_LINT_${prop} "${current}")
        else()
            get_property(original TARGET ${target} PROPERTY HBA_LINT_${prop})
            if(NOT "${original}" STREQUAL "${current}")
                message(FATAL_ERROR "${target}: ${prop} changed after the shared lint target was defined. "
                    "Apply product settings to the product target or move common settings to the shared definition.")
            endif()
        endif()
    endforeach()
endfunction()

macro(hba_share_lint target)
    hba_lint_inputs(${target} capture)
    cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL hba_lint_inputs ${target} verify)
endmacro()

# Restrict developer/test/CLI executables to the host architecture when building
# macOS universal (arm64;x86_64) releases, avoiding compiling test targets twice.
function(hba_build_for_host_only target)
    if(APPLE AND CMAKE_OSX_ARCHITECTURES)
        list(LENGTH CMAKE_OSX_ARCHITECTURES _arch_count)
        if(_arch_count GREATER 1)
            set_target_properties(${target} PROPERTIES OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
        endif()
    endif()
endfunction()

# hba/core/test/held_laws.h needs a product's engine twice in one program: as it ships, and working every held law
# (hba/dsp/last_value.h) out afresh, with the studio's namespace and the product's renamed so that both can be linked.
# `player` plays either, and is built with each.
function(hba_held_laws_tests tests namespace player)
    set(afresh ${namespace}_engine_afresh)
    add_library(${afresh} STATIC
        "${player}"
        "${PROJECT_SOURCE_DIR}/core/src/params.cpp"
        "${PROJECT_SOURCE_DIR}/engine/src/engine.cpp")
    hba_build_for_host_only(${afresh})
    target_compile_features(${afresh} PRIVATE cxx_std_20)
    target_include_directories(${afresh} PRIVATE
        "${PROJECT_SOURCE_DIR}/core/include" "${PROJECT_SOURCE_DIR}/engine/include")
    target_compile_definitions(${afresh} PRIVATE
        HBA_HELD_LAWS_AFRESH hba=hba_afresh ${namespace}=${namespace}_afresh)
    target_link_libraries(${afresh} PRIVATE hba_dsp hba_core_testing ${namespace}_warnings)
    hba_require_nonblocking(${afresh})
    target_sources(${tests} PRIVATE "${player}")
    target_link_libraries(${tests} PRIVATE ${afresh})
endfunction()
