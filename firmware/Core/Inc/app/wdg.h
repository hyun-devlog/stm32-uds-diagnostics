/* wdg.h - 리셋 후에도 남는 감시 기록 (Day 8, D-81) */
#ifndef APP_WDG_H
#define APP_WDG_H

#include <stdint.h>

#define WDG_REC_MAGIC 0x57444731u /* "WDG1": 이 값일 때만 기록이 유효 */

/* superTask가 발견한 보고 누락 */
#define WDG_MISS_DIAG 0x1u
#define WDG_MISS_FAULT 0x2u
#define WDG_MISS_LOG 0x4u
#define WDG_MISS_MOTOR 0x8u
/* 리셋 직전 고장 종류 (D-86) */
#define WDG_FAULT_NONE 0u
#define WDG_FAULT_STKOVF 1u /* 스택 오버플로 훅 */
#define WDG_FAULT_HARD 2u   /* HardFault */

typedef struct
{
  uint32_t magic;
  uint32_t miss;       /* WDG_MISS_* */
  uint32_t t_hang;     /* 시험 명령으로 태스크를 멈춘 HAL 틱 (0: 해당 없음) */
  uint32_t t_detect;   /* superTask가 누락을 발견한 HAL 틱 */
  uint32_t t_last_ref; /* 마지막 WWDG 갱신 HAL 틱 */
  uint32_t t_ewi;      /* 조기 경고 인터럽트 HAL 틱 (리셋 약 0.78 ms 전) */
  uint32_t fault;      /* WDG_FAULT_* */
  uint32_t t_fault;    /* 고장 처리 함수에 들어온 HAL 틱 */
  char task[12];       /* 스택 오버플로가 난 태스크 이름 */
} wdg_rec_t;

void wdg_rec_init(void);           /* 백업 SRAM 접근 켜기. 부팅 시 1회 */
volatile wdg_rec_t* wdg_rec(void); /* 기록 위치 (백업 SRAM 시작) */

#endif