add_library(so_core STATIC
    include/so/echo.h
    include/so/image.h
    include/so/modulation.h
    include/so/param_help.h
    include/so/params.h
    include/so/spectrum.h
    include/so/preset.h
    include/so/telemetry.h
    src/image.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(so_core PUBLIC include)
target_compile_features(so_core PUBLIC cxx_std_20)
target_link_libraries(so_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json so_warnings)
