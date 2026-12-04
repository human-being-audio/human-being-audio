add_library(cd_engine STATIC
    include/cd/field_bus.h
    include/cd/engine.h
    src/engine.cpp)

target_include_directories(cd_engine PUBLIC include)
target_compile_features(cd_engine PUBLIC cxx_std_20)
target_link_libraries(cd_engine PUBLIC cd_core hba_dsp PRIVATE cd_warnings)
hba_require_nonblocking(cd_engine)
