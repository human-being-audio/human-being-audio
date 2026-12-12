# The Objective-C runtime registers class names across all plug-ins in the host, including stripped bundles.
execute_process(COMMAND /usr/bin/otool -v -s __TEXT __objc_classname "${binary}"
    OUTPUT_VARIABLE classes COMMAND_ERROR_IS_FATAL ANY)
if(NOT classes MATCHES "HBA_${product}_VisageAppView[\r\n]" OR
   classes MATCHES "[ \t](Visage[A-Za-z]+|PopupMenuTarget)[\r\n]")
    message(FATAL_ERROR "${binary} shares its macOS editor classes with other plug-ins. "
        "Prefix every Visage Objective-C class for ${product} in hba_add_visage.")
endif()
