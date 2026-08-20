# host/ -- сборка ПК-стороны проекта VCI: J2534 DLL/SO, MITM-шим, C-юнит-тесты
# кодека. Python-инструменты (host/tools) не требуют сборки.
#
# Сборка под Linux:
#   cmake -S host -B build && cmake --build build
#
# Кросс-сборка под Windows (MinGW-w64):
#   cmake -S host -B build-win64 -DCMAKE_TOOLCHAIN_FILE=host/cmake/toolchain-mingw64.cmake
#   cmake --build build-win64
#
# Подробности -- docs/host/build_and_usage.md.
cmake_minimum_required(VERSION 3.13)
project(vci_host C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_options(-Wall -Wextra)

option(VCI_BUILD_TESTS "Собирать C-юнит-тесты кодека (host/tests)" ON)

add_subdirectory(common)
add_subdirectory(j2534dll)
add_subdirectory(j2534shim)

if(VCI_BUILD_TESTS AND NOT CMAKE_CROSSCOMPILING)
    enable_testing()
    add_subdirectory(tests)
endif()
