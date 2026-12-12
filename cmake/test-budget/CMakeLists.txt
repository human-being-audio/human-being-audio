# A test may run for the seconds the test presets give every test (cmake/native-presets.json); the tests
# allowance.json names may run for their own. hba_product_tests adds this directory last, so its include runs after
# every one of the product's tests is defined, those Catch discovers when CTest starts included. CTest passes over a
# name the build does not define, so one list serves the engine, RealtimeSanitizer and full builds.
get_filename_component(_hba_product "${PROJECT_SOURCE_DIR}" NAME)
set(_hba_allowance "${CMAKE_CURRENT_LIST_DIR}/allowance.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_hba_allowance}")
file(READ "${_hba_allowance}" _hba_json)
string(JSON _hba_count LENGTH "${_hba_json}" allowance)
set(_hba_lines "")
if(_hba_count GREATER 0)
    math(EXPR _hba_last "${_hba_count} - 1")
    foreach(_hba_index RANGE ${_hba_last})
        string(JSON _hba_entry_product GET "${_hba_json}" allowance ${_hba_index} product)
        if(_hba_entry_product STREQUAL _hba_product)
            string(JSON _hba_test GET "${_hba_json}" allowance ${_hba_index} test)
            string(JSON _hba_seconds GET "${_hba_json}" allowance ${_hba_index} seconds)
            string(APPEND _hba_lines "set_tests_properties([==[${_hba_test}]==] PROPERTIES TIMEOUT ${_hba_seconds})\n")
        endif()
    endforeach()
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/allowance.cmake" "${_hba_lines}")
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${CMAKE_CURRENT_BINARY_DIR}/allowance.cmake")
