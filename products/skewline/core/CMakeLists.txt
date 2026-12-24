add_library(sk_core STATIC
    include/sk/giant_fft.h
    include/sk/modulation.h
    include/sk/modulators.h
    include/sk/param_help.h
    include/sk/params.h
    include/sk/transform_settings.h
    include/sk/wet_tone.h
    include/sk/preset.h
    include/sk/telemetry.h
    src/giant_fft.cpp
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)
target_include_directories(sk_core PUBLIC include)
target_compile_features(sk_core PUBLIC cxx_std_20)
target_link_libraries(sk_core PUBLIC hba_dsp hba_core PRIVATE sk_warnings)
hba_require_nonblocking(sk_core)
