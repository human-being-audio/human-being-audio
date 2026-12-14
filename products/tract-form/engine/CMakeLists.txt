add_library(tf_engine STATIC
    include/tf/engine.h
    src/oscillator.h
    src/pattern.h
    src/listener.h
    src/engine.cpp)

target_include_directories(tf_engine PUBLIC include)
target_compile_features(tf_engine PUBLIC cxx_std_20)
target_link_libraries(tf_engine PUBLIC tf_core hba_dsp PRIVATE tf_warnings)
hba_require_nonblocking(tf_engine)
