cmake_minimum_required(VERSION 3.22)
project(bootloader C ASM)
option(RNG_ONLY  "12/30: 난수 확인용 main" OFF)
option(BOOT_PROG "1/3: 재프로그래밍 서비스 포함" OFF)

# firmware/는 읽기만 한다
set(FW  ${CMAKE_SOURCE_DIR}/../firmware)
set(HAL ${FW}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal)

add_executable(bootloader
    board.c hw_rng.c
    ${FW}/Core/Src/can.c ${FW}/Core/Src/usart.c
    ${FW}/Core/Src/system_stm32f4xx.c ${FW}/Core/Src/syscalls.c ${FW}/Core/Src/sysmem.c
    ${FW}/startup_stm32f407xx.s
    ${HAL}.c ${HAL}_rcc.c ${HAL}_cortex.c ${HAL}_gpio.c ${HAL}_uart.c ${HAL}_can.c ${HAL}_dma.c
    ${HAL}_flash.c ${HAL}_flash_ex.c ${HAL}_pwr.c ${HAL}_pwr_ex.c ${HAL}_rcc_ex.c)
if(RNG_ONLY)
    target_sources(bootloader PRIVATE main_rng.c)
else()
    target_sources(bootloader PRIVATE main.c boot_uds.c boot_jump.c
        ${FW}/Core/Src/app/can_drv.c ${FW}/Core/Src/app/ringbuf.c
        ${FW}/Core/Src/app/isotp.c ${FW}/Core/Src/app/security.c)
endif()
if(BOOT_PROG)
    target_sources(bootloader PRIVATE prog.c prog_svc.c meta.c flash_f4.c)
endif()
target_include_directories(bootloader PRIVATE ${CMAKE_SOURCE_DIR} ${FW}/Core/Inc
    ${FW}/Drivers/STM32F4xx_HAL_Driver/Inc
    ${FW}/Drivers/CMSIS/Device/ST/STM32F4xx/Include ${FW}/Drivers/CMSIS/Include)
target_compile_definitions(bootloader PRIVATE USE_HAL_DRIVER STM32F407xx BOOT_PROG=$<BOOL:${BOOT_PROG}>)