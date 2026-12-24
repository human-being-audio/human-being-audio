add_library(sk_engine STATIC
    include/sk/engine.h
    src/engine.cpp)

target_include_directories(sk_engine
    PUBLIC include
    PRIVATE src)
target_compile_features(sk_engine PUBLIC cxx_std_20)
target_link_libraries(sk_engine PUBLIC sk_core hba_dsp PRIVATE sk_warnings)
hba_require_nonblocking(sk_engine)

add_library(sk_engine_internal INTERFACE)
target_include_directories(sk_engine_internal INTERFACE src)
target_link_libraries(sk_engine_internal INTERFACE sk_engine)
