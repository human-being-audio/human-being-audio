add_library(lc_core STATIC
    include/lc/bar_history.h
    include/lc/legacy.h
    include/lc/modulation.h
    include/lc/modulators.h
    include/lc/param_help.h
    include/lc/params.h
    include/lc/preset.h
    include/lc/renamed.h
    include/lc/slice_envelope.h
    include/lc/telemetry.h
    src/legacy.cpp
    src/modulation.cpp
    src/modulators.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(lc_core PUBLIC include)
target_compile_features(lc_core PUBLIC cxx_std_20)
target_link_libraries(lc_core PUBLIC hba_dsp hba_core PRIVATE lc_warnings)
hba_require_nonblocking(lc_core)
