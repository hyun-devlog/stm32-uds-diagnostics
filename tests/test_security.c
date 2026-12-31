/* SecurityAccess 단위시험 (맥북 호스트)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_security.c firmware/Core/Src/app/security.c -o build_test/test_security */
#include <stdio.h>
#include "app/security.h"

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

/* 시험용 난수: 정해진 값을 차례로 돌려준다 */
static uint32_t g_rng_vals[8];
static unsigned g_rng_i;
static uint32_t rng_seq(void) { return g_rng_vals[g_rng_i++ & 7u]; }

#define T0 20000u   /* 부팅 지연(0 + 10 s)이 끝난 뒤 */

static void be32(uint32_t v, uint8_t o[4])
{
    o[0] = (uint8_t)(v >> 24); o[1] = (uint8_t)(v >> 16); o[2] = (uint8_t)(v >> 8); o[3] = (uint8_t)v;
}
static uint32_t rd32(const uint8_t b[4])
{
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

static void setup(sec_t *s)
{
    g_rng_vals[0] = 0x11223344u; g_rng_vals[1] = 0xCAFEBABEu; g_rng_vals[2] = 0x0BADF00Du;
    g_rng_vals[3] = 0x0F0F0F0Fu; g_rng_vals[4] = 0x01020304u; g_rng_vals[5] = 0xA5A5A5A5u;
    g_rng_vals[6] = 0x5A5A5A5Au; g_rng_vals[7] = 0xDEADBEEFu;
    g_rng_i = 0u;
    sec_init(s, 0u, rng_seq);
}

/* 올바른 Key로 해제까지 */
static uint8_t unlock(sec_t *s, uint32_t now)
{
    uint8_t seed[4], key[4];
    if (sec_request_seed(s, now, seed) != 0u) return 0xFFu;
    be32(sec_compute_key(rd32(seed)), key);
    return sec_send_key(s, now, key);
}

static void test_boot_delay(void)                    /* H2, D-120 */
{
    sec_t s; uint8_t seed[4], key[4] = { 0 };
    setup(&s);
    CHECK(sec_request_seed(&s, 3000u, seed) == SEC_NRC_RTDNE);   /* 부팅 3 s */
    CHECK(sec_send_key(&s, 3000u, key) == SEC_NRC_RTDNE);
    CHECK(sec_request_seed(&s, 9999u, seed) == SEC_NRC_RTDNE);   /* 경계 직전 */
    CHECK(sec_request_seed(&s, 10000u, seed) == 0u);             /* 10 s 정각에 해제 */
    CHECK(rd32(seed) == 0x11223344u);
}

static void test_unlock_ok(void)
{
    sec_t s; uint8_t seed[4];
    setup(&s);
    CHECK(!sec_unlocked(&s));
    CHECK(unlock(&s, T0) == 0u);
    CHECK(sec_unlocked(&s) && s.cnt_unlock == 1u);
    CHECK(sec_request_seed(&s, T0, seed) == 0u);                 /* 해제 상태: Seed 0 */
    CHECK(rd32(seed) == 0u);
}

static void test_key_without_seed(void)               /* 순서 오류 0x24 */
{
    sec_t s; uint8_t key[4] = { 1, 2, 3, 4 };
    setup(&s);
    CHECK(sec_send_key(&s, T0, key) == SEC_NRC_RSE);
    CHECK(s.attempts == 0u);                                     /* 순서 오류는 시도로 세지 않음 */
}

static void test_wrong_key_reuse(void)                /* H3, D-121 */
{
    sec_t s; uint8_t seed[4], bad[4] = { 0, 0, 0, 0 };
    setup(&s);
    CHECK(sec_request_seed(&s, T0, seed) == 0u);
    CHECK(sec_send_key(&s, T0, bad) == SEC_NRC_IK);
    CHECK(sec_request_seed(&s, T0, seed) == 0u);
    CHECK(sec_send_key(&s, T0, bad) == SEC_NRC_IK);
    CHECK(sec_send_key(&s, T0, bad) == SEC_NRC_RSE);             /* Seed 없이 3번째 Key */
    CHECK(s.attempts == 2u);
}

static void test_lockout(void)                        /* D-119 */
{
    sec_t s; uint8_t seed[4], bad[4] = { 0, 0, 0, 0 };
    setup(&s);
    for (int i = 0; i < 2; i++) {
        (void)sec_request_seed(&s, T0, seed);
        CHECK(sec_send_key(&s, T0, bad) == SEC_NRC_IK);
    }
    (void)sec_request_seed(&s, T0, seed);
    CHECK(sec_send_key(&s, T0, bad) == SEC_NRC_ENOA);            /* 3번째 */
    CHECK(s.cnt_lockout == 1u);
    CHECK(sec_request_seed(&s, T0 + 1u, seed) == SEC_NRC_RTDNE);
    CHECK(sec_request_seed(&s, T0 + 9999u, seed) == SEC_NRC_RTDNE);
    CHECK(sec_request_seed(&s, T0 + 10000u, seed) == 0u);        /* 지연 끝 */
    CHECK(s.attempts == 0u);
}

static void test_correct_key_in_delay(void)           /* 지연 중에는 맞는 Key도 비교하지 않음 */
{
    sec_t s; uint8_t seed[4], key[4], bad[4] = { 0, 0, 0, 0 };
    setup(&s);
    for (int i = 0; i < 3; i++) {
        (void)sec_request_seed(&s, T0, seed);
        (void)sec_send_key(&s, T0, bad);
    }
    be32(sec_compute_key(0x11223344u), key);
    CHECK(sec_send_key(&s, T0 + 5000u, key) == SEC_NRC_RTDNE);
    CHECK(!sec_unlocked(&s));
}

static void test_success_resets_attempts(void)
{
    sec_t s; uint8_t seed[4], bad[4] = { 0, 0, 0, 0 };
    setup(&s);
    (void)sec_request_seed(&s, T0, seed);
    (void)sec_send_key(&s, T0, bad);
    (void)sec_request_seed(&s, T0, seed);
    (void)sec_send_key(&s, T0, bad);
    CHECK(unlock(&s, T0) == 0u);
    CHECK(s.attempts == 0u);
}

static void test_lock_keeps_delay(void)               /* D-122 */
{
    sec_t s; uint8_t seed[4], bad[4] = { 0, 0, 0, 0 };
    setup(&s);
    CHECK(unlock(&s, T0) == 0u);
    sec_lock(&s);
    CHECK(!sec_unlocked(&s));
    for (int i = 0; i < 3; i++) {
        (void)sec_request_seed(&s, T0, seed);
        (void)sec_send_key(&s, T0, bad);
    }
    sec_lock(&s);                                                /* 세션 변경으로 지연이 풀리면 안 됨 */
    CHECK(sec_request_seed(&s, T0 + 100u, seed) == SEC_NRC_RTDNE);
}

static void test_seed_zero_rejected(void)              /* D-133, 이슈 #12 */
{
    sec_t s; uint8_t seed[4], key[4] = { 0 };
    setup(&s);
    g_rng_vals[3] = 0u;                                          /* 이 시험에서만 4번째 난수를 0으로 */
    g_rng_i = 3u;                                                /* 다음 난수 0 = 난수 실패 */
    CHECK(sec_request_seed(&s, T0, seed) == SEC_NRC_CNC);
    CHECK(s.seed_valid == 0u);                                   /* Seed를 만들지 않음 */
    CHECK(sec_send_key(&s, T0, key) == SEC_NRC_RSE);             /* 그래서 Key는 순서 오류 */
    CHECK(s.attempts == 0u);                                     /* 실패를 시도로 세지 않음 */
    CHECK(sec_request_seed(&s, T0, seed) == 0u);                 /* 다음 난수는 정상 */
    CHECK(rd32(seed) == 0x01020304u);
}

static void test_no_rng(void)
{
    sec_t s; uint8_t seed[4];
    sec_init(&s, 0u, NULL);
    CHECK(sec_request_seed(&s, T0, seed) == SEC_NRC_CNC);
}

static void test_tick_wrap(void)
{
    sec_t s; uint8_t seed[4];
    setup(&s);
    sec_init(&s, 0xFFFFF000u, rng_seq);                          /* 지연이 넘침을 지나 끝남 */
    CHECK(sec_request_seed(&s, 0x00001000u, seed) == SEC_NRC_RTDNE);   /* 8,192 ms */
    CHECK(sec_request_seed(&s, 0x00001710u, seed) == 0u);              /* 10,000 ms */
}

static void test_key_vector(void)                     /* Pi 진단기와 맞출 기준값 (Python으로 따로 계산) */
{
    CHECK(sec_compute_key(0x11223344u) == 0xA2A9F70Du);
}

int main(void)
{
    printf("test_boot_delay\n");              test_boot_delay();
    printf("test_unlock_ok\n");               test_unlock_ok();
    printf("test_key_without_seed\n");        test_key_without_seed();
    printf("test_wrong_key_reuse\n");         test_wrong_key_reuse();
    printf("test_lockout\n");                 test_lockout();
    printf("test_correct_key_in_delay\n");    test_correct_key_in_delay();
    printf("test_success_resets_attempts\n"); test_success_resets_attempts();
    printf("test_lock_keeps_delay\n");        test_lock_keeps_delay();
    printf("test_seed_zero_rejected\n");      test_seed_zero_rejected();
    printf("test_no_rng\n");                  test_no_rng();
    printf("test_tick_wrap\n");               test_tick_wrap();
    printf("test_key_vector\n");              test_key_vector();

    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}