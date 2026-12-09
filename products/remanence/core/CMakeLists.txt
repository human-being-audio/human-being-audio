add_library(rm_core STATIC
    include/rm/modulation.h
    include/rm/modulators.h
    include/rm/nonblocking.h
    include/rm/param_help.h
    include/rm/params.h
    include/rm/preset.h
    include/rm/tape.h
    include/rm/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(rm_core PUBLIC include)
target_compile_features(rm_core PUBLIC cxx_std_20)
target_link_libraries(rm_core PUBLIC hba_core hba_dsp PRIVATE rm_warnings)
