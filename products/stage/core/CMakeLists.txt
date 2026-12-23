add_library(st_core STATIC
    include/st/heard.h
    include/st/modulation.h
    include/st/modulators.h
    include/st/param_help.h
    include/st/params.h
    include/st/preset.h
    include/st/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)
target_include_directories(st_core PUBLIC include)
target_compile_features(st_core PUBLIC cxx_std_20)
target_link_libraries(st_core PUBLIC hba_dsp hba_core PRIVATE st_warnings)
