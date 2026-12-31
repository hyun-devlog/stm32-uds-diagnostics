/* 12/31 : 난수 장치만 확인하는 첫 main */
#include "board.h"
#include "hw_rng.h"
#include "stm32f4xx_hal.h"

int main(void) {
    board_init();
    hw_rng_init();
    for (;;) {
        uint32_t v = hw_rng_get();
        board_print("rng %08lX fail=%d SR=%02lX\r\n", (unsigned long)v, hw_rng_failed(), (unsigned long)RNG->SR);
        HAL_Delay(1000);
    }
}