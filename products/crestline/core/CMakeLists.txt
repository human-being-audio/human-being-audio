add_library(cr_core STATIC
    include/cr/crest.h
    include/cr/modulation.h
    include/cr/modulators.h
    include/cr/nonblocking.h
    include/cr/param_help.h
    include/cr/params.h
    include/cr/preset.h
    include/cr/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(cr_core PUBLIC include)
target_compile_features(cr_core PUBLIC cxx_std_20)
target_link_libraries(cr_core PUBLIC hba_core hba_dsp PRIVATE cr_warnings)
