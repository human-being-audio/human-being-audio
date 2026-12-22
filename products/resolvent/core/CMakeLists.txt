add_library(cn_core STATIC
    include/cn/dsp_law.h
    include/cn/modulation.h
    include/cn/modulators.h
    include/cn/param_help.h
    include/cn/params.h
    include/cn/preset.h
    include/cn/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(cn_core PUBLIC include)
target_compile_features(cn_core PUBLIC cxx_std_20)
target_link_libraries(cn_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json cn_warnings)
