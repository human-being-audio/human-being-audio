cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/VisageClasses.cmake")
execute_process(COMMAND /usr/bin/otool -v -s __TEXT __objc_classname "${binary}"
    OUTPUT_VARIABLE classes COMMAND_ERROR_IS_FATAL ANY)
hba_check_visage_classes("${product}" "${classes}")
