# 원본 링커 스크립트에서 Flash 크기만 32 KB로 줄인 사본을 쓴다
include(${CMAKE_CURRENT_LIST_DIR}/../firmware/cmake/gcc-arm-none-eabi.cmake)
file(READ ${CMAKE_CURRENT_LIST_DIR}/../firmware/STM32F407xx_FLASH.ld _ld)
string(REPLACE "LENGTH = 512K" "LENGTH = 32K" _ld "${_ld}")
file(WRITE ${CMAKE_BINARY_DIR}/boot.ld "${_ld}")
string(REGEX REPLACE "-T \"[^\"]*\"" "-T \"${CMAKE_BINARY_DIR}/boot.ld\""
       CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")