# What the host needs no JUCE for, so the modules suite tests it on its own: saving and filing the player's presets,
# the render thread that keeps only the newest request, the CPU figure, the peak meter and the bypassed effect's dry
# delay.
if(NOT TARGET hba_host_core)
    add_library(hba_host_core INTERFACE)
    target_include_directories(hba_host_core INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_features(hba_host_core INTERFACE cxx_std_20)
    target_link_libraries(hba_host_core INTERFACE hba_core)
endif()
