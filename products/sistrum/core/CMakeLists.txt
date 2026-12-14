add_library(ss_core STATIC
    include/ss/dsp_law.h
    include/ss/groove.h
    include/ss/modulation.h
    include/ss/param_help.h
    include/ss/params.h
    include/ss/preset.h
    include/ss/telemetry.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(ss_core PUBLIC include)
target_compile_features(ss_core PUBLIC cxx_std_20)
target_link_libraries(ss_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json ss_warnings)
