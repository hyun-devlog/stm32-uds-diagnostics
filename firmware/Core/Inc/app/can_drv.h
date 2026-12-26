#ifndef APP_CAN_DRV_H
#define APP_CAN_DRV_H

/* 시험용: 수신 콜백 안에서 일부러 오래 머무는 시간(µs). 0이면 지연 없음 */
#define ISR_DELAY_US 0u

#include <stdint.h>
#include "stm32f4xx_hal.h"

/* 받은 프레임 하나. 링 버퍼의 원소 */
typedef struct
{
  uint32_t id; /* 표준 ID (11비트) */
  uint8_t dlc; /* 데이터 길이 0~8 */
  uint8_t data[8];
  uint8_t fifo;  /* 0 또는 1: 어느 FIFO로 들어왔나 */
  uint8_t fmi;   /* Filter Match Index: 어느 필터에 걸렸나 */
  uint32_t tick; /* 받은 시각 (HAL_GetTick, ms) */
  uint32_t n;    /* ISR 수신 순번: 이 FIFO에서 몇 번째로 꺼낸 프레임인가 */
} can_frame_t;

/* 필터 설정 + CAN 시작 + 수신 인터럽트 활성화 */
HAL_StatusTypeDef can_drv_init(CAN_HandleTypeDef* hcan);

/* 수신 통계: FIFO별 ISR 수신 횟수, 마지막 프레임 (링 버퍼 미적용 비교용) */
extern volatile uint32_t g_rx_count[2];
extern volatile can_frame_t g_last_rx[2];

extern volatile uint32_t g_rf0r_seen;
extern volatile uint32_t g_fovr_isr;

/* 링 버퍼 접근 */
int can_drv_pop(uint8_t fifo, can_frame_t* f); /* 링 버퍼에서 하나 꺼냄 (메인 루프용) */
uint32_t can_drv_dropped(uint8_t fifo);        /* 가득 차서 버린 프레임 수 */
uint32_t can_drv_hwm(uint8_t fifo);            /* 최대 사용 칸 수 */
void can_drv_reset_stats(uint8_t fifo);        /* dropped, hwm 초기화 */
/* 표준 ID 데이터 프레임 하나를 송신 메일박스에 넣는다.
   성공 0, 길이 오류·빈 메일박스 없음·HAL 실패면 -1 (메인 루프에서 호출) */
int can_drv_send(uint32_t id, const uint8_t* data, uint8_t len);
int can_drv_tx_idle(void);      /* 송신 메일박스 3개가 모두 비었으면 1 (0x11 리셋 전 확인) */
int can_drv_tx_free(void);      /* 송신 메일박스가 하나 이상 비었으면 1 (D-76) */
void can_drv_rx_isr_hook(void); /* 수신 인터럽트 끝에서 호출. 기본은 빈 weak 함수 (D-76) */

#endif