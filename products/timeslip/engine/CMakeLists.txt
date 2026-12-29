add_library(tl_engine STATIC
    include/tl/engine.h
    include/tl/tape_hits.h
    include/tl/tape_pitch.h
    include/tl/tape_traces.h
    src/grain_match.cpp
    src/engine.cpp)

target_include_directories(tl_engine
    PUBLIC include
    PRIVATE src)
target_compile_features(tl_engine PUBLIC cxx_std_20)
target_link_libraries(tl_engine PUBLIC tl_core hba_dsp PRIVATE tl_warnings)
hba_require_nonblocking(tl_engine)

add_library(tl_engine_internal INTERFACE)
target_include_directories(tl_engine_internal INTERFACE src)
target_link_libraries(tl_engine_internal INTERFACE tl_engine)
