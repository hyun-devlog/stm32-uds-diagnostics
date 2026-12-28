#ifndef APP_FAULT_H
#define APP_FAULT_H

#include <stdint.h>
#include "app/dtc.h"

/* USART 한 글자 명령 (D9 고장 주입, D6 운전 사이클)
   p / P : 위치 센서 범위 밖  — 순간(판정 1회) / 지속 켜기·끄기   B1601-1C
   i / I : 모터 과전류        — 순간 / 지속                          B1602-19
   b / B : BCM 메시지 누락    — 순간 / 지속                          U0140-87
   0     : 모든 지속 고장 끄기
   y     : 운전 사이클 끝내고 새 사이클 시작
   f     : FDC 기록 출력 켜기·끄기 (실험 ④) */

typedef struct
{
  uint8_t on;          /* 지속 고장 주입 중 */
  uint8_t pulse;       /* 다음 판정 1회만 실패 */
  uint8_t was_tf;      /* 직전 판정 뒤의 testFailed */
  int8_t mon;          /* 실제 감시 결과 (D-110): −1 미판정, 0 통과, 1 실패. 기본 0 */
  uint32_t regs;       /* testFailed 0 → 1 횟수 (오검출 집계, 실험 ①) */
  uint32_t t_on_ms;    /* 지속 고장을 켠 시각 */
  uint32_t latency_ms; /* 지속 고장 켬(또는 0x14 삭제 뒤 첫 판정) → 등록까지 걸린 시간 (H2, H3) */
} fault_info_t;

void fault_init(uint32_t now_ms);

/* USART에서 받은 글자 하나 */
void fault_command(char c, uint32_t now_ms);

/* 실제 감시 결과를 넘긴다 (Day 10: U0140-87 ← wincom_dtc_result). 다음 판정부터 반영
   result: −1 미판정(보고 안 함), 0 통과, 1 실패. 주입 고장(on, pulse)이 있으면 그쪽이 우선 */
void fault_set_monitor(dtc_id_t id, int8_t result);

/* 메인 루프에서 매번 부른다. 판정 주기가 되면 모든 고장을 판정해 dtc_report로 넘긴다.
   반환: 이번에 판정했으면 1. *new_regs: 이번 판정에서 새로 등록된 DTC 비트(1 << id) */
int fault_poll(uint32_t now_ms, uint8_t* new_regs);

const fault_info_t* fault_info(dtc_id_t id);
uint32_t fault_max_gap_ms(void); /* 판정 간격의 최댓값 (주기 흔들림 확인) */
int fault_fdc_log(void);         /* FDC 기록 출력이 켜져 있으면 1 */

#endif