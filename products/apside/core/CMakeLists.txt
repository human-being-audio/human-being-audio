add_library(aps_core STATIC
    include/aps/filter_law.h
    include/aps/jawari_neural_weights.h
    include/aps/limit_cycle_bank.h
    include/aps/modulation.h
    include/aps/param_help.h
    include/aps/params.h
    include/aps/preset.h
    include/aps/telemetry.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(aps_core PUBLIC include)
target_compile_features(aps_core PUBLIC cxx_std_20)
target_link_libraries(aps_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json aps_warnings)
