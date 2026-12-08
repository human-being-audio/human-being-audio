add_library(rc_engine STATIC
    include/rc/engine.h
    src/capture_ring.h
    src/engine.cpp
    src/space_stage.h
    src/transient_kit.h)

target_include_directories(rc_engine PUBLIC include PRIVATE src)
target_compile_features(rc_engine PUBLIC cxx_std_20)
target_link_libraries(rc_engine PUBLIC rc_core PRIVATE rc_warnings)
hba_require_nonblocking(rc_engine)

add_library(rc_engine_internal INTERFACE)
target_link_libraries(rc_engine_internal INTERFACE rc_engine)
target_include_directories(rc_engine_internal INTERFACE src)
