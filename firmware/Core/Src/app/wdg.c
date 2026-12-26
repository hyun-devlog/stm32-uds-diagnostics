/* wdg.c - 감시 기록을 백업 SRAM에 둔다 (Day 8, D-81)
   CubeMX가 링커 스크립트를 다시 생성하므로 .noinit 대신 백업 SRAM을 사용 */
#include "app/wdg.h"
#include "stm32f4xx_hal.h"

void wdg_rec_init(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();       /* PWR_CR.DBP: 백업 도메인 쓰기 허용 */
    __HAL_RCC_BKPSRAM_CLK_ENABLE();
}

volatile wdg_rec_t *wdg_rec(void)
{
    return (volatile wdg_rec_t *)BKPSRAM_BASE;
}