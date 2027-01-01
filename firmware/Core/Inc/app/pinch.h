#ifndef APP_PINCH_H
#define APP_PINCH_H
/* pinch - 닫히는 중 끼임 감지 (Day 13, D-140~143)
   모터 전류를 읽지 않으므로 5 ms 엔코더 변화량(속도)으로 판정한다.
   데모 수준이며 FMVSS 118·ECE R21의 힘 기준(100 N)을 만족한다는 뜻이 아니다.
   HAL·RTOS를 쓰지 않는다 (PC 단위시험용) */
#include <stdint.h>

#define PINCH_MIN_DUTY_PM 250  /* 이 출력 이상으로 닫는 중일 때만 판정 (데드존 100‰보다 충분히 큼) */
#define PINCH_STALL_CNT 3      /* 5 ms 변화량 ≤ 3카운트면 막힘 후보. 정상 속도의 1/4 이하가 되도록 1단계 측정 뒤 확정 */
#define PINCH_DEBOUNCE 4       /* 4주기(20 ms) 연속이면 끼임 */
#define PINCH_BLANK 20         /* 출발 뒤 20주기(100 ms)는 가속 구간이라 판정하지 않음 */
#define PINCH_END_EXCL_CNT 110 /* 닫힘 끝 110카운트(약 50‰)는 판정하지 않음 (실링 구간 대응) */
#define PINCH_REVERSE_PM 250   /* 끼임이면 현재 위치에서 250‰ 연다 */

typedef struct
{
  uint16_t blank;  /* 출발 뒤 지난 주기 수 */
  uint8_t low_n;   /* 연속 '막힘' 주기 수 */
  uint32_t events; /* 감지 횟수 */
} pinch_t;

void pinch_init(pinch_t* p);
void pinch_reset(pinch_t* p); /* 새 명령·모드 변경 시: 가속 구간 판정 제외를 다시 시작 */

/* 5 ms마다. out_pm: 이번 주기 출력(+ = 닫힘 방향, 1000‰ 쪽), dcnt: 5 ms 변화량, cnt: 현재 카운트.
   1이면 끼임 감지 (호출한 쪽이 역회전) */
int pinch_step(pinch_t* p, int16_t out_pm, int32_t dcnt, int32_t cnt, int32_t travel_cnt);

/* 역회전 목표 ‰: 현재 위치에서 PINCH_REVERSE_PM만큼 연 곳, 0 아래로는 가지 않음 */
int16_t pinch_reverse_target(int16_t pos_pm);

#endif