add_library(vt_engine STATIC
    include/vt/engine.h
    src/chamber.h
    src/engine.cpp
    src/formant_filter.h
    src/modal_body.h
    src/waveguide.h)

target_include_directories(vt_engine PUBLIC include)
target_compile_features(vt_engine PUBLIC cxx_std_20)
target_link_libraries(vt_engine PUBLIC vt_core hba_dsp PRIVATE vt_warnings)
hba_require_nonblocking(vt_engine)
