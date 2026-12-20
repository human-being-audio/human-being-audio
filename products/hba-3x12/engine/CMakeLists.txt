add_library(hx_engine STATIC
    include/hx/engine.h
    src/oscillator.h
    src/arpeggiator.h
    src/engine.cpp)

target_include_directories(hx_engine PUBLIC include)
target_compile_features(hx_engine PUBLIC cxx_std_20)
target_link_libraries(hx_engine PUBLIC hx_core hba_dsp PRIVATE hx_warnings)
hba_require_nonblocking(hx_engine)
