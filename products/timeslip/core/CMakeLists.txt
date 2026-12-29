add_library(tl_core STATIC
    include/tl/modulation.h
    include/tl/modulators.h
    include/tl/param_help.h
    include/tl/params.h
    include/tl/preset.h
    include/tl/shape_banks.h
    include/tl/splice.h
    include/tl/traces.h
    include/tl/telemetry.h
    include/tl/timeslip_math.h
    include/tl/wet_tone.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp
    src/shape_banks.cpp
    src/timeslip_math.cpp)
target_include_directories(tl_core PUBLIC include)
target_compile_features(tl_core PUBLIC cxx_std_20)
target_link_libraries(tl_core PUBLIC hba_dsp hba_core PRIVATE tl_warnings)
hba_require_nonblocking(tl_core)
