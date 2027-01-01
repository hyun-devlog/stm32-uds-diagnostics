#ifndef APP_FAILSAFE_H
#define APP_FAILSAFE_H
/* failsafe - 고장 유형별 기능 제한 상태 머신 (Day 13, D-148~151)
   입력은 주기마다 호출하는 쪽이 모아서 넘긴다. HAL·RTOS를 쓰지 않는다 (PC 단위시험용).
   Day 13에는 MotorTask에 연결하지 않는다 (D-151) */
#include <stdint.h>

#define FS_WARN_HOLD_MS 5000u     /* 통신 경고 사건 뒤 WARNING 유지 시간 */
#define FS_PINCH_WINDOW_MS 10000u /* 이 시간 안에 끼임이 FS_PINCH_DEGRADE_N번이면 DEGRADED */
#define FS_PINCH_DEGRADE_N 2u
#define FS_DUTY_MAX_PM 800 /* REQ-WIN-003 상한과 같음 */

typedef enum
{
  FS_NORMAL = 0, /* 모든 기능 */
  FS_WARNING,    /* 모든 기능 + 경고 표시: 통신 품질 저하 징후 */
  FS_DEGRADED,   /* 열림만 허용: 반복 끼임 */
  FS_SAFE_STOP,  /* 출력 금지(브레이크): 통신 두절 */
  FS_FAULT,      /* 출력 금지: 위치 센서·모터 DTC testFailed */
  FS_STATE_COUNT
} fs_state_t; /* 값이 클수록 우선 (D-148) */

typedef struct
{
  uint8_t link_warn;  /* 이번 주기에 통신 경고 사건 (예: WIN_CMD 2연속 누락) */
  uint8_t link_lost;  /* 통신 두절 판정 중 (wincom lost) */
  uint8_t new_req;    /* 이번 주기에 새 req_id 명령을 받음 */
  uint8_t pinch;      /* 이번 주기에 끼임 감지 */
  uint8_t dtc_failed; /* B1601-1C 또는 B1602-19의 testFailed = 1 */
  uint8_t new_cycle;  /* 새 운전 사이클 시작 */
} fs_in_t;

typedef struct
{
  uint8_t allow_close; /* 닫힘(+출력) 허용 */
  uint8_t allow_open;  /* 열림(−출력) 허용 */
  int16_t duty_max_pm; /* 허용 출력 크기 상한 */
} fs_out_t;

typedef struct
{
  fs_state_t st;
  uint8_t warn_on, stop_latch, fault_latch, degraded, pinch_n;
  uint32_t warn_ms, pinch_ms;
  uint32_t enter_n[FS_STATE_COUNT]; /* 상태별 진입 횟수 (시험·진단용) */
} failsafe_t;

void fs_init(failsafe_t* f);

/* 주기 호출. 반환: 이번 주기의 상태 */
fs_state_t fs_step(failsafe_t* f, const fs_in_t* in, uint32_t now_ms);

/* 상태별 기능 제한 (D-150) */
fs_out_t fs_limits(fs_state_t st);

/* 출력 제한 적용: 허용하지 않는 방향이면 0, 크기는 상한으로 자름 */
int16_t fs_apply(fs_state_t st, int16_t out_pm);

#endif