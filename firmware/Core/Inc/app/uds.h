#ifndef APP_UDS_H
#define APP_UDS_H

#include <stdint.h>

/* 진단 세션 (diagnosticSessionType) */
#define UDS_SESSION_DEFAULT 0x01u
#define UDS_SESSION_EXTENDED 0x03u

/* 부정 응답 코드 (NRC) - 오늘 쓰는 것만 */
#define UDS_NRC_SNS 0x11u     /* serviceNotSupported */
#define UDS_NRC_SFNS 0x12u    /* subFunctionNotSupported */
#define UDS_NRC_IMLOIF 0x13u  /* incorrectMessageLengthOrInvalidFormat */
#define UDS_NRC_CNC 0x22u     /* conditionsNotCorrect */
#define UDS_NRC_SFNSIAS 0x7Eu /* subFunctionNotSupportedInActiveSession */
#define UDS_NRC_SNSIAS 0x7Fu  /* serviceNotSupportedInActiveSession */

#define UDS_NEG_RSP_SID 0x7Fu /* 부정 응답 첫 바이트 */
#define UDS_SPRMIB 0x80u      /* 서브 기능 바이트의 suppressPosRspMsgIndicationBit */
#define UDS_RESET_HARD 0x01u  /* ECUReset 서브 기능 hardReset */

/* 시간 (py-uds 지식 베이스 기본값) */
#define UDS_S3_MS 5000u     /* 요청이 없으면 기본 세션으로 돌아가는 시간 */
#define UDS_P2_MS 50u       /* 0x10 응답에 알려 줄 P2Server_max (ms) */
#define UDS_P2STAR_MS 5000u /* 0x10 응답에 알려 줄 P2*Server_max (ms, 응답에는 10 ms 단위) */

#define UDS_RSP_MAX 256u /* 응답 최대 길이: ISO-TP 버퍼(ISOTP_BUF_SIZE)와 같게 */

#define UDS_NRC_RTL 0x14u /* responseTooLong */                                             /* UDS_NRC_IMLOIF 아래 */
#define UDS_NRC_ROOR 0x31u /* requestOutOfRange */                                          /* UDS_NRC_SFNSIAS 위 */
#define UDS_RDBI_MAX_DID 4u /* 0x22 한 요청의 DID 개수 상한 (AUTOSAR DcmDspMaxDidToRead) */ /* UDS_RSP_MAX 아래 */

typedef struct
{
  uint8_t session;      /* 현재 세션 */
  uint32_t s3_deadline; /* 기본 세션이 아닐 때만 의미 있음 */
  uint8_t reset_req;    /* 0: 없음, 그 밖: 수락한 리셋 종류 (응답이 나간 뒤 diag가 실행) */

  /* 통계 (시험과 진단용) */
  uint32_t cnt_s3_timeout; /* S3 만료로 기본 세션에 돌아간 횟수 */
} uds_t;

void uds_init(uds_t* u);

/* 요청 하나를 처리한다.
   반환: 1이면 rsp[0..*rsp_len-1]을 보낸다, 0이면 아무것도 보내지 않는다(억제).
   functional: 1이면 기능 주소(0x7DF)로 온 요청 */
int uds_handle(uds_t* u, const uint8_t* req, uint16_t len, uint8_t functional, uint32_t now_ms, uint8_t* rsp,
               uint16_t* rsp_len);

/* 메인 루프에서 매번 부른다. S3 만료를 확인한다 */
void uds_poll(uds_t* u, uint32_t now_ms);

#endif