/* selftest.c - 시작 시 자가 점검 (Day 8, D-88~D-89)
   RAM: FreeRTOS 힙 배열에 March C-. Flash: 하드웨어 CRC로 이미지 CRC 계산 */
#include "app/selftest.h"
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"

/* heap_4.c가 extern으로 찾는 힙 배열 (configAPPLICATION_ALLOCATED_HEAP 1, D-88)
   32비트 단위로 시험하므로 정렬을 보장한다 */
uint8_t ucHeap[configTOTAL_HEAP_SIZE] __attribute__((aligned(8)));

/* 링커 스크립트 심볼: .data 초기값이 Flash에 놓인 위치와 RAM 범위 */
extern uint32_t _sidata, _sdata, _edata;

/* ---------- 시간 측정: DWT 사이클 카운터 ---------- */
static void cyc_start(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static uint32_t cyc_us(uint32_t c0)
{
    return (DWT->CYCCNT - c0) / (SystemCoreClock / 1000000u);
}

/* ---------- RAM: March C- (32비트 단위) ----------
   M0 ↑w0  M1 ↑r0w1  M2 ↑r1w0  M3 ↓r0w1  M4 ↓r1w0  M5 ↑r0   (0 = p, 1 = ~p)
   반환: 1 PASS, 0 FAIL (처음 틀린 위치를 r에 기록) */
static int march_c(volatile uint32_t *m, uint32_t n, uint32_t p, selftest_result_t *r)
{
    const uint32_t q = ~p;
    uint32_t i;

#define CHECK_W(exp) do { uint32_t v_ = m[i]; if (v_ != (exp)) { \
        r->ram_bad_addr = (uint32_t)&m[i]; r->ram_exp = (exp); r->ram_got = v_; return 0; } } while (0)

    for (i = 0u; i < n; i++)  { m[i] = p; }
    for (i = 0u; i < n; i++)  { CHECK_W(p); m[i] = q; }
    for (i = 0u; i < n; i++)  { CHECK_W(q); m[i] = p; }
    for (i = n; i-- > 0u; )   { CHECK_W(p); m[i] = q; }
    for (i = n; i-- > 0u; )   { CHECK_W(q); m[i] = p; }
    for (i = 0u; i < n; i++)  { CHECK_W(p); }
#undef CHECK_W
    return 1;
}

static void ram_test(selftest_result_t *r)
{
    volatile uint32_t *m = (volatile uint32_t *)ucHeap;
    const uint32_t     n = (uint32_t)(sizeof ucHeap / 4u);
    uint32_t           c0 = DWT->CYCCNT;

    r->ram_pass = (uint8_t)(march_c(m, n, 0x00000000u, r) && march_c(m, n, 0x55555555u, r));
    if (r->ram_pass)
        for (uint32_t i = 0u; i < n; i++)
            m[i] = 0u;                          /* 시험 전과 같은 상태(0)로 되돌림 */
    r->ram_us = cyc_us(c0);
}

/* ---------- Flash: 하드웨어 CRC (D-89) ----------
   범위: Flash 시작 ~ .data 초기값 끝 (= 이미지 끝). STM32F4 CRC 장치는 CRC-32/MPEG-2를 32비트 단위로 계산 */
static void flash_crc(selftest_result_t *r)
{
    const uint32_t *p   = (const uint32_t *)FLASH_BASE;
    uint32_t        len = ((uint32_t)&_sidata - FLASH_BASE) + ((uint32_t)&_edata - (uint32_t)&_sdata);
    uint32_t        c0;

    len &= ~3u;                                 /* 32비트 단위 (나머지 바이트는 계산에서 제외) */
    __HAL_RCC_CRC_CLK_ENABLE();
    c0 = DWT->CYCCNT;
    CRC->CR = CRC_CR_RESET;
    for (uint32_t i = 0u; i < len / 4u; i++)
        CRC->DR = p[i];
    r->flash_crc = CRC->DR;
    r->flash_us  = cyc_us(c0);
    r->flash_len = len;
}

void selftest_run(selftest_result_t *r)
{
    r->ram_bad_addr = r->ram_exp = r->ram_got = 0u;
    cyc_start();
    ram_test(r);
    flash_crc(r);
}