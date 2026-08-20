# Обёртка над CMake для сборки прошивки и хостовых тестов.
#
#   make test          — юнит-тесты на хосте (обязаны PASS)
#   make firmware      — прошивка STM32F105 (если установлен arm-none-eabi-gcc)
#   make clean         — очистка build/

BUILD_DIR ?= build
CMAKE ?= cmake

.PHONY: all test firmware clean configure-test configure-fw

all: test

configure-test:
	$(CMAKE) -S . -B $(BUILD_DIR)/host -DVCI_HOST_TESTS=ON -DVCI_ARM_BUILD=OFF

test: configure-test
	$(CMAKE) --build $(BUILD_DIR)/host -j
	$(CMAKE) --build $(BUILD_DIR)/host --target test

configure-fw:
	$(CMAKE) -S . -B $(BUILD_DIR)/arm -DVCI_HOST_TESTS=OFF -DVCI_ARM_BUILD=ON

firmware: configure-fw
	$(CMAKE) --build $(BUILD_DIR)/arm --target vci_firmware_arm -j

clean:
	rm -rf $(BUILD_DIR)
