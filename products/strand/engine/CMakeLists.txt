add_library(sn_engine STATIC
    include/sn/engine.h
    src/oscillator.h
    src/arpeggiator.h
    src/engine.cpp)

target_include_directories(sn_engine PUBLIC include)
target_compile_features(sn_engine PUBLIC cxx_std_20)
target_link_libraries(sn_engine PUBLIC sn_core hba_dsp PRIVATE sn_warnings)
hba_require_nonblocking(sn_engine)
