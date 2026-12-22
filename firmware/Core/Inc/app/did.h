#ifndef APP_DID_H
#define APP_DID_H

#include <stdint.h>

/* ---------- DID 번호 (REQ-DIAG-008) ---------- */
#define DID_VIN 0xF190u        /* VINDataIdentifier (ISO 14229-1 표준 DID) */
#define DID_SW_VERSION 0xF195u /* systemSupplierECUSoftwareVersionNumber */
#define DID_WINDOW_POS 0x0101u /* 제조사 범위: 창문 위치 % (가짜 센서) */

/* ---------- 데이터 길이 ---------- */
#define DID_VIN_LEN 17u
#define DID_SW_VERSION_LEN 8u
#define DID_WINDOW_POS_LEN 1u
#define DID_SW_VERSION_STR "SW 0.4.0" /* 0xF195 응답과 부트 메시지가 함께 씀 */

/* ---------- 이 DID를 읽을 수 있는 세션 (비트) ---------- */
#define DID_SESS_DEFAULT (1u << 0)
#define DID_SESS_EXTENDED (1u << 1)
#define DID_SESS_ALL (DID_SESS_DEFAULT | DID_SESS_EXTENDED)

typedef struct
{
  uint16_t id;
  uint8_t len;                /* 응답에 실을 데이터 길이 (바이트) */
  uint8_t sessions;           /* DID_SESS_* */
  void (*read)(uint8_t* out); /* out에 len바이트를 채운다 */
} did_entry_t;

/* 표에서 DID를 찾는다. 없으면 NULL */
const did_entry_t* did_find(uint16_t id);

/* 현재 세션(UDS_SESSION_*)에서 이 DID를 읽을 수 있으면 1 */
int did_allowed(const did_entry_t* d, uint8_t session);

/* 가짜 센서 값 설정 (시험과 데모용). 100 초과는 100으로 */
void did_set_window_pos(uint8_t percent);

#endif