add_library(hl_core STATIC
    include/hl/filter_law.h
    include/hl/modulation.h
    include/hl/nonblocking.h
    include/hl/param_help.h
    include/hl/params.h
    include/hl/preset.h
    include/hl/shaper_law.h
    include/hl/telemetry.h
    include/hl/wavetables.h
    src/params.cpp
    src/preset.cpp
    src/wavetables.cpp)

target_include_directories(hl_core PUBLIC include)
target_compile_features(hl_core PUBLIC cxx_std_20)
target_link_libraries(hl_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json hl_warnings)
