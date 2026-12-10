add_library(ct_core STATIC
    include/ct/formant_law.h
    include/ct/modulation.h
    include/ct/nonblocking.h
    include/ct/param_help.h
    include/ct/params.h
    include/ct/preset.h
    include/ct/resonator_law.h
    include/ct/telemetry.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(ct_core PUBLIC include)
target_compile_features(ct_core PUBLIC cxx_std_20)
target_link_libraries(ct_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json ct_warnings)
