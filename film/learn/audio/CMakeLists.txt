# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
cmake_minimum_required(VERSION 3.25)
project(LearnAudio LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(FILM "${CMAKE_CURRENT_SOURCE_DIR}/../..")
include("${FILM}/../cmake/StudioHelpers.cmake")
hba_enable_ccache()
add_subdirectory("${FILM}/music" music)
foreach(product cutline hitglide torus-glide hba-g96 nitride kymogram vitrelith
                backplane phase-weld resolvent orbit-tension peak-mantle diptych pole-field prism-vein sendust)
    add_subdirectory("${FILM}/../products/${product}" ${product} EXCLUDE_FROM_ALL)
endforeach()
add_executable(print-instrument "${FILM}/series/instruments/engine.cpp")
target_link_libraries(print-instrument PRIVATE dt_engine sb_engine cl_engine rc_engine tf_engine ln_engine tg_engine
                      ts_engine hl_engine vn_engine vt_engine vl_engine nlohmann_json::nlohmann_json)
add_executable(insert "${FILM}/series/effects/insert.cpp")
target_link_libraries(insert PRIVATE bn_engine cd_engine cn_engine co_engine cr_engine dp_engine pf_engine pv_engine
                      rm_engine nlohmann_json::nlohmann_json)
add_executable(weld-bench "${FILM}/phase-weld/bench.cpp")
target_link_libraries(weld-bench PRIVATE cd_engine nlohmann_json::nlohmann_json)
add_executable(rack-bench "${FILM}/backplane/rack_bench.cpp")
target_link_libraries(rack-bench PRIVATE bn_engine nlohmann_json::nlohmann_json)

# The five hosts compiled and not linked, so CI sees an engine's changed interface without building 23 engines.
add_library(film-hosts OBJECT EXCLUDE_FROM_ALL "${FILM}/music/perform.cpp" "${FILM}/series/instruments/engine.cpp"
            "${FILM}/series/effects/insert.cpp" "${FILM}/phase-weld/bench.cpp"
            "${FILM}/backplane/rack_bench.cpp")
target_link_libraries(film-hosts PRIVATE $<TARGET_PROPERTY:perform,LINK_LIBRARIES>
                      $<TARGET_PROPERTY:print-instrument,LINK_LIBRARIES> $<TARGET_PROPERTY:insert,LINK_LIBRARIES>
                      $<TARGET_PROPERTY:weld-bench,LINK_LIBRARIES>
                      $<TARGET_PROPERTY:rack-bench,LINK_LIBRARIES>)
