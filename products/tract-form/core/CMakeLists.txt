add_library(tf_core STATIC
    include/tf/beat_lock.h
    include/tf/curve.h
    include/tf/feel.h
    include/tf/filter_law.h
    include/tf/fold_law.h
    include/tf/modulation.h
    include/tf/modulators.h
    include/tf/param_help.h
    include/tf/params.h
    include/tf/preset.h
    include/tf/renamed.h
    include/tf/sculpt_law.h
    include/tf/staging.h
    include/tf/sub_law.h
    include/tf/vocal_tract_law.h
    include/tf/voice_law.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)
target_include_directories(tf_core PUBLIC include)
target_compile_features(tf_core PUBLIC cxx_std_20)
target_link_libraries(tf_core PUBLIC hba_dsp hba_core PRIVATE tf_warnings)
