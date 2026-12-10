add_library(rm_engine STATIC
    include/rm/engine.h
    src/engine.cpp
    src/space.h
    src/tape_head.h
    src/tone_stage.h)

target_include_directories(rm_engine PUBLIC include PRIVATE src)
target_compile_features(rm_engine PUBLIC cxx_std_20)
target_link_libraries(rm_engine PUBLIC rm_core PRIVATE rm_warnings)
hba_require_nonblocking(rm_engine)

add_library(rm_engine_internal INTERFACE)
target_link_libraries(rm_engine_internal INTERFACE rm_engine)
target_include_directories(rm_engine_internal INTERFACE src)
