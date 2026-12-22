add_library(dt_engine STATIC
    include/dt/engine.h
    include/dt/hit_render.h
    src/body_shaper.h
    src/engine.cpp
    src/hit_render.cpp)

target_include_directories(dt_engine PUBLIC include)
target_compile_features(dt_engine PUBLIC cxx_std_20)
target_link_libraries(dt_engine PUBLIC dt_core hba_dsp PRIVATE dt_warnings)
hba_require_nonblocking(dt_engine)

# The engine's own classes, for the truth tests that probe them.
add_library(dt_engine_internal INTERFACE)
target_include_directories(dt_engine_internal INTERFACE src)
target_link_libraries(dt_engine_internal INTERFACE dt_engine)
