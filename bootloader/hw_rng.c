#include "hw_rng.h"
#include "stm32f4xx_hal.h"

#define RNG_WAIT_MS 2u                          // 값이 준비되길 기다리는 최대 시간 (2ms)
#define RNG_TRIES   3u
#define RNG_BAD     (RNG_SR_CECS | RNG_SR_SECS | RNG_SR_CEIS | RNG_SR_SEIS)     // 지금 값을 믿으면 안 되는 상태, CECS : 클럭 오류 현재 상태, SECS : 시드 오류 현재 상태

static int s_failed;                            // 마지막 hw_rng_get()의 성공 여부를 기억
static uint32_t s_last;                  /* 바로 앞의 값. 같은 값이 이어지면 쓰지 않는다 */

/* 오류 기록을 지우고 껐다 켠다 (RM0090 24.3.2) */
static void restart(void)
{
    RNG->SR &= ~(RNG_SR_SEIS | RNG_SR_CEIS);
    RNG->CR &= ~RNG_CR_RNGEN;
    RNG->CR |= RNG_CR_RNGEN;
}

/* 값이 준비되면 1. 오류나 시간 초과면 0 */
static int ready(void)
{
    uint32_t t0 = HAL_GetTick();

    while ((RNG->SR & RNG_SR_DRDY) == 0u)
        if ((RNG->SR & RNG_BAD) != 0u || HAL_GetTick() - t0 > RNG_WAIT_MS)
            return 0;
    return (RNG->SR & RNG_BAD) == 0u;
}

void hw_rng_init(void) {
    __HAL_RCC_RNG_CLK_ENABLE(); // RNG 블록에 Clock 넣기 
    restart();
    if (ready()) s_last = RNG->DR;       /* 켠 직후 첫 값은 비교용으로만 */
}

uint32_t hw_rng_get(void)
{
    s_failed = 1;
    for (uint32_t i = 0u; i < RNG_TRIES; i++) {
        uint32_t v;

        if ((RNG->SR & RNG_BAD) != 0u) { /* 쉬는 동안 생긴 오류도 여기서 정리 */
            restart();
            if (ready()) s_last = RNG->DR;
        }
        if (!ready()) continue;
        v = RNG->DR;
        if (v != 0u && v != s_last) {
            s_last   = v;
            s_failed = 0;
            return v;
        }
    }
    return 0u;
}
// s_failed만 돌려줌, 0은 정상, 1은 실패
int hw_rng_failed(void) { return s_failed; }