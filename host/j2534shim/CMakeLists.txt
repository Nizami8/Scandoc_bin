# host/j2534shim -- MITM PassThru shim: грузит настоящую вендорскую J2534
# DLL и прозрачно логирует/пробрасывает все вызовы (см. shim_internal.h).

set(VCI_J2534SHIM_SOURCES
    src/shim_load.c
    src/shim_main.c
    src/shim_wrappers.c
)

add_library(j2534shim SHARED ${VCI_J2534SHIM_SOURCES})
target_include_directories(j2534shim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(j2534shim PRIVATE vci_common)
set_target_properties(j2534shim PROPERTIES
    OUTPUT_NAME "j2534shim"
    PREFIX ""
)

if(WIN32)
    target_sources(j2534shim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/j2534shim_export.def)
    set_target_properties(j2534shim PROPERTIES SUFFIX ".dll")
endif()

install(TARGETS j2534shim LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
