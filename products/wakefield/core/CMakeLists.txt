add_library(wk_core STATIC
    include/wk/modulation.h
    include/wk/modulators.h
    include/wk/param_help.h
    include/wk/params.h
    include/wk/preset.h
    include/wk/telemetry.h
    include/wk/wavefield_math.h
    include/wk/wet_tone.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)
target_include_directories(wk_core PUBLIC include)
target_compile_features(wk_core PUBLIC cxx_std_20)
target_link_libraries(wk_core PUBLIC hba_dsp hba_core PRIVATE wk_warnings)
hba_require_nonblocking(wk_core)
