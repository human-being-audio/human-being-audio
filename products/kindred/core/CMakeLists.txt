hba_add_pocketfft()
add_library(kd_core STATIC
    src/features.cpp
    src/kit.cpp
    src/motion.cpp
    src/layout.cpp
    src/search.cpp
    src/network.cpp
    src/variety.cpp
    src/model.cpp
    src/preset.cpp)
target_include_directories(kd_core PUBLIC include)
target_compile_features(kd_core PUBLIC cxx_std_20)
target_link_libraries(kd_core PUBLIC hba_core PRIVATE hba_pocketfft kd_warnings)

file(SHA256 "${PROJECT_SOURCE_DIR}/models/Kindred.kdm" KD_MODEL_SHA256)
if(NOT KD_MODEL_SHA256 STREQUAL "8a21c8b7e09faf8a724fc6e3d2a520910f222306b4d08b12a4ba3f9322a30273")
    message(FATAL_ERROR "Kindred model differs from the checked 48 kHz weights")
endif()
if(APPLE)
    target_link_libraries(kd_core PRIVATE "-framework Accelerate")
endif()
