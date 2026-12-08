add_library(hl_engine STATIC
    include/hl/engine.h
    src/engine.cpp
    src/halide_filter.h
    src/space.h)

target_include_directories(hl_engine PUBLIC include)
target_compile_features(hl_engine PUBLIC cxx_std_20)
target_link_libraries(hl_engine PUBLIC hl_core hba_dsp PRIVATE hl_warnings)
hba_require_nonblocking(hl_engine)
