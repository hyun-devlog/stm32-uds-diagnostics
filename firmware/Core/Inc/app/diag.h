#ifndef APP_DIAG_H
#define APP_DIAG_H

#include <stdint.h>
#include "app/can_drv.h" /* can_frame_t */
#include "app/uds.h"     /* sec_rng_fn, uds_routine_fn (Day 11) */

/* 진단 CAN ID (diag-spec 1절) */
#define DIAG_PHYS_RX_ID 0x7E0u /* 물리 주소 요청 */
#define DIAG_FUNC_RX_ID 0x7DFu /* 기능 주소 요청 */
#define DIAG_TX_ID 0x7E8u      /* 응답 */

typedef struct
{
  uint32_t req_phys; /* 물리 주소로 완성된 요청 수 */
  uint32_t req_func; /* 기능 주소로 받은 요청 수 (SF만) */
  uint32_t func_bad; /* 기능 주소로 온, SF가 아닌 프레임 */
  uint32_t rsp_sent; /* 응답 송신을 시작한 수 */
  uint32_t rsp_busy; /* 이전 응답을 보내는 중이라 버린 응답 */
  uint32_t rsp_err;  /* 첫 프레임 송신 실패 */
} diag_stats_t;

void diag_init(void);

/* 0x27 난수 함수와 0x31 원점 설정 콜백을 연결한다 (Day 11, D-121·125).
   rng가 NULL이면 27 01 → 0x22 */
void diag_set_hooks(sec_rng_fn rng, uds_routine_fn zero_pos);

/* 링 버퍼에서 꺼낸 프레임 하나를 넘긴다 (메인 루프) */
void diag_on_frame(const can_frame_t* f, uint32_t now_ms);

/* 메인 루프에서 매번 부른다: ISO-TP 타이머와 CF 송신, 완성된 요청 처리, S3 */
void diag_poll(uint32_t now_ms);

const diag_stats_t* diag_stats(void);

/* STmin이 지나 지금 보내야 할 CF가 남아 있으면 1 (D-77, diagTask의 CF 연속 송신용) */
int diag_cf_due(uint32_t now_ms);

#endif