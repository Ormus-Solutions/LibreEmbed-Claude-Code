# STM32G474xE / G473xC firmware with FreeRTOS and ST HAL, plus host tests. See the g4-build-flash skill.
cmake_minimum_required(VERSION 3.25)
project(g4_firmware C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(WARNINGS -Wall -Wextra -Werror)

# --- Host tests: code without HAL and FreeRTOS only -------------------------------------------------
if(NOT CMAKE_CROSSCOMPILING)
    enable_testing()
    add_executable(test_log_ring tests/test_log_ring.c src/log_ring.c)
    target_include_directories(test_log_ring PRIVATE src)
    target_compile_options(test_log_ring PRIVATE ${WARNINGS})
    add_test(NAME log_ring COMMAND test_log_ring)

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME tools COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_tools.py)
    return()
endif()

# --- Firmware ---------------------------------------------------------------------------------------
if(NOT CMAKE_C_COMPILER_VERSION VERSION_EQUAL "14.3.1")
    message(FATAL_ERROR "Need Arm GNU Toolchain 14.3.rel1 (GCC 14.3.1), found ${CMAKE_C_COMPILER_VERSION}")
endif()

set(G4_PART "G474xE" CACHE STRING "G474xE or G473xC")
set(G4_HSE_HZ "8000000" CACHE STRING "Crystal in Hz: 8000000, 16000000 or 24000000")
set(G4_SYSCLK_MHZ "160" CACHE STRING "160 or 170")
set(G4_VENDOR_DIR "${CMAKE_SOURCE_DIR}/vendor" CACHE PATH "Folder with the four vendor sources")
set(G4_USB_DEVICE_DIR "" CACHE PATH "ST stm32_mw_usb_device, for logs over USB. Empty: no USB")

# The crash log area must match the .ld file. check_image.py verifies it after every build.
if(G4_PART STREQUAL "G474xE")
    set(DEVICE STM32G474xx)
    set(STARTUP startup_stm32g474xx.s)
    set(MEMORY stm32g474xe.ld)
    set(APP_AREA 0x08000000:0x7E000)
    set(LOG_AREA 0x0807E000:0x2000)
elseif(G4_PART STREQUAL "G473xC")
    set(DEVICE STM32G473xx)
    set(STARTUP startup_stm32g473xx.s)
    set(MEMORY stm32g473xc.ld)
    set(APP_AREA 0x08000000:0x20000)
    set(LOG_AREA 0x0805E000:0x2000)
else()
    message(FATAL_ERROR "Unknown G4_PART ${G4_PART}")
endif()

set(HAL ${G4_VENDOR_DIR}/stm32g4xx-hal-driver)
set(DEV ${G4_VENDOR_DIR}/cmsis-device-g4)
set(RTOS ${G4_VENDOR_DIR}/FreeRTOS-Kernel)
foreach(need ${HAL}/Inc ${DEV}/Include ${RTOS}/include ${G4_VENDOR_DIR}/CMSIS_5/CMSIS/Core/Include
             ${CMAKE_SOURCE_DIR}/src/g4_clock.c ${CMAKE_SOURCE_DIR}/src/g4_flash.c)
    if(NOT EXISTS ${need})
        message(FATAL_ERROR "Missing ${need}. See 'Start a project' in the g4-build-flash skill.")
    endif()
endforeach()

# Vendor code: own warning level, never edited
add_library(vendor OBJECT
    ${HAL}/Src/stm32g4xx_hal.c
    ${HAL}/Src/stm32g4xx_hal_cortex.c
    ${HAL}/Src/stm32g4xx_hal_dma.c
    ${HAL}/Src/stm32g4xx_hal_dma_ex.c
    ${HAL}/Src/stm32g4xx_hal_fdcan.c
    ${HAL}/Src/stm32g4xx_hal_flash.c
    ${HAL}/Src/stm32g4xx_hal_flash_ex.c
    ${HAL}/Src/stm32g4xx_hal_gpio.c
    ${HAL}/Src/stm32g4xx_hal_iwdg.c
    ${HAL}/Src/stm32g4xx_hal_pcd.c
    ${HAL}/Src/stm32g4xx_hal_pcd_ex.c
    ${HAL}/Src/stm32g4xx_hal_pwr.c
    ${HAL}/Src/stm32g4xx_hal_pwr_ex.c
    ${HAL}/Src/stm32g4xx_hal_rcc.c
    ${HAL}/Src/stm32g4xx_hal_rcc_ex.c
    ${HAL}/Src/stm32g4xx_ll_usb.c
    ${DEV}/Source/Templates/system_stm32g4xx.c
    ${DEV}/Source/Templates/gcc/${STARTUP}
    ${RTOS}/tasks.c
    ${RTOS}/queue.c
    ${RTOS}/list.c
    ${RTOS}/stream_buffer.c
    ${RTOS}/portable/MemMang/heap_4.c
    ${RTOS}/portable/GCC/ARM_CM4F/port.c)

add_library(settings INTERFACE)
target_include_directories(settings INTERFACE ${CMAKE_SOURCE_DIR}/src)
target_include_directories(settings SYSTEM INTERFACE
    ${HAL}/Inc ${DEV}/Include ${G4_VENDOR_DIR}/CMSIS_5/CMSIS/Core/Include
    ${RTOS}/include ${RTOS}/portable/GCC/ARM_CM4F)
target_compile_definitions(settings INTERFACE
    ${DEVICE} USE_HAL_DRIVER HSE_VALUE=${G4_HSE_HZ}U G4_SYSCLK_MHZ=${G4_SYSCLK_MHZ})
target_link_libraries(vendor PRIVATE settings)

add_executable(firmware
    src/main.c
    src/early_start.c
    src/log_ring.c
    src/g4_clock.c
    src/g4_flash.c) # Also holds NMI_Handler, for a failed crystal
target_compile_options(firmware PRIVATE $<$<COMPILE_LANGUAGE:C>:${WARNINGS}>)

if(G4_USB_DEVICE_DIR)
    # Also needs your usbd_conf.c, usbd_conf.h and usbd_desc.c, written by hand or by CubeMX
    target_sources(firmware PRIVATE src/usb_log.c src/usbd_conf.c src/usbd_desc.c)
    target_sources(vendor PRIVATE
        ${G4_USB_DEVICE_DIR}/Core/Src/usbd_core.c
        ${G4_USB_DEVICE_DIR}/Core/Src/usbd_ctlreq.c
        ${G4_USB_DEVICE_DIR}/Core/Src/usbd_ioreq.c
        ${G4_USB_DEVICE_DIR}/Class/CDC/Src/usbd_cdc.c)
    target_include_directories(settings SYSTEM INTERFACE
        ${G4_USB_DEVICE_DIR}/Core/Inc ${G4_USB_DEVICE_DIR}/Class/CDC/Inc)
    target_compile_definitions(settings INTERFACE G4_USB_LOG)
endif()

target_link_libraries(firmware PRIVATE settings vendor)
target_link_options(firmware PRIVATE
    -L${CMAKE_SOURCE_DIR}/linker -T${MEMORY}
    -Wl,--gc-sections -Wl,--wrap=SystemInit -Wl,-Map=firmware.map -Wl,--print-memory-usage
    -nostartfiles --specs=nano.specs --specs=nosys.specs)
set_target_properties(firmware PROPERTIES SUFFIX .elf
    LINK_DEPENDS "${CMAKE_SOURCE_DIR}/linker/${MEMORY};${CMAKE_SOURCE_DIR}/linker/g4_sections.ld")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(TARGET firmware POST_BUILD
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/check_image.py $<TARGET_FILE:firmware>
            --app ${APP_AREA} --keep-out ${LOG_AREA}
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:firmware> firmware.bin
    VERBATIM)
