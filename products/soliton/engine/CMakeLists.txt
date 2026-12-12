add_library(so_engine STATIC
    include/so/engine.h
    src/oscillator.h
    src/engine.cpp)

target_include_directories(so_engine PUBLIC include)
target_compile_features(so_engine PUBLIC cxx_std_20)
target_link_libraries(so_engine PUBLIC so_core hba_dsp PRIVATE so_warnings)
hba_require_nonblocking(so_engine)
