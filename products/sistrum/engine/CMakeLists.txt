add_library(ss_engine STATIC
    include/ss/engine.h
    src/cymbal_plate.h
    src/engine.cpp
    src/groove_runtime.h
    src/metallic_matrix.h
    src/shaker_engine.h
    src/tone_bus.h)

target_include_directories(ss_engine PUBLIC include)
target_compile_features(ss_engine PUBLIC cxx_std_20)
target_link_libraries(ss_engine PUBLIC ss_core hba_dsp PRIVATE ss_warnings)
hba_require_nonblocking(ss_engine)
