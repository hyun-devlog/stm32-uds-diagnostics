#ifndef APP_WIN_H
#define APP_WIN_H
#include <stdint.h>
#include "app/pid.h"

#define WIN_TRAVEL_CNT 2214 /* 0~100 % = 바퀴 2바퀴 (Day 9 H1: 1,107 카운트/바퀴) */
#define WIN_PM_MAX 1000     /* 위치·목표 단위: ‰ */

typedef enum
{
  WIN_OFF = 0,
  WIN_OPEN,
  WIN_POS
} win_mode_t; /* OPEN: 개방 루프 시험 전용 */

typedef struct
{
  win_mode_t mode;
  int16_t duty_cmd;  /* WIN_OPEN 듀티 ‰ */
  int16_t target_pm; /* WIN_POS 목표 ‰ */
  int16_t pos_pm;    /* 마지막 위치 ‰ */
  int16_t out;       /* 마지막 출력 ‰ (상한 적용 전) */
  uint8_t limit;     /* 1: 끝 위치에서 출력을 막음 (REQ-WIN-002) */
  pid_ctrl_t pid;    /* 오차 단위: 카운트, 출력 단위: 듀티 ‰ */
} win_t;

void win_init(win_t* w, float kp, float ki, float out_max);
int16_t win_cnt_to_pm(int32_t cnt);
int32_t win_pm_to_cnt(int16_t pm);
void win_set_mode(win_t* w, win_mode_t m); /* 모드가 바뀌면 적분 초기화 */
int16_t win_step(win_t* w, int32_t cnt, float dt_s);

#endif