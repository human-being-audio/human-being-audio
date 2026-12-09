add_library(pv_core STATIC
    include/pv/chords.h
    include/pv/modulation.h
    include/pv/modulators.h
    include/pv/nonblocking.h
    include/pv/param_help.h
    include/pv/params.h
    include/pv/preset.h
    include/pv/renamed.h
    include/pv/resonator.h
    include/pv/telemetry.h
    src/chords.cpp
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp
    src/resonator.cpp)

target_include_directories(pv_core PUBLIC include)
target_compile_features(pv_core PUBLIC cxx_std_20)
target_link_libraries(pv_core PUBLIC hba_dsp hba_core PRIVATE pv_warnings)
