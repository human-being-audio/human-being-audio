add_library(st_engine STATIC
    include/st/ear.h
    include/st/engine.h
    include/st/wire.h
    src/ear.cpp
    src/engine.cpp)
target_include_directories(st_engine PUBLIC include PRIVATE src)
target_compile_features(st_engine PUBLIC cxx_std_20)
target_link_libraries(st_engine PUBLIC st_core hba_dsp PRIVATE st_warnings)
hba_require_nonblocking(st_engine)
