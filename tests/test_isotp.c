/* 맥북에서 isotp.c만 빌드해 시험한다 (D20). 하드웨어 없음 */
#include <stdio.h>
#include <string.h>
#include "app/isotp.h"

/* ---- 아주 작은 시험 도구 ---- */
static int g_fail, g_run;
#define CHECK(cond) do { g_run++; if (!(cond)) { g_fail++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

/* ---- 가짜 CAN 송신: 보낸 프레임을 기록 ---- */
typedef struct { uint32_t id; uint8_t data[8]; uint8_t len; } frame_t;
static frame_t g_tx[64];
static int     g_ntx;
static int     g_tx_fail;      /* 0보다 크면 그 횟수만큼 송신 실패를 흉내 냄 */

static int fake_can_tx(uint32_t id, const uint8_t *data, uint8_t len, void *user)
{
    (void)user;
    if (g_tx_fail > 0) { g_tx_fail--; return -1; }
    if (g_ntx < 64) {
        g_tx[g_ntx].id = id;
        g_tx[g_ntx].len = len;
        memcpy(g_tx[g_ntx].data, data, len);
        g_ntx++;
    }
    return 0;
}

static void setup(isotp_t *tp)
{
    isotp_config_t cfg = {
        .tx_id = 0x7E8, .rx_id = 0x7E0,
        .rx_bs = 0, .rx_stmin = 0,
        .can_tx = fake_can_tx, .user = NULL,
    };
    g_ntx = 0;
    isotp_init(tp, &cfg);
}

/* ---- 시험 ---- */
static void test_sf_3bytes(void)
{
    isotp_t tp; setup(&tp);
    const uint8_t f[8] = {0x03, 0x22, 0xF1, 0x90, 0xCC, 0xCC, 0xCC, 0xCC};
    uint8_t out[16]; uint16_t n = 0;

    isotp_on_can_rx(&tp, f, 8, 0);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1);
    CHECK(n == 3);
    CHECK(out[0] == 0x22 && out[1] == 0xF1 && out[2] == 0x90);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 0);   /* 한 번 꺼내면 비어야 함 */
    CHECK(g_ntx == 0);                                    /* SF 수신에는 응답 프레임 없음 */
}

static void test_sf_no_padding(void)
{
    /* Pi can-isotp 기본값처럼 패딩 없이 짧은 프레임 (Day 1 관찰: DLC 4) */
    isotp_t tp; setup(&tp);
    const uint8_t f[4] = {0x03, 0x11, 0x22, 0x33};
    uint8_t out[16]; uint16_t n = 0;

    isotp_on_can_rx(&tp, f, 4, 0);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1);
    CHECK(n == 3 && out[2] == 0x33);
}

static void test_sf_invalid(void)
{
    isotp_t tp; setup(&tp);
    uint8_t out[16]; uint16_t n = 0;

    const uint8_t zero[8] = {0x00, 1, 2, 3, 4, 5, 6, 7};     /* SF_DL 0 */
    isotp_on_can_rx(&tp, zero, 8, 0);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 0);

    const uint8_t toolong[3] = {0x05, 0x11, 0x22};          /* SF_DL 5인데 데이터 2바이트 */
    isotp_on_can_rx(&tp, toolong, 3, 0);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 0);

    const uint8_t sf7[8] = {0x07, 1, 2, 3, 4, 5, 6, 7};     /* 최대 길이 7 */
    isotp_on_can_rx(&tp, sf7, 8, 0);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1 && n == 7);
}

/* 보낸 프레임이 기대값과 같은지 (8바이트 전체) */
static int frame_is(int i, uint32_t id, const uint8_t exp[8])
{
    return i < g_ntx && g_tx[i].id == id && g_tx[i].len == 8 &&
           memcmp(g_tx[i].data, exp, 8) == 0;
}

static void test_ff_sends_fc(void)
{
    isotp_t tp; setup(&tp);
    /* 20바이트 메시지의 FF: 10 14 + 데이터 6바이트 */
    const uint8_t ff[8] = {0x10, 0x14, 1, 2, 3, 4, 5, 6};
    const uint8_t fc[8] = {0x30, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};
    uint8_t out[32]; uint16_t n = 0;

    isotp_on_can_rx(&tp, ff, 8, 100);
    CHECK(g_ntx == 1);
    CHECK(frame_is(0, 0x7E8, fc));
    CHECK(tp.rx_state == RX_WAIT_CF);
    CHECK(tp.rx_len == 20 && tp.rx_idx == 6 && tp.rx_sn == 1);
    CHECK(tp.rx_deadline == 100 + ISOTP_N_CR_MS);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 0);   /* 아직 완성 아님 */
}

static void test_ff_fc_params(void)
{
    isotp_t tp; setup(&tp);
    tp.cfg.rx_bs = 4; tp.cfg.rx_stmin = 0x0A;            /* 우리가 알려 줄 값 */
    const uint8_t ff[8] = {0x10, 0x14, 1, 2, 3, 4, 5, 6};
    const uint8_t fc[8] = {0x30, 0x04, 0x0A, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};

    isotp_on_can_rx(&tp, ff, 8, 0);
    CHECK(frame_is(0, 0x7E8, fc));
}

static void test_ff_overflow(void)
{
    isotp_t tp; setup(&tp);
    const uint8_t big[8] = {0x11, 0x2C, 1, 2, 3, 4, 5, 6};   /* FF_DL 0x12C = 300 > 256 */
    const uint8_t esc[8] = {0x10, 0x00, 0, 0, 0x10, 0, 1, 2}; /* FF_DL 0 = 32비트 확장 */
    const uint8_t ovf[8] = {0x32, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};

    isotp_on_can_rx(&tp, big, 8, 0);
    CHECK(frame_is(0, 0x7E8, ovf));
    CHECK(tp.err_overflow == 1 && tp.rx_state == RX_IDLE);

    isotp_on_can_rx(&tp, esc, 8, 0);
    CHECK(frame_is(1, 0x7E8, ovf));
    CHECK(tp.err_overflow == 2 && tp.rx_state == RX_IDLE);
}

static void test_ff_invalid(void)
{
    isotp_t tp; setup(&tp);
    const uint8_t short_frame[7] = {0x10, 0x14, 1, 2, 3, 4, 5};  /* 7바이트 FF */
    const uint8_t tiny[8] = {0x10, 0x05, 1, 2, 3, 4, 5, 6};      /* FF_DL 5 */

    isotp_on_can_rx(&tp, short_frame, 7, 0);
    isotp_on_can_rx(&tp, tiny, 8, 0);
    CHECK(g_ntx == 0);                    /* FC를 보내지 않음 */
    CHECK(tp.rx_state == RX_IDLE);
}

static void test_sf_aborts_multiframe(void)
{
    /* Q7: CF를 기다리던 중 SF가 오면 기다리던 메시지는 버리고 SF를 받는다 */
    isotp_t tp; setup(&tp);
    const uint8_t ff[8] = {0x10, 0x14, 1, 2, 3, 4, 5, 6};
    const uint8_t sf[8] = {0x02, 0x10, 0x03, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};
    uint8_t out[32]; uint16_t n = 0;

    isotp_on_can_rx(&tp, ff, 8, 0);
    isotp_on_can_rx(&tp, sf, 8, 10);
    CHECK(tp.rx_state == RX_IDLE);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1 && n == 2 && out[0] == 0x10);
}

static void test_sf_dl8_rejected(void)
{
    /* Q6: 고전 CAN에서 SF_DL 8은 첫 바이트를 빼면 7바이트뿐이라 버린다 */
    isotp_t tp; setup(&tp);
    const uint8_t f[8] = {0x08, 1, 2, 3, 4, 5, 6, 7};
    uint8_t out[16]; uint16_t n = 0;

    isotp_on_can_rx(&tp, f, 8, 0);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 0);
}

/* 0, 1, 2, ... 로 채운 메시지를 FF + CF로 쪼개 넣는다. 받은 순번을 바꿔 오류를 만들 수 있다 */
static void feed_message(isotp_t *tp, uint16_t total, uint32_t t0, int bad_cf_index)
{
    uint8_t f[8];
    uint16_t idx = 6;
    uint8_t sn = 1;
    int cf = 0;

    f[0] = (uint8_t)(0x10 | (total >> 8)); f[1] = (uint8_t)total;
    for (int i = 0; i < 6; i++) f[2 + i] = (uint8_t)i;
    isotp_on_can_rx(tp, f, 8, t0);

    while (idx < total) {
        memset(f, 0xCC, 8);
        f[0] = (uint8_t)(0x20 | (cf == bad_cf_index ? (sn + 1) & 0x0F : sn));
        for (int i = 0; i < 7 && idx < total; i++) f[1 + i] = (uint8_t)(idx++);
        isotp_on_can_rx(tp, f, 8, t0 + (uint32_t)(cf + 1));
        sn = (uint8_t)((sn + 1) & 0x0F);
        cf++;
    }
}

static int message_ok(const uint8_t *out, uint16_t n, uint16_t total)
{
    if (n != total) return 0;
    for (uint16_t i = 0; i < n; i++) if (out[i] != (uint8_t)i) return 0;
    return 1;
}

static int count_fc(void)
{
    int c = 0;
    for (int i = 0; i < g_ntx; i++) if ((g_tx[i].data[0] & 0xF0) == 0x30) c++;
    return c;
}

static void test_cf_20bytes(void)
{
    /* Q1: 20바이트 = FF 6 + CF 7 + CF 7. FC는 FF 뒤 한 번 */
    isotp_t tp; setup(&tp);
    uint8_t out[64]; uint16_t n = 0;

    feed_message(&tp, 20, 0, -1);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1);
    CHECK(message_ok(out, n, 20));
    CHECK(count_fc() == 1);
    CHECK(tp.rx_state == RX_IDLE);
}

static void test_cf_block_size(void)
{
    /* BS 2, 34바이트 = FF 6 + CF 4개. FC: FF 뒤 1번 + CF 2개 뒤 1번 = 2번 */
    isotp_t tp; setup(&tp);
    tp.cfg.rx_bs = 2;
    uint8_t out[64]; uint16_t n = 0;

    feed_message(&tp, 34, 0, -1);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1 && message_ok(out, n, 34));
    CHECK(count_fc() == 2);
}

static void test_cf_sn_wrap(void)
{
    /* 125바이트 = FF 6 + CF 17개. 순번 1..15, 0, 1 로 돌아가야 한다 */
    isotp_t tp; setup(&tp);
    uint8_t out[256]; uint16_t n = 0;

    feed_message(&tp, 125, 0, -1);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1 && message_ok(out, n, 125));
    CHECK(tp.err_sn == 0);
}

static void test_cf_sn_error(void)
{
    /* Q2: 두 번째 CF의 순번을 틀리게 → 오류 1, 수신 버림. 뒤이은 CF는 무시 */
    isotp_t tp; setup(&tp);
    uint8_t out[64]; uint16_t n = 0;

    feed_message(&tp, 34, 0, 1);
    CHECK(tp.err_sn == 1);
    CHECK(tp.rx_state == RX_IDLE);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 0);

    /* 다음 SF는 정상 수신 */
    const uint8_t sf[8] = {0x02, 0x3E, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};
    isotp_on_can_rx(&tp, sf, 8, 100);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1 && n == 2 && out[0] == 0x3E);
}

static void test_cf_short_last(void)
{
    /* 15바이트: FF 6 + CF 7 + 마지막 CF 2바이트(패딩 없이 길이 3) */
    isotp_t tp; setup(&tp);
    uint8_t out[64]; uint16_t n = 0;
    const uint8_t ff[8]  = {0x10, 0x0F, 0, 1, 2, 3, 4, 5};
    const uint8_t cf1[8] = {0x21, 6, 7, 8, 9, 10, 11, 12};
    const uint8_t cf2[3] = {0x22, 13, 14};

    isotp_on_can_rx(&tp, ff, 8, 0);
    isotp_on_can_rx(&tp, cf1, 8, 1);
    isotp_on_can_rx(&tp, cf2, 3, 2);
    CHECK(isotp_take(&tp, out, sizeof out, &n) == 1 && message_ok(out, n, 15));
}

static void test_cf_short_not_last(void)
{
    /* 마지막이 아닌데 짧은 CF는 버린다. 상태는 그대로 (커널과 같음) */
    isotp_t tp; setup(&tp);
    const uint8_t ff[8]  = {0x10, 0x14, 0, 1, 2, 3, 4, 5};
    const uint8_t cf1[4] = {0x21, 6, 7, 8};

    isotp_on_can_rx(&tp, ff, 8, 0);
    isotp_on_can_rx(&tp, cf1, 4, 1);
    CHECK(tp.rx_state == RX_WAIT_CF && tp.rx_idx == 6 && tp.rx_sn == 1);
}

static void test_cf_when_idle(void)
{
    isotp_t tp; setup(&tp);
    const uint8_t cf[8] = {0x21, 1, 2, 3, 4, 5, 6, 7};
    isotp_on_can_rx(&tp, cf, 8, 0);
    CHECK(tp.rx_state == RX_IDLE && tp.err_sn == 0 && g_ntx == 0);
}

static void test_rx_timeout(void)
{
    /* Q8: FF 뒤 CF가 오지 않으면 N_Cr(1000 ms) 뒤 버린다. CF가 오면 마감이 다시 설정된다 */
    isotp_t tp; setup(&tp);
    const uint8_t ff[8]  = {0x10, 0x14, 0, 1, 2, 3, 4, 5};
    const uint8_t cf1[8] = {0x21, 6, 7, 8, 9, 10, 11, 12};

    isotp_on_can_rx(&tp, ff, 8, 0);
    isotp_poll(&tp, 999);
    CHECK(tp.rx_state == RX_WAIT_CF);            /* 아직 */

    isotp_on_can_rx(&tp, cf1, 8, 500);           /* 마감 → 1500 */
    isotp_poll(&tp, 1499);
    CHECK(tp.rx_state == RX_WAIT_CF);
    isotp_poll(&tp, 1500);
    CHECK(tp.rx_state == RX_IDLE && tp.err_timeout_cr == 1);
}

static void test_rx_timeout_wrap(void)
{
    /* 시각이 uint32 끝에서 0으로 넘어가도 마감 비교가 맞아야 한다 */
    isotp_t tp; setup(&tp);
    const uint8_t ff[8] = {0x10, 0x14, 0, 1, 2, 3, 4, 5};
    uint32_t t0 = 0xFFFFFF00u;                   /* 넘어가기 256 ms 전 */

    isotp_on_can_rx(&tp, ff, 8, t0);
    isotp_poll(&tp, t0 + 10u);                   /* 시각은 아직 안 넘었고 마감(t0+1000)만 넘은 상태 */
    CHECK(tp.rx_state == RX_WAIT_CF);
    isotp_poll(&tp, t0 + 999u);                  /* 이미 0을 넘은 값 */
    CHECK(tp.rx_state == RX_WAIT_CF);
    isotp_poll(&tp, t0 + 1000u);
    CHECK(tp.err_timeout_cr == 1);
}

/* ---- 송신 ---- */
static uint8_t g_msg[256];
static void make_msg(uint16_t n) { for (uint16_t i = 0; i < n; i++) g_msg[i] = (uint8_t)(0x40 + i); }

static void give_fc(isotp_t *tp, uint8_t fs, uint8_t bs, uint8_t st, uint32_t t)
{
    const uint8_t fc[8] = {(uint8_t)(0x30 | fs), bs, st, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};
    isotp_on_can_rx(tp, fc, 8, t);
}

static void test_tx_sf(void)
{
    isotp_t tp; setup(&tp);
    const uint8_t rsp[3] = {0x62, 0xF1, 0x90};
    const uint8_t exp[8] = {0x03, 0x62, 0xF1, 0x90, 0xCC, 0xCC, 0xCC, 0xCC};

    CHECK(isotp_send(&tp, rsp, 3, 0) == ISOTP_OK);
    CHECK(frame_is(0, 0x7E8, exp));
    CHECK(tp.tx_state == TX_IDLE);
}

static void test_tx_len_errors(void)
{
    isotp_t tp; setup(&tp);
    CHECK(isotp_send(&tp, g_msg, 0, 0) == ISOTP_ERR_LEN);
    CHECK(isotp_send(&tp, g_msg, 257, 0) == ISOTP_ERR_LEN);
    CHECK(g_ntx == 0);
}

static void test_tx_stmin_20ms(void)
{
    /* Q10: 30바이트 = FF 6 + CF 4개, FC(BS 0, STmin 0x14=20 ms) */
    isotp_t tp; setup(&tp); make_msg(30);
    const uint8_t ff[8] = {0x10, 0x1E, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45};

    CHECK(isotp_send(&tp, g_msg, 30, 0) == ISOTP_OK);
    CHECK(frame_is(0, 0x7E8, ff) && tp.tx_state == TX_WAIT_FC);
    CHECK(isotp_send(&tp, g_msg, 30, 1) == ISOTP_ERR_BUSY);

    give_fc(&tp, 0, 0, 0x14, 10);
    isotp_poll(&tp, 10);                         /* 첫 CF는 FC 직후 */
    CHECK(g_ntx == 2 && g_tx[1].data[0] == 0x21);
    /* ms 시계는 1 ms 단위라 '20 틱 뒤'는 실제로 19 ms 남짓일 수 있다.
    STmin을 확실히 지키려고 1틱 더 기다린다: 10 + 20 + 1 = 31 */
    isotp_poll(&tp, 30);                         /* 20틱 지났지만 +1틱 안 됨 */
    CHECK(g_ntx == 2);
    isotp_poll(&tp, 31);  CHECK(g_ntx == 3 && g_tx[2].data[0] == 0x22);
    isotp_poll(&tp, 51);  CHECK(g_ntx == 3);     /* 31 + 21 = 52 전 */
    isotp_poll(&tp, 52);  CHECK(g_ntx == 4 && g_tx[3].data[0] == 0x23);
    isotp_poll(&tp, 73);  CHECK(g_ntx == 5 && g_tx[4].data[0] == 0x24);
    /* 마지막 CF: 남은 3바이트(0x5B~0x5D) + 패딩 */
    const uint8_t last[8] = {0x24, 0x5B, 0x5C, 0x5D, 0xCC, 0xCC, 0xCC, 0xCC};
    CHECK(frame_is(4, 0x7E8, last));
    CHECK(tp.tx_state == TX_IDLE);
    isotp_poll(&tp, 200); CHECK(g_ntx == 5);     /* 더 보내지 않음 */
}

static void test_tx_block_size(void)
{
    /* FC(BS 2): CF 2개 보내고 다음 FC를 기다린다 */
    isotp_t tp; setup(&tp); make_msg(34);        /* CF 4개 */

    isotp_send(&tp, g_msg, 34, 0);
    give_fc(&tp, 0, 2, 0, 1);
    isotp_poll(&tp, 1); isotp_poll(&tp, 2); isotp_poll(&tp, 3);
    CHECK(g_ntx == 3);                           /* FF + CF 2개 */
    CHECK(tp.tx_state == TX_WAIT_FC);

    give_fc(&tp, 0, 0, 5, 10);                   /* 두 번째 FC의 BS·STmin은 무시 */
    CHECK(tp.tx_bs == 2 && tp.tx_gap_ms == 0);
    isotp_poll(&tp, 10); isotp_poll(&tp, 11);
    CHECK(g_ntx == 5 && tp.tx_state == TX_IDLE);
    CHECK(g_tx[4].data[0] == 0x24);
}

static void test_tx_wait_and_timeout(void)
{
    /* Q11: FC WAIT이면 N_Bs를 다시 시작하고 계속 기다린다 */
    isotp_t tp; setup(&tp); make_msg(20);

    isotp_send(&tp, g_msg, 20, 0);
    give_fc(&tp, 1, 0, 0, 500);                  /* WAIT → 마감 1500 */
    isotp_poll(&tp, 1499);
    CHECK(tp.tx_state == TX_WAIT_FC && tp.err_timeout_bs == 0);
    isotp_poll(&tp, 1500);
    CHECK(tp.tx_state == TX_IDLE && tp.err_timeout_bs == 1);
}

static void test_tx_fc_overflow_and_bad(void)
{
    isotp_t tp; setup(&tp); make_msg(20);

    isotp_send(&tp, g_msg, 20, 0);
    give_fc(&tp, 2, 0, 0, 1);                    /* Overflow */
    CHECK(tp.tx_state == TX_IDLE && tp.err_fc_ovflw == 1);

    isotp_send(&tp, g_msg, 20, 2);
    give_fc(&tp, 7, 0, 0, 3);                    /* 예약 상태 값 */
    CHECK(tp.tx_state == TX_IDLE && tp.err_fc_bad == 1);

    isotp_send(&tp, g_msg, 20, 4);
    const uint8_t short_fc[2] = {0x30, 0x00};    /* 3바이트보다 짧음 */
    isotp_on_can_rx(&tp, short_fc, 2, 5);
    CHECK(tp.tx_state == TX_IDLE && tp.err_fc_bad == 2);
}

static void test_tx_stmin_values(void)
{
    isotp_t tp; setup(&tp); make_msg(20);
    const uint8_t st[4]  = {0x7F, 0xF5, 0x80, 0xFA};
    const uint32_t ms[4] = {127,  1,    127,  127};

    for (int i = 0; i < 4; i++) {
        setup(&tp);
        isotp_send(&tp, g_msg, 20, 0);
        give_fc(&tp, 0, 0, st[i], 0);
        CHECK(tp.tx_gap_ms == ms[i]);
    }
}

static void test_tx_retry_on_fail(void)
{
    /* CAN 송신이 실패하면(메일박스 가득) 건너뛰지 않고 다음 poll에서 다시 보낸다 */
    isotp_t tp; setup(&tp); make_msg(20);

    isotp_send(&tp, g_msg, 20, 0);
    give_fc(&tp, 0, 0, 0, 1);
    g_tx_fail = 1;
    isotp_poll(&tp, 1);
    CHECK(g_ntx == 1 && tp.tx_sn == 1);          /* 실패: 그대로 */
    isotp_poll(&tp, 2);
    CHECK(g_ntx == 2 && g_tx[1].data[0] == 0x21);
}

static void test_fc_when_not_waiting(void)
{
    isotp_t tp; setup(&tp);
    give_fc(&tp, 0, 0, 0, 0);
    CHECK(tp.tx_state == TX_IDLE && tp.err_fc_bad == 0 && g_ntx == 0);
}

int main(void)
{
    printf("test_sf_3bytes\n");     test_sf_3bytes();
    printf("test_sf_no_padding\n"); test_sf_no_padding();
    printf("test_sf_invalid\n");    test_sf_invalid();
    printf("test_sf_dl8_rejected\n");      test_sf_dl8_rejected();
    printf("test_ff_sends_fc\n");          test_ff_sends_fc();
    printf("test_ff_fc_params\n");         test_ff_fc_params();
    printf("test_ff_overflow\n");          test_ff_overflow();
    printf("test_ff_invalid\n");           test_ff_invalid();
    printf("test_sf_aborts_multiframe\n"); test_sf_aborts_multiframe();
    printf("test_cf_20bytes\n");          test_cf_20bytes();
    printf("test_cf_block_size\n");       test_cf_block_size();
    printf("test_cf_sn_wrap\n");          test_cf_sn_wrap();
    printf("test_cf_sn_error\n");         test_cf_sn_error();
    printf("test_cf_short_last\n");       test_cf_short_last();
    printf("test_cf_short_not_last\n");   test_cf_short_not_last();
    printf("test_cf_when_idle\n");        test_cf_when_idle();
    printf("test_rx_timeout\n");          test_rx_timeout();
    printf("test_rx_timeout_wrap\n");     test_rx_timeout_wrap();
    printf("test_tx_sf\n");               test_tx_sf();
    printf("test_tx_len_errors\n");       test_tx_len_errors();
    printf("test_tx_stmin_20ms\n");       test_tx_stmin_20ms();
    printf("test_tx_block_size\n");       test_tx_block_size();
    printf("test_tx_wait_and_timeout\n"); test_tx_wait_and_timeout();
    printf("test_tx_fc_overflow_and_bad\n"); test_tx_fc_overflow_and_bad();
    printf("test_tx_stmin_values\n");     test_tx_stmin_values();
    printf("test_tx_retry_on_fail\n");    test_tx_retry_on_fail();
    printf("test_fc_when_not_waiting\n"); test_fc_when_not_waiting();
    printf("\n%d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}