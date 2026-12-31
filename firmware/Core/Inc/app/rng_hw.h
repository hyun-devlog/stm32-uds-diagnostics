#ifndef APP_RNG_HW_H
#define APP_RNG_HW_H
/* rng_hw - STM32F4 하드웨어 난수 (Day 12, D-132, 이슈 #12)
   RNG 클럭은 PLL48CLK = 48 MHz여야 한다 (D-131, PLLQ = 7)
   실패하면 0을 돌려준다. security.c는 0을 받으면 Seed를 만들지 않는다 (D-133) */
#include <stdint.h>

typedef struct
{
  uint32_t ok;       /* 정상으로 돌려준 값 */
  uint32_t seed_err; /* SECS/SEIS: 잡음원 이상 */
  uint32_t clk_err;  /* CECS/CEIS: RNG 클럭이 너무 낮음 */
  uint32_t repeat;   /* 직전 값과 같음 (연속 비교 시험) */
  uint32_t timeout;  /* DRDY가 오지 않음 */
} rng_hw_stats_t;

void rng_hw_init(void);     /* 클럭 켜고 시작. 첫 값은 비교 기준으로만 */
uint32_t rng_hw_read(void); /* 32비트 난수, 실패 시 0 (sec_rng_fn 모양) */
void rng_hw_get_stats(rng_hw_stats_t* out);

#endif