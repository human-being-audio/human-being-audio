add_library(xd_core STATIC
    include/xd/circuit.h
    include/xd/modulation.h
    include/xd/modulators.h
    include/xd/param_help.h
    include/xd/params.h
    include/xd/preset.h
    include/xd/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)
target_include_directories(xd_core PUBLIC include)
target_compile_features(xd_core PUBLIC cxx_std_20)
target_link_libraries(xd_core PUBLIC hba_dsp hba_core PRIVATE xd_warnings)
