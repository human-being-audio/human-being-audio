add_library(vt_core STATIC
    include/vt/formant_law.h
    include/vt/modulation.h
    include/vt/param_help.h
    include/vt/params.h
    include/vt/preset.h
    include/vt/resonator_law.h
    include/vt/telemetry.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(vt_core PUBLIC include)
target_compile_features(vt_core PUBLIC cxx_std_20)
target_link_libraries(vt_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json vt_warnings)
