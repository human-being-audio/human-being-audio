add_library(ap_core STATIC
    include/ap/modulation.h
    include/ap/modulators.h
    include/ap/nonblocking.h
    include/ap/param_help.h
    include/ap/params.h
    include/ap/preset.h
    include/ap/renamed.h
    include/ap/space.h
    include/ap/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(ap_core PUBLIC include)
target_compile_features(ap_core PUBLIC cxx_std_20)
target_link_libraries(ap_core PUBLIC hba_core hba_dsp PRIVATE ap_warnings)
