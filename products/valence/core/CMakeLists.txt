add_library(vl_core STATIC
    include/vl/envelope.h
    include/vl/filters.h
    include/vl/nonblocking.h
    include/vl/params.h
    include/vl/preset.h
    include/vl/route_map.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(vl_core PUBLIC include)
target_compile_features(vl_core PUBLIC cxx_std_20)
target_link_libraries(vl_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json vl_warnings)
