#ifndef APP_DTC_H
#define APP_DTC_H

#include <stdint.h>

/* ---------- 상태 바이트 비트 (ISO 14229-1 DTC status) ---------- */
#define DTC_ST_TF (1u << 0)     /* testFailed */
#define DTC_ST_TFTOC (1u << 1)  /* testFailedThisOperationCycle */
#define DTC_ST_PDTC (1u << 2)   /* pendingDTC */
#define DTC_ST_CDTC (1u << 3)   /* confirmedDTC */
#define DTC_ST_TNCSLC (1u << 4) /* testNotCompletedSinceLastClear */
#define DTC_ST_TFSLC (1u << 5)  /* testFailedSinceLastClear */
#define DTC_ST_TNCTOC (1u << 6) /* testNotCompletedThisOperationCycle */
#define DTC_ST_WIR (1u << 7)    /* warningIndicatorRequested (지원 안 함) */

#define DTC_AVAIL_MASK 0x7Fu                        /* 지원 상태 비트: bit 0~6 (diag-spec 7절) */
#define DTC_ST_INIT (DTC_ST_TNCSLC | DTC_ST_TNCTOC) /* 0x50: 전원 켬, 삭제 직후 */

#define DTC_FORMAT_ID 0x04u /* SAE J2012-DA 형식 04 */

/* ---------- 디바운스 (카운터 기반) ---------- */
#ifndef DTC_DEBOUNCE_THRESHOLD
#define DTC_DEBOUNCE_THRESHOLD 5 /* +5면 실패 확정, −5면 통과 확정 (decisions.md) */
#endif
#define DTC_JUDGE_PERIOD_MS 10u /* 판정 주기 */

/* ---------- 고장 항목 (diag-spec 7절 표 순서) ---------- */
typedef enum
{
  DTC_POS_RANGE = 0,     /* B1601-1C 위치 센서 범위 밖  REQ-DIAG-012 */
  DTC_MOTOR_OVERCURRENT, /* B1602-19 모터 과전류        REQ-DIAG-013 */
  DTC_BCM_LOST,          /* U0140-87 BCM 메시지 누락    REQ-DIAG-014 */
  DTC_WDG_RESET,         /* U3000-47 WWDG 리셋 발생     REQ-DIAG-019 (부팅 시 1회, D-83) */
  DTC_COUNT
} dtc_id_t;

/* 10 ms 주기 판정 대상: 앞의 3개. 리셋 원인 DTC는 부팅 시 1회만 검사 */
#define DTC_MON_COUNT ((int)DTC_WDG_RESET)

typedef struct
{
  uint32_t code;  /* 3바이트 DTC (하위 24비트) */
  uint8_t status; /* DTC_ST_* */
  int8_t counter; /* 디바운스 카운터: −문턱 ~ +문턱 */
} dtc_entry_t;

void dtc_init(void);

/* 고장 검사 결과 하나를 넘긴다 (메인 루프, 판정 주기마다). failed: 1 실패, 0 통과 */
void dtc_report(dtc_id_t id, int failed);

/* 디바운스 없이 최종 결과를 바로 기록한다 (부팅 시 1회 검사하는 DTC용, D-83)
   failed: 1이면 고장 확정(FDC 127), 0이면 통과 확정(FDC −128) */
void dtc_report_final(dtc_id_t id, int failed);

/* 운전 사이클을 끝내고 새 사이클을 시작한다 (USART "cycle" 명령, D6) */
void dtc_new_cycle(void);

/* 모든 DTC를 지운다 (14 FF FF FF) */
void dtc_clear_all(void);

/* 0x19 응답용: 표의 항목 수와 항목 읽기 */
uint8_t dtc_count(void);
const dtc_entry_t* dtc_get(uint8_t index);

/* Fault Detection Counter: 카운터를 −128 ~ +127로 환산 (실험 ④, Day 13 0x19 14) */
int8_t dtc_fdc(dtc_id_t id);

/* 0x14로 지운 횟수 (측정용: 고장 주입 쪽이 삭제 시점을 알 수 있게) */
uint32_t dtc_clear_count(void);

/* ---------- Freeze Frame (Day 11, D-127~130) ---------- */
#define DTC_SNAP_LEN 11u         /* 스냅샷 데이터 길이 (DID 0x0120, diag-spec 7절) */
#define DTC_SNAP_DID 0x0120u     /* 스냅샷 데이터의 DID */
#define DTC_SNAP_REC_FIRST 0x01u /* 삭제 후 처음 testFailed가 된 순간 */
#define DTC_SNAP_REC_LAST 0x02u  /* 가장 최근 testFailed가 된 순간 */
#define DTC_SNAP_REC_ALL 0xFFu   /* 19 04 요청의 "모든 기록" */

/* testFailed 0 → 1 순간에 불린다. out에 DTC_SNAP_LEN 바이트를 채운다 (HAL 쪽이 구현) */
typedef void (*dtc_snap_fn)(uint8_t out[DTC_SNAP_LEN]);

/* 스냅샷 함수를 연결한다. NULL이면 기록하지 않는다 */
void dtc_set_snapshot_fn(dtc_snap_fn fn);

/* 기록을 읽는다. rec: DTC_SNAP_REC_FIRST / _LAST. 반환: 있으면 1 (out에 복사), 없으면 0 */
int dtc_snapshot(dtc_id_t id, uint8_t rec, uint8_t out[DTC_SNAP_LEN]);

#endif