# Canonical, SHA-256-pinned third-party release tarballs shared by every studio product.
# Using release tarballs instead of full Git clones eliminates ~180 MB of .git history
# (nlohmann/json shrinks from ~192 MB to ~1.1 MB) and allows one shared CPM cache across
# all products, OSes, and product version bumps.

include_guard(GLOBAL)

function(hba_patch_digest patch result)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${patch}")
    file(SHA256 "${patch}" digest)
    set(${result} "${digest}" PARENT_SCOPE)
endfunction()

function(hba_add_nlohmann_json)
    CPMAddPackage(
        NAME nlohmann_json
        VERSION 3.12.0
        URL "https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz"
        URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
        SYSTEM YES
        OPTIONS
            "JSON_BuildTests OFF"
            "JSON_Install OFF"
    )
endfunction()

function(hba_add_pocketfft)
    CPMAddPackage(
        NAME pocketfft_source
        URL "https://github.com/mreineck/pocketfft/archive/2b80f5e8f323e5c5f5aa8f4f579265d9c364728d.tar.gz"
        URL_HASH SHA256=32c7add122bd69bfa6d748e324a6fd4c011742c2b79cc07cb7ac27c3d8ae2e16
        DOWNLOAD_ONLY YES
    )
    add_library(hba_pocketfft INTERFACE)
    target_include_directories(hba_pocketfft SYSTEM INTERFACE "${pocketfft_source_SOURCE_DIR}")
endfunction()

# Visage's shader compiler, built at configure time for the Mac that is building, as JUCE builds juceaide: an iOS
# build cannot run a tool it has just compiled for iOS. It takes glslang and SPIRV-Cross from the pinned sources.
function(hba_visage_host_shader_compiler visage_source)
    set(build "${CMAKE_BINARY_DIR}/visage-shader-compiler-host")
    set(tool "${build}/bin/shader_compiler")
    if(NOT EXISTS "${tool}")
        message(STATUS "Building Visage's shader compiler for this Mac")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -S "${visage_source}/visage_graphics/shader_compiler" -B "${build}"
                -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_SYSROOT=macosx
                "-DFETCHCONTENT_SOURCE_DIR_GLSLANG=${glslang_source_SOURCE_DIR}"
                "-DFETCHCONTENT_SOURCE_DIR_SPIRV_CROSS=${spirv_cross_source_SOURCE_DIR}"
            OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
        cmake_host_system_information(RESULT cores QUERY NUMBER_OF_LOGICAL_CORES)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" --build "${build}" --target shader_compiler --parallel ${cores}
            OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
    endif()
    set(VISAGE_SHADER_COMPILER "${tool}" PARENT_SCOPE)
endfunction()

function(hba_add_visage)
    # Visage defines this for all its sources, so each product's own name would compile the ones that read it again. It
    # titles the child window an editor draws in, inside the host's or JUCE's own titled one, and starts that window's
    # Win32 class name, whose end is the window's address.
    set(VISAGE_APPLICATION_NAME "Human Being Audio" CACHE STRING "Visage's default window title" FORCE)
    # Override Visage's Git clone with the identical FreeType 2.14.1 commit from its upstream mirror.
    # CPM only downloads it, into the shared source cache, so a fresh build tree (every CI job) reuses it
    # instead of fetching it again. The first declaration wins, so Visage's own FetchContent_Declare is
    # ignored; Visage still configures the font engine before it calls FetchContent_MakeAvailable.
    CPMAddPackage(
        NAME freetype_source
        VERSION 2.14.1
        URL "https://github.com/freetype/freetype/archive/526ec5c47b9ebccc4754c85ac0c0cdf7c85a5e9b.tar.gz"
        URL_HASH SHA256=d24f53b60034dc5c48e90d122d432a8f04a05b9e0a98c8d8e49b4a759207ce2e
        DOWNLOAD_ONLY YES
    )
    # The shader compiler Visage builds at configure time clones glslang and SPIRV-Cross the same way, and a failed
    # clone stops configure ("Build step for glslang failed"). Pin their tags' release tarballs into the cache too.
    CPMAddPackage(
        NAME glslang_source
        VERSION 1.4.341.0
        URL "https://github.com/KhronosGroup/glslang/archive/refs/tags/vulkan-sdk-1.4.341.0.tar.gz"
        URL_HASH SHA256=18cdf7d40a39001dde842c6a1338b2c9321ac5e487139b9d52b4b9c666da3c86
        DOWNLOAD_ONLY YES
    )
    CPMAddPackage(
        NAME spirv_cross_source
        VERSION 1.4.341.0
        URL "https://github.com/KhronosGroup/SPIRV-Cross/archive/refs/tags/vulkan-sdk-1.4.341.0.tar.gz"
        URL_HASH SHA256=b2665ac9ddb65ff75a7ca2f6d410e73da443692742a1e3a5b7728ca6069a400c
        DOWNLOAD_ONLY YES
    )
    include(FetchContent)
    FetchContent_Declare(freetype SOURCE_DIR "${freetype_source_SOURCE_DIR}" EXCLUDE_FROM_ALL)
    FetchContent_Declare(glslang SOURCE_DIR "${glslang_source_SOURCE_DIR}" EXCLUDE_FROM_ALL)
    FetchContent_Declare(spirv_cross SOURCE_DIR "${spirv_cross_source_SOURCE_DIR}" EXCLUDE_FROM_ALL)
    # An emoji in a name keeps its own colours, whatever the colour of the text it is in.
    set(visage_patches "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/visage/visage-1.0.0-emoji-colours.patch")
    if(WIN32)
        include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/windows/visage.cmake")
    elseif(APPLE)
        # Keys the editor does not use reach the host (a DAW's computer keyboard), and macOS text
        # input (the press-and-hold accent picker) runs only while a text field has focus. A character the
        # embedded fonts lack is drawn in the text's colour, on iOS by the same code.
        list(APPEND visage_patches
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/macos/visage-1.0.0-macos-key-passthrough.patch"
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/macos/visage-1.0.0-macos-fallback-glyph-mask.patch")
        if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
            # Visage 1.0.0 has no iOS backend. This one is the studio's: a Metal view inside the host's UIView whose
            # fingers go to the studio's touch rules (hba/ui/touch_router.h), the system keyboard while a text field
            # takes typing, shaders compiled from source when the editor opens.
            list(APPEND visage_patches
                "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/ios/visage-1.0.0-ios.patch")
            # Visage runs its shader compiler while it builds, so that tool is built for this Mac first.
            set(visage_download DOWNLOAD_ONLY YES)
        endif()
    endif()
    # CPM names a cached source directory after its arguments and never patches an existing one again, so an
    # edited patch would keep building the old patched sources. Key the directory on the patches' contents.
    set(visage_sha256 4ad2deb0ac069c1ac070652691d7eef8ee47961748bc3859d14f49d3bd0a7335)
    set(visage_cache_key "${visage_sha256}")
    foreach(patch IN LISTS visage_patches)
        hba_patch_digest("${patch}" patch_digest)
        string(APPEND visage_cache_key ";${patch_digest}")
    endforeach()
    string(SHA1 visage_cache_key "${visage_cache_key}")
    string(SUBSTRING "${visage_cache_key}" 0 12 visage_cache_key)
    CPMAddPackage(
        NAME visage
        VERSION 1.0.0
        CUSTOM_CACHE_KEY "1.0.0-${visage_cache_key}"
        PATCHES ${visage_patches}
        URL "https://github.com/VitalAudio/visage/archive/refs/tags/v1.0.0.tar.gz"
        URL_HASH SHA256=${visage_sha256}
        SYSTEM YES
        ${visage_download}
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        hba_visage_host_shader_compiler("${visage_SOURCE_DIR}")
        add_subdirectory("${visage_SOURCE_DIR}" "${visage_BINARY_DIR}" SYSTEM)
        # As on macOS below. Xcode keeps one set of definitions for every language of a target, so these are not
        # limited to Objective-C++.
        foreach(class IN ITEMS VisageIosView VisageIosViewDelegate)
            target_compile_definitions(VisageWindowing PRIVATE "${class}=HBA_${PROJECT_NAME}_${class}")
        endforeach()
    elseif(APPLE)
        include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/VisageClasses.cmake")
        foreach(target IN ITEMS VisageWindowing VisageUi)
            foreach(class IN LISTS HBA_${target}_classes)
                target_compile_definitions(${target} PRIVATE
                    "$<$<COMPILE_LANGUAGE:OBJCXX>:${class}=HBA_${PROJECT_NAME}_${class}>")
            endforeach()
        endforeach()
    endif()
    file(READ "${visage_SOURCE_DIR}/visage_graphics/shader_compiler/CMakeLists.txt" visage_shader_compiler)
    string(REGEX MATCHALL "GIT_TAG vulkan-sdk-[0-9.]+" visage_shader_tags "${visage_shader_compiler}")
    if(NOT visage_shader_tags STREQUAL "GIT_TAG vulkan-sdk-1.4.341.0;GIT_TAG vulkan-sdk-1.4.341.0")
        message(FATAL_ERROR "Visage's shader compiler now asks for ${visage_shader_tags}: pin glslang_source and "
            "spirv_cross_source in cmake/StudioDependencies.cmake to that tag's tarballs and their SHA-256s.")
    endif()
    set(visage_SOURCE_DIR "${visage_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

function(hba_add_juce)
    # JUCE's wrappers as the studio ships them (the script says what it changes and why). It is a CMake script, not a
    # PATCHES file: CPM applies those with whichever `patch` it finds, and the one on Windows runners cannot match a
    # hunk in JUCE's CRLF sources.
    set(juce_patch "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/juce/juce-9.0.7.cmake")
    set(juce_sha256 3c05d36036cd218d4102183e202175a73560b97b083ae3b31a39e02ea012d4d9)
    # As for Visage: CPM never patches a cached source directory again, so the directory is keyed on the script.
    hba_patch_digest("${juce_patch}" juce_patch_digest)
    string(SHA1 juce_cache_key "${juce_sha256};${juce_patch_digest}")
    string(SUBSTRING "${juce_cache_key}" 0 12 juce_cache_key)
    # A build folder configured with another key still holds JUCE's own helper builds made from that directory.
    set(CMAKE_PROJECT_JUCE_INCLUDE_BEFORE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/JuceHelperBuilds.cmake")
    CPMAddPackage(
        NAME JUCE
        VERSION 9.0.7
        CUSTOM_CACHE_KEY "9.0.7-${juce_cache_key}"
        PATCH_COMMAND "${CMAKE_COMMAND}" -P "${juce_patch}"
        URL "https://github.com/juce-framework/JUCE/archive/refs/tags/9.0.7.tar.gz"
        URL_HASH SHA256=${juce_sha256}
        SYSTEM YES
    )
    file(READ "${JUCE_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp" juce_vst3_wrapper)
    string(SHA256 vst3_digest "${juce_vst3_wrapper}")
    if(NOT vst3_digest STREQUAL "36efd856b093c1177a8044ba8ffcd2caf85e8e0cf9415ee6edb4a9095a1277dc")
        message(FATAL_ERROR "Unexpected VST3 wrapper in ${JUCE_SOURCE_DIR}. Restore the pinned JUCE in a fresh CPM "
            "cache. For an intentional update, verify Program is non-automatable in the built VST3 before "
            "updating the patched wrapper digest in StudioDependencies.cmake.")
    endif()
    file(READ "${JUCE_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_AUv3.mm" juce_auv3_wrapper)
    if(NOT juce_auv3_wrapper MATCHES "midiMessages\\.clear\\(\\);[\r\n ]+{[\r\n ]+const ScopedLock sl \\(getAudioProcessor\\(\\)\\.getCallbackLock\\(\\)\\);[\r\n ]+getAudioProcessor\\(\\)\\.reset\\(\\);")
        message(FATAL_ERROR "JUCE's AUv3 wrapper in ${JUCE_SOURCE_DIR} does not reset the processor when a host resets "
            "the unit: held notes and tails would ring on through a transport stop. Run ${juce_patch} as JUCE's "
            "PATCH_COMMAND in hba_add_juce.")
    endif()
    # Release artifacts keep JUCE's whole-program LTO. CI check builds (the "ci" preset) turn it off: each LTO link
    # takes 50-90 s and only the release workflow ships what it produces.
    option(HBA_LTO "Apply juce::juce_recommended_lto_flags to Release builds" ON)
    if(NOT HBA_LTO)
        set_target_properties(juce_recommended_lto_flags PROPERTIES INTERFACE_COMPILE_OPTIONS "" INTERFACE_LINK_LIBRARIES "")
    endif()
    set(JUCE_SOURCE_DIR "${JUCE_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

# JUCE builds no CLAP of its own: clap-juce-extensions wraps a JUCE plug-in as one (clap_juce_extensions_plugin). Its
# archive leaves out CLAP and its helpers, git submodules it pins in clap-libs/, so each is pinned here (the helpers at
# the wrapper's commit, CLAP at its newest release, which only adds to the API) and copied there when CPM unpacks the
# wrapper.
function(hba_add_clap_juce_extensions)
    set(clap_sha256 7e054f79b865752e217165485aa00adfed2b075bb8ec99bac82596d19cf46a3b)
    set(clap_helpers_sha256 e902dd65e6b3996c656ece9dfb09e57d7cc28b118ba482cbdf61a1dbdf27abbf)
    set(clap_juce_sha256 f3c333524ef915401876b51aa5161b8f8371cdd7864798a711edb71e38d5c205)
    CPMAddPackage(
        NAME clap_source
        VERSION 1.2.11
        URL "https://github.com/free-audio/clap/archive/e0657772aac32bb40ab383d9bc2e342ee77aab6a.tar.gz"
        URL_HASH SHA256=${clap_sha256}
        DOWNLOAD_ONLY YES
    )
    CPMAddPackage(
        NAME clap_helpers_source
        URL "https://github.com/free-audio/clap-helpers/archive/a380c978f429103e08afc1d17e9efbf3e3c96ee2.tar.gz"
        URL_HASH SHA256=${clap_helpers_sha256}
        DOWNLOAD_ONLY YES
    )
    set(clap_juce_patches
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/juce/clap-juce-extensions-text-to-value-utf8.cmake"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/juce/clap-juce-extensions-callback-lock-and-tail.cmake"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/juce/clap-juce-extensions-state.cmake")
    # CPM never fills or patches a cached source directory again, so the wrapper's is keyed on all three archives and
    # the patches.
    set(clap_juce_cache_key "${clap_juce_sha256};${clap_sha256};${clap_helpers_sha256}")
    set(clap_juce_patch_steps "")
    foreach(patch IN LISTS clap_juce_patches)
        hba_patch_digest("${patch}" digest)
        string(APPEND clap_juce_cache_key ";${digest}")
        list(APPEND clap_juce_patch_steps COMMAND "${CMAKE_COMMAND}" -P "${patch}")
    endforeach()
    string(SHA1 clap_juce_cache_key "${clap_juce_cache_key}")
    string(SUBSTRING "${clap_juce_cache_key}" 0 12 clap_juce_cache_key)
    CPMAddPackage(
        NAME clap-juce-extensions
        CUSTOM_CACHE_KEY "${clap_juce_cache_key}"
        URL "https://github.com/free-audio/clap-juce-extensions/archive/6da5b6dc5b3c342c99409410c2251c3f95a0b761.tar.gz"
        URL_HASH SHA256=${clap_juce_sha256}
        PATCH_COMMAND "${CMAKE_COMMAND}" -E copy_directory "${clap_source_SOURCE_DIR}" clap-libs/clap
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${clap_helpers_source_SOURCE_DIR}" clap-libs/clap-helpers
            ${clap_juce_patch_steps}
        EXCLUDE_FROM_ALL YES
        SYSTEM YES
    )
    # A CPM cache hit never runs PATCH_COMMAND. Verify the complete result of all patches on the pinned archive.
    set(wrapper "${clap-juce-extensions_SOURCE_DIR}/src/wrapper/clap-juce-wrapper.cpp")
    file(SHA256 "${wrapper}" wrapper_digest)
    if(NOT wrapper_digest STREQUAL "426a39e013df0f73dead40d5e9b0fa1870b0847051892d2977b52af89111700d")
        message(FATAL_ERROR "Unexpected CLAP source at ${wrapper}. Restore the pinned package in a fresh CPM cache. "
            "For an intentional update, verify the callback lock in both process paths, session streams, tail saturation and UTF-8 "
            "conversion before updating the patched wrapper digest in StudioDependencies.cmake.")
    endif()
endfunction()

function(hba_add_mts_esp)
    # ODDSound MTS-ESP Client (0BSD licence, verified against LICENSE at this commit).
    CPMAddPackage(
        NAME mts_esp_source
        URL "https://github.com/ODDSound/MTS-ESP/archive/f214739b8832e7f297cb9970d0c0efbf783f1462.tar.gz"
        URL_HASH SHA256=216914517b235b8c8dc3d70784bd4645f71373800a044d77745a9c95e10fe5a4
        DOWNLOAD_ONLY YES
    )
    if(NOT TARGET hba_mts_esp_client)
        add_library(hba_mts_esp_client STATIC "${mts_esp_source_SOURCE_DIR}/Client/libMTSClient.cpp")
        target_include_directories(hba_mts_esp_client SYSTEM PUBLIC "${mts_esp_source_SOURCE_DIR}/Client")
        target_compile_features(hba_mts_esp_client PUBLIC cxx_std_20)
        if(NOT WIN32)
            target_link_libraries(hba_mts_esp_client PUBLIC ${CMAKE_DL_LIBS})
        endif()
    endif()
endfunction()

function(hba_add_catch2)
    CPMAddPackage(
        NAME Catch2
        VERSION 3.16.1
        URL "https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz"
        URL_HASH SHA256=d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d
        SYSTEM YES
    )
    # Every test program links Catch2, and no plug-in, app or renderer does. On a Mac its main thread gets the 1 MB
    # Windows gives it, so a test whose locals overflow there fails here first. A sanitizer's frames need more.
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND NOT "${CMAKE_CXX_FLAGS} ${CMAKE_EXE_LINKER_FLAGS}" MATCHES "-fsanitize=")
        target_link_options(Catch2 INTERFACE "LINKER:-stack_size,0x100000")
    endif()
    set(Catch2_SOURCE_DIR "${Catch2_SOURCE_DIR}" PARENT_SCOPE)
endfunction()
