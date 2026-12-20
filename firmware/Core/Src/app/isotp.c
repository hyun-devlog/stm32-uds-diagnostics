/* ISO-TP (ISO 15765-2) ECU 쪽 구현. 기준: Linux net/can/isotp.c (D2) */
#include "app/isotp.h"
#include <string.h>

/* 첫 바이트 상위 4비트 = 프레임 종류 (커널 N_PCI_*) */
#define PCI_SF 0x00u
#define PCI_FF 0x10u
#define PCI_CF 0x20u
#define PCI_FC 0x30u

/* FC 상태 (커널 ISOTP_FC_*) */
#define FC_CTS   0u
#define FC_WT    1u
#define FC_OVFLW 2u

void isotp_init(isotp_t *tp, const isotp_config_t *cfg)
{
    memset(tp, 0, sizeof *tp);
    tp->cfg = *cfg;
    tp->rx_state = RX_IDLE;
    tp->tx_state = TX_IDLE;
}

/* 8바이트 프레임을 만들어 보낸다. 남는 자리는 패딩. 성공 0 */
static int send_frame(isotp_t *tp, const uint8_t *payload, uint8_t n)
{
    uint8_t f[8];
    memset(f, ISOTP_PAD_BYTE, sizeof f);
    memcpy(f, payload, n);
    return tp->cfg.can_tx(tp->cfg.tx_id, f, 8u, tp->cfg.user);
}

/* FC: 30+상태 / BS / STmin (커널 isotp_send_fc) */
static void send_fc(isotp_t *tp, uint8_t status)
{
    const uint8_t fc[3] = { (uint8_t)(PCI_FC | status), tp->cfg.rx_bs, tp->cfg.rx_stmin };
    (void)send_frame(tp, fc, 3u);
}

/* SF: 첫 바이트 하위 4비트 = 데이터 길이(SF_DL) */
static void rx_sf(isotp_t *tp, const uint8_t *data, uint8_t len)
{
    uint8_t sf_dl = data[0] & 0x0Fu;

    /* 진행 중이던 멀티 프레임 수신은 버린다 (커널 isotp_rcv_sf와 같음) */
    tp->rx_state = RX_IDLE;

    /* SF_DL이 0이거나 프레임에 실린 바이트보다 크면 버린다 */
    if (sf_dl == 0u || sf_dl > (uint8_t)(len - 1u))
        return;

    memcpy(tp->rx_buf, &data[1], sf_dl);
    tp->rx_len   = sf_dl;
    tp->rx_ready = 1u;
}

/* FF: 12비트 전체 길이(FF_DL) + 데이터 6바이트. 받으면 바로 FC를 보낸다 */
static void rx_ff(isotp_t *tp, const uint8_t *data, uint8_t len, uint32_t now_ms)
{
    uint16_t ff_dl;

    /* 진행 중이던 수신은 버린다 (커널 isotp_rcv_ff) */
    tp->rx_state = RX_IDLE;

    /* FF는 프레임을 꽉 채워야 한다 */
    if (len != 8u)
        return;

    ff_dl = (uint16_t)(((data[0] & 0x0Fu) << 8) | data[1]);

    /* FF_DL 0 = 32비트 길이 확장. 지원하지 않으므로 버퍼 부족으로 처리 */
    if (ff_dl == 0u || ff_dl > ISOTP_BUF_SIZE) {
        tp->err_overflow++;
        send_fc(tp, FC_OVFLW);
        return;
    }

    /* 길이가 FF 한 장에 실린 데이터(6)보다 짧으면 잘못된 FF (커널과 같은 기준) */
    if (ff_dl < 6u)
        return;

    memcpy(tp->rx_buf, &data[2], 6u);
    tp->rx_len      = ff_dl;
    tp->rx_idx      = 6u;
    tp->rx_sn       = 1u;
    tp->rx_bs_cnt   = 0u;
    tp->rx_ready    = 0u;
    tp->rx_state    = RX_WAIT_CF;
    tp->rx_deadline = now_ms + ISOTP_N_CR_MS;

    send_fc(tp, FC_CTS);
}

/* 마감 시각이 지났는지. uint32 넘침(약 49일)에도 맞도록 뺄셈으로 비교 */
static int time_reached(uint32_t now_ms, uint32_t deadline)
{
    return (int32_t)(now_ms - deadline) >= 0;
}

/* CF: 첫 바이트 하위 4비트 = 순번(SN), 데이터 최대 7바이트 */
static void rx_cf(isotp_t *tp, const uint8_t *data, uint8_t len, uint32_t now_ms)
{
    uint16_t remain;
    uint8_t  n;

    /* 기다리는 수신이 없으면 무시 (커널: rx.state != WAIT_DATA) */
    if (tp->rx_state != RX_WAIT_CF)
        return;

    remain = (uint16_t)(tp->rx_len - tp->rx_idx);

    /* 짧은 CF는 마지막 CF일 때만 허용 (커널 isotp_rcv_cf) */
    if (len < 8u && remain > (uint16_t)(len - 1u))
        return;

    /* 순번이 다르면 메시지 전체를 버린다. 재전송 요청은 없다 */
    if ((data[0] & 0x0Fu) != tp->rx_sn) {
        tp->err_sn++;
        tp->rx_state = RX_IDLE;
        return;
    }
    tp->rx_sn = (uint8_t)((tp->rx_sn + 1u) & 0x0Fu);   /* 15 다음은 0 */

    n = (uint8_t)(len - 1u);
    if (n > remain)
        n = (uint8_t)remain;                           /* 마지막 CF의 패딩은 버림 */
    memcpy(&tp->rx_buf[tp->rx_idx], &data[1], n);
    tp->rx_idx = (uint16_t)(tp->rx_idx + n);

    if (tp->rx_idx >= tp->rx_len) {                    /* 완성 */
        tp->rx_state = RX_IDLE;
        tp->rx_ready = 1u;
        return;
    }

    tp->rx_deadline = now_ms + ISOTP_N_CR_MS;          /* 다음 CF 마감 다시 설정 */

    /* BS개를 받을 때마다 FC를 다시 보낸다. BS 0이면 보내지 않는다 */
    if (tp->cfg.rx_bs != 0u && ++tp->rx_bs_cnt >= tp->cfg.rx_bs) {
        tp->rx_bs_cnt = 0u;
        send_fc(tp, FC_CTS);
    }
}

/* STmin 바이트 → CF 간격(ms). 커널 isotp_rcv_fc와 같은 규칙,
   단 100~900 µs(0xF1~0xF9)는 ms 시계라 1 ms로 올림 */
static uint32_t stmin_to_ms(uint8_t st)
{
    if (st <= 0x7Fu)                 return st;
    if (st >= 0xF1u && st <= 0xF9u)  return 1u;
    return 0x7Fu;                    /* 예약 값은 127 ms로 취급 */
}

/* FC: 우리가 FF를 보낸 뒤 상대가 보낸 흐름 제어 */
static void rx_fc(isotp_t *tp, const uint8_t *data, uint8_t len, uint32_t now_ms)
{
    if (tp->tx_state != TX_WAIT_FC)
        return;                      /* 기다리지 않을 때 온 FC는 무시 */

    if (len < 3u) {                  /* FS·BS·STmin 3바이트가 없으면 잘못된 FC */
        tp->err_fc_bad++;
        tp->tx_state = TX_IDLE;
        return;
    }

    /* BS·STmin은 첫 FC에서만 읽는다 (커널 기본 동작) */
    if (!tp->tx_got_fc) {
        tp->tx_got_fc = 1u;
        tp->tx_bs     = data[1];
        tp->tx_gap_ms = stmin_to_ms(data[2]);
    }

    switch (data[0] & 0x0Fu) {
    case FC_CTS:                     /* 보내도 됨: 첫 CF는 바로 */
        tp->tx_bs_cnt  = 0u;
        tp->tx_state   = TX_SENDING;
        tp->tx_next_ms = now_ms;
        break;
    case FC_WT:                      /* 기다려: N_Bs를 다시 시작 */
        tp->tx_deadline = now_ms + ISOTP_N_BS_MS;
        break;
    case FC_OVFLW:                   /* 상대 버퍼 부족: 송신 포기 */
        tp->err_fc_ovflw++;
        tp->tx_state = TX_IDLE;
        break;
    default:                         /* 예약 값 */
        tp->err_fc_bad++;
        tp->tx_state = TX_IDLE;
        break;
    }
}

/* CF 하나를 보낸다. 실패하면 상태를 바꾸지 않아 다음 poll에서 다시 시도 */
static void tx_one_cf(isotp_t *tp, uint32_t now_ms)
{
    uint8_t  cf[8];
    uint16_t remain = (uint16_t)(tp->tx_len - tp->tx_idx);
    uint8_t  n = (remain > 7u) ? 7u : (uint8_t)remain;

    cf[0] = (uint8_t)(PCI_CF | tp->tx_sn);
    memcpy(&cf[1], &tp->tx_buf[tp->tx_idx], n);
    if (send_frame(tp, cf, (uint8_t)(n + 1u)) != 0)
        return;

    tp->tx_sn  = (uint8_t)((tp->tx_sn + 1u) & 0x0Fu);
    tp->tx_idx = (uint16_t)(tp->tx_idx + n);
    /* now_ms는 1 ms 단위로 내림된 값이라 '+gap'만 하면 실제로는 gap보다
       최대 1 ms 짧아질 수 있다. STmin을 확실히 지키려고 1틱 더 기다린다 */
    tp->tx_next_ms = now_ms + tp->tx_gap_ms + (tp->tx_gap_ms ? 1u : 0u);

    if (tp->tx_idx >= tp->tx_len) {             /* 다 보냄 */
        tp->tx_state = TX_IDLE;
        return;
    }
    if (tp->tx_bs != 0u && ++tp->tx_bs_cnt >= tp->tx_bs) {
        tp->tx_state    = TX_WAIT_FC;            /* 블록 끝: 다음 FC 기다림 */
        tp->tx_deadline = now_ms + ISOTP_N_BS_MS;
    }
}

void isotp_on_can_rx(isotp_t *tp, const uint8_t *data, uint8_t len, uint32_t now_ms)
{
    if (len == 0u || len > 8u)
        return;

    switch (data[0] & 0xF0u) {
    case PCI_SF: rx_sf(tp, data, len);         break;
    case PCI_FF: rx_ff(tp, data, len, now_ms); break;
    case PCI_CF: rx_cf(tp, data, len, now_ms); break;
    case PCI_FC: rx_fc(tp, data, len, now_ms); break;
    default:     break;          /* 0x4~0xF: 정의되지 않은 종류 */
    }
}

int isotp_take(isotp_t *tp, uint8_t *out, uint16_t max, uint16_t *len)
{
    if (!tp->rx_ready || tp->rx_len > max)
        return 0;
    memcpy(out, tp->rx_buf, tp->rx_len);
    *len = tp->rx_len;
    tp->rx_ready = 0u;
    return 1;
}

void isotp_poll(isotp_t *tp, uint32_t now_ms)
{
    /* N_Cr: CF를 기다리다 마감 시각이 지나면 수신을 버린다 */
    if (tp->rx_state == RX_WAIT_CF && time_reached(now_ms, tp->rx_deadline)) {
        tp->err_timeout_cr++;
        tp->rx_state = RX_IDLE;
    }

    /* N_Bs: FC를 기다리다 마감 시각이 지나면 송신을 포기한다 */
    if (tp->tx_state == TX_WAIT_FC && time_reached(now_ms, tp->tx_deadline)) {
        tp->err_timeout_bs++;
        tp->tx_state = TX_IDLE;
    }

    /* STmin이 지났으면 CF 하나를 보낸다 (한 번에 하나: CAN 송신 메일박스가 3칸뿐) */
    if (tp->tx_state == TX_SENDING && time_reached(now_ms, tp->tx_next_ms))
        tx_one_cf(tp, now_ms);
}

isotp_result_t isotp_send(isotp_t *tp, const uint8_t *data, uint16_t len, uint32_t now_ms)
{
    uint8_t f[8];

    if (tp->tx_state != TX_IDLE)
        return ISOTP_ERR_BUSY;
    if (len == 0u || len > ISOTP_BUF_SIZE)
        return ISOTP_ERR_LEN;

    if (len <= 7u) {                             /* SF 한 장 */
        f[0] = (uint8_t)(PCI_SF | len);
        memcpy(&f[1], data, len);
        return send_frame(tp, f, (uint8_t)(len + 1u)) == 0 ? ISOTP_OK : ISOTP_ERR_TX;
    }

    /* FF: 길이 12비트 + 데이터 6바이트, 그다음 FC를 기다린다 */
    memcpy(tp->tx_buf, data, len);
    f[0] = (uint8_t)(PCI_FF | (len >> 8));
    f[1] = (uint8_t)(len & 0xFFu);
    memcpy(&f[2], data, 6u);
    if (send_frame(tp, f, 8u) != 0)
        return ISOTP_ERR_TX;

    tp->tx_len      = len;
    tp->tx_idx      = 6u;
    tp->tx_sn       = 1u;
    tp->tx_got_fc   = 0u;
    tp->tx_bs_cnt   = 0u;
    tp->tx_state    = TX_WAIT_FC;
    tp->tx_deadline = now_ms + ISOTP_N_BS_MS;
    return ISOTP_OK;
}