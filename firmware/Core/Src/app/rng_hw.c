/* rng_hw - STM32F4 하드웨어 난수 (Day 12, D-132, 이슈 #12)
   HAL RNG 모듈 대신 레지스터를 직접 쓴다 (RM0090 24장) */
#include "app/rng_hw.h"
#include "main.h"

#define RNG_WAIT_LOOPS 2000u   /* DRDY 대기 상한. 48 MHz에서 새 값까지 약 40클럭(1 µs 미만) */

static uint32_t       s_last;  /* 연속 비교 시험용 직전 값 (RM0090 24.3.1) */
static rng_hw_stats_t s_st;

/* 오류 회복: SEIS·CEIS를 지우고 RNGEN을 껐다 켠다 (RM0090 24.3.2) */
static void rng_restart(void)
{
    RNG->SR &= ~(RNG_SR_SEIS | RNG_SR_CEIS);
    RNG->CR &= ~RNG_CR_RNGEN;
    RNG->CR |=  RNG_CR_RNGEN;
}

/* 0: 실패. 오류가 있으면 DR에 값이 있어도 쓰지 않는다 */
static uint32_t rng_raw(void)
{
    for (uint32_t i = 0u; i < RNG_WAIT_LOOPS; i++) {
        uint32_t sr = RNG->SR;

        if (sr & (RNG_SR_SECS | RNG_SR_SEIS | RNG_SR_CECS | RNG_SR_CEIS)) {
            if (sr & (RNG_SR_SECS | RNG_SR_SEIS))
                s_st.seed_err++;
            else
                s_st.clk_err++;
            rng_restart();
            return 0u;
        }
        if (sr & RNG_SR_DRDY)
            return RNG->DR;
    }
    s_st.timeout++;
    return 0u;
}

void rng_hw_init(void)
{
    RCC->AHB2ENR |= RCC_AHB2ENR_RNGEN;
    (void)RCC->AHB2ENR;              /* 클럭 켜짐 반영 대기 */
    RNG->CR |= RNG_CR_RNGEN;
    s_last = rng_raw();              /* 켠 뒤 첫 값은 쓰지 않음 */
}

uint32_t rng_hw_read(void)
{
    uint32_t v = rng_raw();

    if (v == 0u)
        return 0u;
    if (v == s_last) {               /* 직전 값과 같으면 시험 실패 */
        s_st.repeat++;
        return 0u;
    }
    s_last = v;
    s_st.ok++;
    return v;
}

void rng_hw_get_stats(rng_hw_stats_t *out)
{
    *out = s_st;
}