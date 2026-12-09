add_library(cd_core STATIC
    include/cd/curve.h
    include/cd/dsp_law.h
    include/cd/modulation.h
    include/cd/modulators.h
    include/cd/nonblocking.h
    include/cd/param_help.h
    include/cd/params.h
    include/cd/preset.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(cd_core PUBLIC include)
target_compile_features(cd_core PUBLIC cxx_std_20)
target_link_libraries(cd_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json cd_warnings)
