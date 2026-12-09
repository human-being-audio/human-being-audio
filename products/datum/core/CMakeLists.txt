add_library(dt_core STATIC
    include/dt/hit.h
    include/dt/kick.h
    include/dt/modulation.h
    include/dt/modulators.h
    include/dt/nonblocking.h
    include/dt/param_help.h
    include/dt/params.h
    include/dt/patch.h
    include/dt/pattern.h
    include/dt/preset.h
    include/dt/shaper.h
    include/dt/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(dt_core PUBLIC include)
target_compile_features(dt_core PUBLIC cxx_std_20)
target_link_libraries(dt_core PUBLIC hba_dsp hba_core nlohmann_json::nlohmann_json PRIVATE dt_warnings)
