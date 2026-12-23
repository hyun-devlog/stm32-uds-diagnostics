#include "app/diag.h"
#include "app/isotp.h"
#include "app/uds.h"
#include "app/dtc.h"
#include <stddef.h>

static isotp_t      s_tp;                    /* 물리 주소 채널 (0x7E0 → 0x7E8) */
static uds_t        s_uds;
static uint8_t      s_req[ISOTP_BUF_SIZE];
static uint8_t      s_rsp[UDS_RSP_MAX];
static diag_stats_t s_st;

/* ISO-TP가 프레임 하나를 보낼 때 부르는 함수 → CAN 드라이버로 */
static int tx_adapter(uint32_t id, const uint8_t *data, uint8_t len, void *user)
{
    (void)user;
    return can_drv_send(id, data, len);
}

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
}

/* 요청 하나를 UDS로 처리하고, 보낼 응답이 있으면 ISO-TP로 보낸다 */
static void handle_request(const uint8_t *req, uint16_t len, uint8_t functional, uint32_t now_ms)
{
    uint16_t rsp_len = 0u;
    isotp_result_t r;

    if (!uds_handle(&s_uds, req, len, functional, now_ms, s_rsp, &rsp_len))
        return;                                       /* 응답 억제 */

    r = isotp_send(&s_tp, s_rsp, rsp_len, now_ms);
    if (r == ISOTP_OK)            s_st.rsp_sent++;
    else if (r == ISOTP_ERR_BUSY) s_st.rsp_busy++;
    else                          s_st.rsp_err++;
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
}

const diag_stats_t *diag_stats(void) { return &s_st; }