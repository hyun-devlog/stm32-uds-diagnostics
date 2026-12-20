#ifndef APP_ISOTP_H
#define APP_ISOTP_H

#include <stdint.h>

/* ---- 설정값 ---- */
#define ISOTP_BUF_SIZE 256u  /* 한 메시지 최대 길이 (FF_DL 12비트 중 일부만 지원) */
#define ISOTP_PAD_BYTE 0xCCu /* 패딩 값: 커널 기본값과 같게 */
#define ISOTP_N_BS_MS 1000u  /* FC 기다리기 타임아웃 (커널 ISOTP_FC_TIMEOUT) */
#define ISOTP_N_CR_MS 1000u  /* CF 기다리기 타임아웃 (커널 ISOTP_FC_TIMEOUT) */

/* ---- 결과 코드 ---- */
typedef enum
{
  ISOTP_OK = 0,
  ISOTP_ERR_BUSY, /* 송신 중에 또 송신 요청 */
  ISOTP_ERR_LEN,  /* 길이 0 또는 버퍼보다 큼 */
  ISOTP_ERR_TX,   /* CAN 송신 함수가 실패 */
} isotp_result_t;

/* CAN 프레임 하나를 보내는 함수. 성공 0, 실패 0이 아닌 값 */
typedef int (*isotp_can_tx_fn)(uint32_t id, const uint8_t* data, uint8_t len, void* user);

typedef struct
{
  uint32_t tx_id;   /* 우리가 보내는 ID (예: 0x7E8) */
  uint32_t rx_id;   /* 우리가 받는 ID (예: 0x7E0) */
  uint8_t rx_bs;    /* 우리가 FC로 알려 줄 BS */
  uint8_t rx_stmin; /* 우리가 FC로 알려 줄 STmin (원래 바이트 값) */
  isotp_can_tx_fn can_tx;
  void* user; /* can_tx에 그대로 넘겨 줄 값 */
} isotp_config_t;

typedef enum
{
  RX_IDLE,
  RX_WAIT_CF
} isotp_rx_state_t;
typedef enum
{
  TX_IDLE,
  TX_WAIT_FC,
  TX_SENDING
} isotp_tx_state_t;

typedef struct
{
  isotp_config_t cfg;

  /* 수신 */
  isotp_rx_state_t rx_state;
  uint8_t rx_buf[ISOTP_BUF_SIZE];
  uint16_t rx_len;      /* 받을 전체 길이 */
  uint16_t rx_idx;      /* 지금까지 받은 길이 */
  uint8_t rx_sn;        /* 다음에 기대하는 SN */
  uint8_t rx_bs_cnt;    /* 이번 블록에서 받은 CF 수 */
  uint32_t rx_deadline; /* N_Cr 마감 시각 (ms) */
  uint8_t rx_ready;     /* 완성된 메시지가 있으면 1 */

  /* 송신 */
  isotp_tx_state_t tx_state;
  uint8_t tx_buf[ISOTP_BUF_SIZE];
  uint16_t tx_len;
  uint16_t tx_idx;
  uint8_t tx_sn;
  uint8_t tx_got_fc; /* 첫 FC를 받았으면 1 (BS·STmin은 첫 FC에서만 읽음) */
  uint8_t tx_bs;     /* 상대가 준 BS */
  uint8_t tx_bs_cnt;
  uint32_t tx_gap_ms;   /* 상대가 준 STmin을 ms로 바꾼 값 */
  uint32_t tx_next_ms;  /* 다음 CF를 보내도 되는 시각 */
  uint32_t tx_deadline; /* N_Bs 마감 시각 */

  /* 통계 (시험과 진단용) */
  uint32_t err_sn;         /* 순번 오류 */
  uint32_t err_timeout_cr; /* CF 기다리다 타임아웃 */
  uint32_t err_timeout_bs; /* FC 기다리다 타임아웃 */
  uint32_t err_overflow;   /* 버퍼보다 긴 FF를 받아 FC Overflow 보냄 */
  uint32_t err_fc_ovflw;   /* 상대가 FC Overflow를 보냄 */
  uint32_t err_fc_bad;     /* 너무 짧거나 상태 값이 잘못된 FC */
} isotp_t;

void isotp_init(isotp_t* tp, const isotp_config_t* cfg);
void isotp_on_can_rx(isotp_t* tp, const uint8_t* data, uint8_t len, uint32_t now_ms);
void isotp_poll(isotp_t* tp, uint32_t now_ms);
isotp_result_t isotp_send(isotp_t* tp, const uint8_t* data, uint16_t len, uint32_t now_ms);
int isotp_take(isotp_t* tp, uint8_t* out, uint16_t max, uint16_t* len);

#endif