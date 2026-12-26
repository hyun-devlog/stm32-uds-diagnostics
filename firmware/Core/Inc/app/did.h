#ifndef APP_DID_H
#define APP_DID_H

#include <stdint.h>

/* ---------- DID 번호 (REQ-DIAG-008) ---------- */
#define DID_VIN 0xF190u        /* VINDataIdentifier (ISO 14229-1 표준 DID) */
#define DID_SW_VERSION 0xF195u /* systemSupplierECUSoftwareVersionNumber */
#define DID_WINDOW_POS 0x0101u /* 제조사 범위: 창문 위치 % (가짜 센서) */
#define DID_RESOURCES 0x0102u  /* 제조사 범위: 스택·힙 최소 여유 (D-87) */
#define DID_SELFTEST 0x0103u   /* 제조사 범위: 시작 시 자가 점검 결과 (D-90) */

/* ---------- 데이터 길이 ---------- */
#define DID_VIN_LEN 17u
#define DID_SW_VERSION_LEN 8u
#define DID_WINDOW_POS_LEN 1u
#define DID_RESOURCES_LEN 10u
#define DID_SELFTEST_LEN 17u

/* ---------- 이 DID를 읽을 수 있는 세션 (비트) ---------- */
#define DID_SESS_DEFAULT (1u << 0)
#define DID_SESS_EXTENDED (1u << 1)
#define DID_SESS_ALL (DID_SESS_DEFAULT | DID_SESS_EXTENDED)

#define DID_SW_VERSION_STR "SW 0.4.0" /* 0xF195 응답과 부트 메시지가 함께 씀 */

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

/* 자원 여유량 설정: diag, fault, log, super 스택 최소 여유(B), 힙 최소 여유(B) (D-87) */
void did_set_resources(const uint16_t v[5]);

/* 자가 점검 결과 설정 (부팅 시 1회, 스케줄러 시작 전) (D-90) */
void did_set_selftest(uint8_t ram_pass, uint32_t ram_us, uint32_t crc, uint32_t len, uint32_t crc_us);

#endif