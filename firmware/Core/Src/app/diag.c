#include "app/diag.h"
#include "app/isotp.h"
#include "app/uds.h"
#include "app/dtc.h"
#include <stddef.h>


#define DIAG_RESET_WAIT_MS 100u     /* 응답 송신 완료를 기다리는 최대 시간 */

static isotp_t      s_tp;                    /* 물리 주소 채널 (0x7E0 → 0x7E8) */
static uds_t        s_uds;
static uint8_t      s_req[ISOTP_BUF_SIZE];
static uint8_t      s_rsp[UDS_RSP_MAX];
static diag_stats_t s_st;
static uint8_t  s_reset_wait;       /* 1: 0x11을 수락했고 송신 완료를 기다리는 중 */
static uint32_t s_reset_t0;         /* 수락한 시각 */

/* ISO-TP가 프레임 하나를 보낼 때 부르는 함수 → CAN 드라이버로 */
static int tx_adapter(uint32_t id, const uint8_t *data, uint8_t len, void *user)
{
    (void)user;
    return can_drv_send(id, data, len);
}

/* 0x11 리셋을 실제로 수행한다. HAL을 쓰므로 main.c가 구현한다.
   type: 리셋 종류, tx_done: 1이면 응답 송신 완료를 확인한 뒤, waited_ms: 수락부터 걸린 시간 */
void diag_reset_hook(uint8_t type, uint8_t tx_done, uint32_t waited_ms);

void diag_init(void)
{
    const isotp_config_t cfg = {
        .tx_id    = DIAG_TX_ID,
        .rx_id    = DIAG_PHYS_RX_ID,
        .rx_bs    = 0u,          /* FC로 알려 줄 BS: 0 = 블록 없이 끝까지 */
        .rx_stmin = 0u,          /* FC로 알려 줄 STmin: 0 ms */
        .can_tx   = tx_adapter,
        .user     = NULL,
    };
    isotp_init(&s_tp, &cfg);
    uds_init(&s_uds);
    dtc_init();
    s_reset_wait = 0u;
}

void diag_set_hooks(sec_rng_fn rng, uds_routine_fn zero_pos)
{
    uds_set_hooks(&s_uds, rng, zero_pos);
}

/* 요청 하나를 UDS로 처리하고, 보낼 응답이 있으면 ISO-TP로 보낸다 */
static void handle_request(const uint8_t *req, uint16_t len, uint8_t functional, uint32_t now_ms)
{
    uint16_t rsp_len = 0u;
    isotp_result_t r;

    if (uds_handle(&s_uds, req, len, functional, now_ms, s_rsp, &rsp_len)) {
        r = isotp_send(&s_tp, s_rsp, rsp_len, now_ms);
        if (r == ISOTP_OK)            s_st.rsp_sent++;
        else if (r == ISOTP_ERR_BUSY) s_st.rsp_busy++;
        else                          s_st.rsp_err++;
    }

    /* 0x11을 수락했으면(응답을 억제했어도) 송신 완료를 기다리기 시작 */
    if (s_uds.reset_req != 0u && !s_reset_wait) {
        s_reset_wait = 1u;
        s_reset_t0   = now_ms;
    }
}

void diag_on_frame(const can_frame_t *f, uint32_t now_ms)
{
    if (f->id == DIAG_PHYS_RX_ID) {
        isotp_on_can_rx(&s_tp, f->data, f->dlc, now_ms);   /* 완성되면 diag_poll이 꺼냄 */
        return;
    }
    if (f->id == DIAG_FUNC_RX_ID) {
        /* 기능 주소 요청은 SF만 쓴다 (ISO 15765-2): PCI 상위 4비트 0, 길이 1~7 */
        uint8_t sf_dl = (uint8_t)(f->data[0] & 0x0Fu);
        if (f->dlc >= 2u && (f->data[0] & 0xF0u) == 0x00u &&
            sf_dl >= 1u && sf_dl <= (uint8_t)(f->dlc - 1u)) {
            s_st.req_func++;
            handle_request(&f->data[1], sf_dl, 1u, now_ms);
        } else {
            s_st.func_bad++;
        }
    }
}

void diag_poll(uint32_t now_ms)
{
    uint16_t len;

    isotp_poll(&s_tp, now_ms);
    if (isotp_take(&s_tp, s_req, (uint16_t)sizeof s_req, &len)) {
        s_st.req_phys++;
        handle_request(s_req, len, 0u, now_ms);
    }
    uds_poll(&s_uds, now_ms);
    /* 응답이 버스로 나갔거나(SWS_Dcm_00594) 시간이 다 되면 리셋 */
    if (s_reset_wait) {
        uint32_t waited = now_ms - s_reset_t0;
        int done = (s_tp.tx_state == TX_IDLE) && can_drv_tx_idle();
        if (done || waited >= DIAG_RESET_WAIT_MS)
            diag_reset_hook(s_uds.reset_req, (uint8_t)done, waited);
    }
}

const diag_stats_t *diag_stats(void) { return &s_st; }

int diag_cf_due(uint32_t now_ms)
{
    /* isotp.c time_reached와 같은 비교 (틱 넘침에도 안전) */
    return (s_tp.tx_state == TX_SENDING) && ((int32_t)(now_ms - s_tp.tx_next_ms) >= 0);
}