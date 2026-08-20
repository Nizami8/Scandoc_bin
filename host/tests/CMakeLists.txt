# host/tests -- C-юнит-тесты кодека VCI-Link и конфигурации.

add_executable(test_vci_link test_vci_link.c)
target_link_libraries(test_vci_link PRIVATE vci_common)
target_include_directories(test_vci_link PRIVATE ${CMAKE_SOURCE_DIR}/common/include)

add_executable(test_vci_config test_vci_config.c)
target_link_libraries(test_vci_config PRIVATE vci_common)
target_include_directories(test_vci_config PRIVATE ${CMAKE_SOURCE_DIR}/common/include)

add_test(NAME vci_link   COMMAND test_vci_link)
add_test(NAME vci_config COMMAND test_vci_config)
