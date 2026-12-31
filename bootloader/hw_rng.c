#include "hw_rng.h"
#include "stm32f4xx_hal.h"

#define RNG_WAIT_MS 2u                          // 값이 준비되길 기다리는 최대 시간 (2ms)
#define RNG_BAD (RNG_SR_CECS | RNG_SR_SECS)     // 지금 값을 믿으면 안 되는 상태, CECS : 클럭 오류 현재 상태, SECS : 시드 오류 현재 상태

static int s_failed;                            // 마지막 hw_rng_get()의 성공 여부를 기억

void hw_rng_init(void) {
    __HAL_RCC_RNG_CLK_ENABLE(); // RNG 블록에 Clock 넣기 
    RNG->CR |= RNG_CR_RNGEN;    // CR의 RNGEN 비트를 켜서 난수 생성 시작
    (void)hw_rng_get();         /* 켠 직후 첫 값은 쓰지 않음, 읽어서 버리기 */
}

uint32_t hw_rng_get(void) {
    // 시작 시간 저장
    uint32_t t0 = HAL_GetTick(), v; // v : RNG에서 읽은 난수 값을 잠깐 담아두는 변수(value의 첫 글자)

    // 일단 실패로 가정, 확실히 성공했을 때만 성공으로 만드는 것이 안전 (fail-safe 기본값)
    s_failed = 1;

    // DRDY(Data Ready)가 1이 될 때까지 수행
    while ((RNG->SR & RNG_SR_DRDY) == 0u) {
        // 기다리는 동안 2가지를 봄
        // 오류 비트가 켜졌거나, 2 ms가 넘으면 0을 돌려주고 나감
        if ((RNG->SR & RNG_BAD) != 0u || HAL_GetTick() - t0 > RNG_WAIT_MS) 
            return 0u;          /* 클럭 오류, Seed 오류, 시간 초과 */
    }

    // DRDY가 켜졌어도 오류가 같이 켜져 있을 수 있음, 한번 더 확인
    if ((RNG->SR & RNG_BAD) != 0u)
        return 0u;

    // RNG는 32비트 난수 하나 만들면 DRDY 1 설정, RNG->DR을 읽으면 그 값을 가져갔기 때문에 DRDY 0 설정
    v = RNG->DR;
    s_failed = (v == 0u);   // 난수가 우연히 0으로 나오면 실패
    return v;
}

// s_failed만 돌려줌, 0은 정상, 1은 실패
int hw_rng_failed(void) { return s_failed; }