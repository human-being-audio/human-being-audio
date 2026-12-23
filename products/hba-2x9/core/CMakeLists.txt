add_library(vl_core STATIC
    include/vl/envelope.h
    include/vl/filters.h
    include/vl/mix_law.h
    include/vl/param_help.h
    include/vl/params.h
    include/vl/preset.h
    include/vl/renamed.h
    include/vl/user_wav.h
    src/params.cpp
    src/preset.cpp
    src/user_wav.cpp)

target_include_directories(vl_core PUBLIC include)
target_compile_features(vl_core PUBLIC cxx_std_20)
target_link_libraries(vl_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json vl_warnings)
