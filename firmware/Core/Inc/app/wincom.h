#ifndef APP_WINCOM_H
#define APP_WINCOM_H
/* wincom - BCM(Pi) ↔ 창문 ECU 협조 제어 메시지 (Day 10, D-102~114)
   HAL·RTOS를 쓰지 않는다: 시각은 호출하는 쪽이 넘긴다 (PC 단위시험용) */
#include <stdint.h>

#define WINCOM_CMD_ID 0x2A0u   /* Pi(BCM) → ECU WIN_CMD. 진단 ID보다 작게 (D-102) */
#define WINCOM_STS_ID 0x2A1u   /* ECU → Pi WIN_STS */
#define WINCOM_PERIOD_MS 50u   /* 두 메시지의 송신 주기 (D-103) */
#define WINCOM_TIMEOUT_MS 150u /* 3주기 연속 미수신 = 두절 (D-104, REQ-SAFE-002) */
#define WINCOM_CMD_DLC 5u
#define WINCOM_STS_DLC 6u

/* mode 값: 인터페이스 정의. 내부 win_mode_t 값과 따로 둔다 (D-114) */
#define WINCOM_MODE_OFF 0u
#define WINCOM_MODE_POS 1u
#define WINCOM_MODE_TEST 0x80u /* WIN_STS 전용: UART 개방 루프 시험 중 */

/* WIN_STS 바이트 3 플래그 */
#define WINCOM_STS_LIMIT 0x01u /* 끝 위치 차단 중 */
#define WINCOM_STS_LOST 0x02u  /* 통신 두절 판정 중 */
#define WINCOM_STS_WAIT 0x04u  /* 재구동 대기: 새 req_id를 받기 전 (D-105) */
#define WINCOM_STS_PINCH 0x08u /* 끼임 감지 뒤 역회전함: 새 명령 전까지 유지 (D-144) */

typedef struct
{
  uint8_t armed;     /* 첫 정상 WIN_CMD를 받았음: 이때부터 두절 감시 (D-106) */
  uint8_t have_base; /* 부팅 후 req_id 기준값을 정했음 (D-105) */
  uint8_t lost;      /* 두절 판정 중 */
  uint8_t wait_new;  /* 1: 새 req_id 전까지 재구동 안 함 */
  uint8_t req_id;    /* 마지막으로 받아들인 req_id */
  uint8_t mode;      /* 받아들인 명령: WINCOM_MODE_OFF / _POS */
  int16_t target_pm; /* 받아들인 목표 ‰ */
  uint8_t alive;     /* 마지막 alive counter (하위 4비트) */
  uint32_t last_rx_ms;
  uint32_t lost_ms; /* 두절을 판정한 시각 */
  uint32_t rx_ok, rx_bad, rx_stale, lost_n;
} wincom_t;

void wincom_init(wincom_t* w);

/* 받은 WIN_CMD 하나. 반환 1: 실행할 새 명령이 있음 (w->mode, w->target_pm) */
int wincom_rx(wincom_t* w, const uint8_t* d, uint8_t dlc, uint32_t rx_ms);

/* 주기 호출. 반환 1: 이번 호출에서 두절을 새로 판정함 → 호출한 쪽이 출력을 0으로 */
int wincom_poll(wincom_t* w, uint32_t now_ms);

/* U0140-87 판정 결과: -1 미판정(감시 시작 전), 0 통과, 1 실패 */
int8_t wincom_dtc_result(const wincom_t* w);

/* WIN_STS 6바이트를 만든다. mode는 WINCOM_MODE_* 값 */
void wincom_build_sts(uint8_t out[WINCOM_STS_DLC], uint8_t mode, int16_t pos_pm, uint8_t flags, uint8_t req_id,
                      uint8_t alive);

#endif