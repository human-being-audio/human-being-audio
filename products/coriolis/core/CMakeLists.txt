add_library(co_core STATIC
    include/co/field_law.h
    include/co/modulation.h
    include/co/modulators.h
    include/co/nonblocking.h
    include/co/param_help.h
    include/co/params.h
    include/co/preset.h
    include/co/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(co_core PUBLIC include)
target_compile_features(co_core PUBLIC cxx_std_20)
target_link_libraries(co_core PUBLIC hba_core hba_dsp PRIVATE co_warnings)
