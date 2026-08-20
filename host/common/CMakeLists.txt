# host/common -- статическая библиотека с общим кодом для j2534dll и j2534shim:
# кодек VCI-Link, конфигурация, трассировка, платформенный слой, транспорт.

set(VCI_COMMON_SOURCES
    src/vci_config.c
    src/vci_link.c
    src/vci_platform.c
    src/vci_symbols.c
    src/vci_trace.c
)

if(WIN32)
    list(APPEND VCI_COMMON_SOURCES src/vci_transport_win.c)
else()
    list(APPEND VCI_COMMON_SOURCES src/vci_transport_posix.c)
endif()

add_library(vci_common STATIC ${VCI_COMMON_SOURCES})
target_include_directories(vci_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
set_target_properties(vci_common PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(WIN32)
    target_link_libraries(vci_common PUBLIC ws2_32)
else()
    target_compile_definitions(vci_common PUBLIC _GNU_SOURCE)
    find_package(Threads REQUIRED)
    target_link_libraries(vci_common PUBLIC Threads::Threads)
endif()
