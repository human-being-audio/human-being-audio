add_library(ct_engine STATIC
    include/ct/engine.h
    src/chamber.h
    src/engine.cpp
    src/formant_filter.h
    src/modal_body.h
    src/waveguide.h)

target_include_directories(ct_engine PUBLIC include)
target_compile_features(ct_engine PUBLIC cxx_std_20)
target_link_libraries(ct_engine PUBLIC ct_core hba_dsp PRIVATE ct_warnings)
hba_require_nonblocking(ct_engine)
