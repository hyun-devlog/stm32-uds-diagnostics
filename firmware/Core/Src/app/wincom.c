#include "app/wincom.h"
#include <string.h>

void wincom_init(wincom_t *w)
{
    memset(w, 0, sizeof *w);
    w->wait_new = 1u;        /* 부팅 직후에도 새 명령 전에는 움직이지 않는다 (REQ-SAFE-001) */
}

int wincom_rx(wincom_t *w, const uint8_t *d, uint8_t dlc, uint32_t rx_ms)
{
    uint16_t tgt;
    uint8_t  alive;

    if (dlc < WINCOM_CMD_DLC) { w->rx_bad++; return 0; }
    tgt = (uint16_t)((uint16_t)d[1] | ((uint16_t)d[2] << 8));
    if (d[0] > WINCOM_MODE_POS || tgt > 1000u) { w->rx_bad++; return 0; }

    alive = (uint8_t)(d[4] & 0x0Fu);
    if (w->rx_ok > 0u && alive == w->alive)
        w->rx_stale++;           /* 기록만 한다. 카운터 정지 판정은 아직 없음 (T10-2) */
    w->alive      = alive;
    w->rx_ok++;
    w->last_rx_ms = rx_ms;
    w->armed      = 1u;
    w->lost       = 0u;          /* 통신은 복구. 재구동은 새 req_id가 올 때까지 기다림 */

    if (!w->have_base) {         /* 부팅 후 첫 프레임: 리셋 전 명령일 수 있으므로 기준값만 */
        w->have_base = 1u;
        w->req_id    = d[3];
        return 0;
    }
    if (d[3] == w->req_id)
        return 0;                /* 같은 명령의 주기 반복 */

    w->req_id    = d[3];
    w->mode      = d[0];
    w->target_pm = (int16_t)tgt;
    w->wait_new  = 0u;
    return 1;
}

int wincom_poll(wincom_t *w, uint32_t now_ms)
{
    if (!w->armed || w->lost)
        return 0;
    /* 수신 시각은 ISR에서 찍으므로 now보다 1 ms 늦을 수 있다: 음수는 "방금 받음"으로 본다 */
    if ((int32_t)(now_ms - w->last_rx_ms) < (int32_t)WINCOM_TIMEOUT_MS)
        return 0;
    w->lost     = 1u;
    w->wait_new = 1u;
    w->lost_ms  = now_ms;
    w->lost_n++;
    return 1;
}

int8_t wincom_dtc_result(const wincom_t *w)
{
    if (!w->armed)
        return -1;
    return w->lost ? 1 : 0;
}

void wincom_build_sts(uint8_t out[WINCOM_STS_DLC], uint8_t mode, int16_t pos_pm,
                      uint8_t flags, uint8_t req_id, uint8_t alive)
{
    uint16_t p = (pos_pm < 0) ? 0u : (uint16_t)pos_pm;

    out[0] = mode;
    out[1] = (uint8_t)(p & 0xFFu);
    out[2] = (uint8_t)(p >> 8);
    out[3] = flags;
    out[4] = req_id;
    out[5] = (uint8_t)(alive & 0x0Fu);
}