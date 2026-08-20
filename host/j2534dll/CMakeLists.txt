# host/j2534dll -- SAE J2534-1 (v04.04) PassThru shared library.

set(VCI_J2534DLL_SOURCES
    src/dll_main.c
    src/globals.c
    src/j2534_api.c
    src/j2534_ext_stub.c
    src/last_error.c
    src/rpc.c
    src/rxqueue.c
)

add_library(j2534dll SHARED ${VCI_J2534DLL_SOURCES})
target_include_directories(j2534dll PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(j2534dll PRIVATE vci_common)
set_target_properties(j2534dll PROPERTIES
    OUTPUT_NAME "j2534dll"
    PREFIX ""
)

if(WIN32)
    target_sources(j2534dll PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/j2534_export.def)
    set_target_properties(j2534dll PROPERTIES SUFFIX ".dll")
endif()

install(TARGETS j2534dll LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
