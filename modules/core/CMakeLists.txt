if(NOT TARGET hba_core)
    add_library(hba_core INTERFACE)
    target_compile_features(hba_core INTERFACE cxx_std_20)
    target_include_directories(hba_core INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_link_libraries(hba_core INTERFACE hba_dsp nlohmann_json::nlohmann_json)
endif()

# What products' tests share and no plug-in ships.
if(NOT TARGET hba_core_testing)
    add_library(hba_core_testing INTERFACE)
    target_include_directories(hba_core_testing INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/testing/include")
    target_link_libraries(hba_core_testing INTERFACE hba_core)
endif()

# Only the test executables that count allocations replace global new and delete.
if(NOT TARGET hba_allocation_probe)
    add_library(hba_allocation_probe INTERFACE)
    target_sources(hba_allocation_probe INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/testing/allocations.cpp")
    target_link_libraries(hba_allocation_probe INTERFACE hba_core_testing)
endif()
