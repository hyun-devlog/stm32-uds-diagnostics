#ifndef APP_UDS_H
#define APP_UDS_H

#include <stdint.h>
#include "app/security.h"

/* 진단 세션 (diagnosticSessionType) */
#define UDS_SESSION_DEFAULT 0x01u
#define UDS_SESSION_EXTENDED 0x03u

/* 부정 응답 코드 (NRC) */
#define UDS_NRC_SNS 0x11u     /* serviceNotSupported */
#define UDS_NRC_SFNS 0x12u    /* subFunctionNotSupported */
#define UDS_NRC_IMLOIF 0x13u  /* incorrectMessageLengthOrInvalidFormat */
#define UDS_NRC_RTL 0x14u     /* responseTooLong */
#define UDS_NRC_CNC 0x22u     /* conditionsNotCorrect */
#define UDS_NRC_RSE 0x24u     /* requestSequenceError (Day 11) */
#define UDS_NRC_ROOR 0x31u    /* requestOutOfRange */
#define UDS_NRC_SAD 0x33u     /* securityAccessDenied (Day 11) */
#define UDS_NRC_IK 0x35u      /* invalidKey (Day 11) */
#define UDS_NRC_ENOA 0x36u    /* exceededNumberOfAttempts (Day 11) */
#define UDS_NRC_RTDNE 0x37u   /* requiredTimeDelayNotExpired (Day 11) */
#define UDS_NRC_SFNSIAS 0x7Eu /* subFunctionNotSupportedInActiveSession */
#define UDS_NRC_SNSIAS 0x7Fu  /* serviceNotSupportedInActiveSession */

#define UDS_NEG_RSP_SID 0x7Fu /* 부정 응답 첫 바이트 */
#define UDS_SPRMIB 0x80u      /* 서브 기능 바이트의 suppressPosRspMsgIndicationBit */
#define UDS_RESET_HARD 0x01u  /* ECUReset 서브 기능 hardReset */

/* 시간 (py-uds 지식 베이스 기본값) */
#define UDS_S3_MS 5000u     /* 요청이 없으면 기본 세션으로 돌아가는 시간 */
#define UDS_P2_MS 50u       /* 0x10 응답에 알려 줄 P2Server_max (ms) */
#define UDS_P2STAR_MS 5000u /* 0x10 응답에 알려 줄 P2*Server_max (ms, 응답에는 10 ms 단위) */

#define UDS_RSP_MAX 256u    /* 응답 최대 길이: ISO-TP 버퍼(ISOTP_BUF_SIZE)와 같게 */
#define UDS_RDBI_MAX_DID 4u /* 0x22 한 요청의 DID 개수 상한 (AUTOSAR DcmDspMaxDidToRead) */

/* 0x31 RoutineControl (Day 11, D-118) */
#define UDS_RID_ZERO_POS 0x0201u /* 창문 위치 원점 설정 */

/* 원점 설정 콜백: 0이면 수행(요청 접수), 0이 아니면 조건 불만족(0x22) (D-125) */
typedef int (*uds_routine_fn)(void);

typedef struct
{
  uint8_t session;         /* 현재 세션 */
  uint32_t s3_deadline;    /* 기본 세션이 아닐 때만 의미 있음 */
  uint8_t reset_req;       /* 0: 없음, 그 밖: 수락한 리셋 종류 (응답이 나간 뒤 diag가 실행) */
  sec_t sec;               /* 0x27 보안 상태 (Day 11) */
  uds_routine_fn zero_pos; /* NULL이면 0x31 RID 0x0201에 0x22 */
  uint32_t now_ms;         /* 처리 중인 요청의 시각 (서비스 함수가 씀, Day 11) */

  /* 통계 (시험과 진단용) */
  uint32_t cnt_s3_timeout; /* S3 만료로 기본 세션에 돌아간 횟수 */
} uds_t;

/* 부팅 시 한 번. 보안 지연은 tick 0부터 10 s, 즉 부팅 후 약 10 s까지 (D-120) */
void uds_init(uds_t* u);

/* 난수 함수와 원점 설정 콜백을 연결한다. 연결 전에는 27 01 → 0x22, 31 01 02 01 → 0x22 */
void uds_set_hooks(uds_t* u, sec_rng_fn rng, uds_routine_fn zero_pos);

/* 요청 하나를 처리한다.
   반환: 1이면 rsp[0..*rsp_len-1]을 보낸다, 0이면 아무것도 보내지 않는다(억제).
   functional: 1이면 기능 주소(0x7DF)로 온 요청 */
int uds_handle(uds_t* u, const uint8_t* req, uint16_t len, uint8_t functional, uint32_t now_ms, uint8_t* rsp,
               uint16_t* rsp_len);

/* 메인 루프에서 매번 부른다. S3 만료를 확인한다 */
void uds_poll(uds_t* u, uint32_t now_ms);

#endif