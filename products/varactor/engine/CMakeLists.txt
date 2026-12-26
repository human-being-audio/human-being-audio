add_library(vr_engine STATIC
    include/vr/engine.h
    include/vr/osc_picture.h
    src/acid_filter.h
    src/engine.cpp
    src/osc_picture.cpp
    src/oscillator.h
    src/sequencer_runtime.h
    src/space_fx.h
    src/vactrol_lpg.h
    src/wavefolder.h)

target_include_directories(vr_engine PUBLIC include)
target_compile_features(vr_engine PUBLIC cxx_std_20)
target_link_libraries(vr_engine PUBLIC vr_core hba_dsp PRIVATE vr_warnings)
hba_require_nonblocking(vr_engine)
