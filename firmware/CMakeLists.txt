cmake_minimum_required(VERSION 3.16)
project(vci_firmware C ASM)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(VCI_FIRMWARE_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
set(VCI_SRC ${VCI_FIRMWARE_ROOT}/src)

include_directories(${VCI_SRC})

set(VCI_CORE_SOURCES
    ${VCI_SRC}/core/crc16.c
    ${VCI_SRC}/core/vci_link.c
    ${VCI_SRC}/core/passthru_msg.c
    ${VCI_SRC}/core/ring.c
)

set(VCI_PROTO_SOURCES
    ${VCI_SRC}/proto/can_raw.c
    ${VCI_SRC}/proto/isotp.c
    ${VCI_SRC}/proto/iso9141.c
    ${VCI_SRC}/proto/iso14230.c
    ${VCI_SRC}/proto/kline.c
    ${VCI_SRC}/proto/kline_timing.c
    ${VCI_SRC}/proto/j1850.c
    ${VCI_SRC}/proto/filters.c
    ${VCI_SRC}/proto/periodic.c
    ${VCI_SRC}/proto/channel.c
)

set(VCI_DIAG_SOURCES
    ${VCI_SRC}/diag/analyzer.c
    ${VCI_SRC}/diag/vbatt.c
    ${VCI_SRC}/diag/watchdog.c
    ${VCI_SRC}/diag/fault.c
)

set(VCI_LOG_SOURCES
    ${VCI_SRC}/log/logger.c
)

# Хранилище (SPI NOR MX25L3233F на плате StarLine Sigma V2 S204) — сама
# логика драйвера и кольцевого лог-стока аппаратно-независима (обмен байтами
# идёт через mx25l3233f_ops_t), поэтому собирается и в хостовые юнит-тесты;
# ARM-регистровый драйвер SPI (bsp/bsp_spi.c) — отдельно, только в прошивку.
set(VCI_STORAGE_SOURCES
    ${VCI_SRC}/storage/mx25l3233f.c
    ${VCI_SRC}/storage/flash_log_ring.c
)

set(VCI_OS_BAREMETAL_SOURCES
    ${VCI_SRC}/os/os_baremetal.c
)

option(VCI_HOST_TESTS "Сборка и запуск юнит-тестов на хосте (gcc)" OFF)
option(VCI_ARM_BUILD "Сборка прошивки для STM32F105 (arm-none-eabi-gcc)" ON)

if(VCI_HOST_TESTS)
    add_compile_definitions(OS_PORT_BAREMETAL=1)
    add_compile_definitions(VCI_ISOTP_MAX_LEN=256)

    set(VCI_TEST_SOURCES
        ${VCI_FIRMWARE_ROOT}/tests/test_main.c
        ${VCI_FIRMWARE_ROOT}/tests/test_vci_link.c
        ${VCI_FIRMWARE_ROOT}/tests/test_isotp.c
        ${VCI_FIRMWARE_ROOT}/tests/test_filters.c
        ${VCI_FIRMWARE_ROOT}/tests/test_logger.c
        ${VCI_FIRMWARE_ROOT}/tests/test_analyzer.c
        ${VCI_FIRMWARE_ROOT}/tests/test_kline_timing.c
        ${VCI_FIRMWARE_ROOT}/tests/test_storage.c
        ${VCI_FIRMWARE_ROOT}/tests/host_time.c
        ${VCI_SRC}/os/os_ctx_posix.c
    )

    add_executable(vci_host_tests
        ${VCI_CORE_SOURCES}
        ${VCI_PROTO_SOURCES}
        ${VCI_DIAG_SOURCES}
        ${VCI_LOG_SOURCES}
        ${VCI_STORAGE_SOURCES}
        ${VCI_OS_BAREMETAL_SOURCES}
        ${VCI_TEST_SOURCES}
    )

    target_include_directories(vci_host_tests PRIVATE ${VCI_FIRMWARE_ROOT}/tests)

    enable_testing()
    add_test(NAME vci_host_tests COMMAND vci_host_tests)
endif()

if(EXISTS "/usr/bin/arm-none-eabi-gcc")
    set(VCI_ARM_GCC /usr/bin/arm-none-eabi-gcc)
else()
    find_program(VCI_ARM_GCC arm-none-eabi-gcc)
endif()

set(VCI_ARM_TOOLCHAIN_PREFIX arm-none-eabi-)
set(VCI_ARM_CPU cortex-m3)

set(VCI_ARM_SOURCES
    ${VCI_CORE_SOURCES}
    ${VCI_PROTO_SOURCES}
    ${VCI_DIAG_SOURCES}
    ${VCI_LOG_SOURCES}
    ${VCI_STORAGE_SOURCES}
    ${VCI_OS_BAREMETAL_SOURCES}
    ${VCI_SRC}/os/os_ctx_arm.c
    ${VCI_SRC}/bsp/bsp.c
    ${VCI_SRC}/bsp/bsp_adc.c
    ${VCI_SRC}/bsp/bsp_can.c
    ${VCI_SRC}/bsp/bsp_spi.c
    ${VCI_SRC}/bsp/bsp_uart.c
    ${VCI_SRC}/bsp/bsp_usb.c
    ${VCI_SRC}/bsp/bsp_timer.c
    ${VCI_SRC}/bsp/bsp_time_port.c
    ${VCI_SRC}/bsp/startup_stm32f105.c
    ${VCI_SRC}/tasks/app.c
    ${VCI_SRC}/tasks/task_usb.c
    ${VCI_SRC}/tasks/task_protocol.c
    ${VCI_SRC}/tasks/task_logger.c
    ${VCI_SRC}/tasks/task_analyzer.c
    ${VCI_SRC}/tasks/task_supervisor.c
    ${VCI_SRC}/tasks/main.c
)

if(VCI_ARM_BUILD AND VCI_ARM_GCC AND NOT CMAKE_CROSSCOMPILING)
    add_custom_target(vci_firmware_arm
        COMMAND ${CMAKE_COMMAND}
            -S ${VCI_FIRMWARE_ROOT}
            -B ${CMAKE_BINARY_DIR}/arm-xbuild
            -DCMAKE_TOOLCHAIN_FILE=${VCI_FIRMWARE_ROOT}/cmake/arm-none-eabi.cmake
            -DVCI_HOST_TESTS=OFF
            -DVCI_ARM_BUILD=ON
        COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR}/arm-xbuild -j
        COMMENT "Кросс-сборка vci_firmware.elf для STM32F105"
        USES_TERMINAL
    )
elseif(VCI_ARM_BUILD AND NOT VCI_ARM_GCC)
    message(STATUS "arm-none-eabi-gcc не найден — цель vci_firmware.elf пропущена")
endif()

# Внутренняя конфигурация при вызове с arm-none-eabi.cmake (CMAKE_CROSSCOMPILING).
if(VCI_ARM_BUILD AND VCI_ARM_GCC AND CMAKE_CROSSCOMPILING)

    add_executable(vci_firmware.elf ${VCI_ARM_SOURCES})
    target_compile_definitions(vci_firmware.elf PRIVATE
        OS_PORT_BAREMETAL=1
        VCI_ISOTP_MAX_LEN=256
        VCI_MAX_CHANNELS=2
        OS_ARENA_BYTES=16384
        VCI_LOG_RING_BYTES=4096
        VCI_BOARD_SIGMA_V2_S204=1
    )
    target_compile_options(vci_firmware.elf PRIVATE
        -mcpu=${VCI_ARM_CPU}
        -mthumb
        -ffunction-sections
        -fdata-sections
        -Wall
        -Wextra
        -Os
    )
    target_link_options(vci_firmware.elf PRIVATE
        -mcpu=${VCI_ARM_CPU}
        -mthumb
        -T${VCI_FIRMWARE_ROOT}/stm32f105rct6.ld
        -Wl,--gc-sections
        -specs=nano.specs
        -specs=nosys.specs
    )
    target_link_libraries(vci_firmware.elf m c gcc nosys)

    add_custom_command(TARGET vci_firmware.elf POST_BUILD
        COMMAND ${VCI_ARM_TOOLCHAIN_PREFIX}objcopy -O binary
                $<TARGET_FILE:vci_firmware.elf> ${CMAKE_BINARY_DIR}/vci_firmware.bin
        COMMENT "Генерация vci_firmware.bin"
    )
endif()
