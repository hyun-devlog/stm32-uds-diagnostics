#include "check.h"
#include "../boot_uds.h"

#define T0 20000u                        /* 부팅 지연 10초가 끝난 시각 */
static uint8_t  g_r[256];
static uint16_t g_n;
static int      g_sent, g_rng_bad, g_left;

static uint32_t rng(void)     { return g_rng_bad ? 0u : 0x11223344u; }
static int      rng_bad(void) { return g_rng_bad; }

/* 오래 걸리는 가짜 작업 두 가지 */
static uint8_t slow(uint8_t *r, uint16_t *n)   { if (g_left-- > 0) return BU_WAIT;    r[0] = 0x71u; *n = 1u; return 0u; }
static uint8_t sector(uint8_t *r, uint16_t *n) { if (g_left-- > 0) return BU_PENDING; r[0] = 0x71u; *n = 1u; return 0u; }
static uint8_t svc_31(boot_uds_t *u, const uint8_t *q, uint16_t len, uint8_t *r, uint16_t *n)
{
    (void)len; (void)r; (void)n;
    u->pend = (q[1] == 1u) ? slow : sector;
    return BU_PENDING;
}
static const bu_svc_t k_svc[] = { { 0x31u, svc_31 } };

static void req(boot_uds_t *u, uint32_t now, const uint8_t *d, uint16_t len) { g_n = 0; g_sent = boot_uds_handle(u, d, len, now, g_r, &g_n); }
#define REQ(u, t, ...) do { const uint8_t d_[] = { __VA_ARGS__ }; req(u, t, d_, sizeof d_); } while (0)
#define NRC(sid, x) (g_sent && g_n == 3u && g_r[0] == 0x7Fu && g_r[1] == (sid) && g_r[2] == (x))

static void setup(boot_uds_t *u) { g_rng_bad = 0; boot_uds_init(u, 0u, rng, rng_bad, k_svc, 1u); }
static void unlock(boot_uds_t *u)
{
    uint32_t k;
    REQ(u, T0, 0x10, 0x02);
    REQ(u, T0, 0x27, 0x01);
    CHECK(g_sent && g_r[0] == 0x67u && g_n == 6u);
    k = sec_compute_key(0x11223344u);
    REQ(u, T0, 0x27, 0x02, (uint8_t)(k >> 24), (uint8_t)(k >> 16), (uint8_t)(k >> 8), (uint8_t)k);
    CHECK(g_sent && g_r[0] == 0x67u && g_n == 2u);
}

static void test_guard(void)             /* 세션과 보안이 먼저 */
{
    boot_uds_t u; setup(&u);
    REQ(&u, T0, 0x31, 0x01); CHECK(NRC(0x31, 0x7F));
    REQ(&u, T0, 0x27, 0x01); CHECK(NRC(0x27, 0x7F));
    REQ(&u, T0, 0x10, 0x03); CHECK(NRC(0x10, 0x12));
    REQ(&u, T0, 0x10, 0x02); CHECK(g_r[0] == 0x50u && g_n == 6u);
    REQ(&u, T0, 0x31, 0x01); CHECK(NRC(0x31, 0x33));
    REQ(&u, T0, 0x22, 0xF1, 0x95); CHECK(NRC(0x22, 0x11));
}

static void test_bad_rng(void)           /* 난수가 고장 나면 Seed를 주지 않음 */
{
    boot_uds_t u; setup(&u); g_rng_bad = 1;
    REQ(&u, T0, 0x10, 0x02);
    REQ(&u, T0, 0x27, 0x01); CHECK(NRC(0x27, 0x22));
    CHECK(u.sec.seed_valid == 0u);
}

static void test_slow_keeps_session(void)   /* 6초 걸려도 세션과 보안 유지 */
{
    boot_uds_t u; int n78 = 0;
    setup(&u); unlock(&u);
    g_left = 6000;
    REQ(&u, T0, 0x31, 0x01); CHECK(NRC(0x31, 0x78));
    for (uint32_t t = T0 + 1u; t <= T0 + 6001u; t++) {
        g_sent = boot_uds_poll(&u, t, g_r, &g_n);
        if (NRC(0x31, 0x78)) n78++;
    }
    CHECK(n78 == 3);                     /* 2, 4, 6초 */
    CHECK(g_sent && g_r[0] == 0x71u);
    (void)boot_uds_poll(&u, T0 + 6001u + BU_S3_MS - 1u, g_r, &g_n);
    CHECK(u.session == 2u && sec_unlocked(&u.sec));
    (void)boot_uds_poll(&u, T0 + 6001u + BU_S3_MS, g_r, &g_n);
    CHECK(u.session == 1u && !sec_unlocked(&u.sec));
}

static void test_tick_stopped(void)      /* 시각이 멈춰도 부를 때마다 0x78 */
{
    boot_uds_t u; setup(&u); unlock(&u);
    g_left = 2;
    REQ(&u, T0, 0x31, 0x02); CHECK(NRC(0x31, 0x78));
    for (int i = 0; i < 2; i++) { g_sent = boot_uds_poll(&u, T0, g_r, &g_n); CHECK(NRC(0x31, 0x78)); }
    REQ(&u, T0, 0x3E, 0x00); CHECK(g_sent == 0);     /* 작업 중에는 받지 않음 */
    g_sent = boot_uds_poll(&u, T0, g_r, &g_n);
    CHECK(g_sent && g_r[0] == 0x71u);
}

int main(void)
{
    test_guard(); test_bad_rng(); test_slow_keeps_session(); test_tick_stopped();
    return DONE();
}