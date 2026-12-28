/* 협조 제어 메시지 단위시험 (맥북 호스트)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_wincom.c firmware/Core/Src/app/wincom.c -o build_test/test_wincom */
#include <stdio.h>
#include "app/wincom.h"

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

/* WIN_CMD 5바이트를 만들어 넘긴다 */
static int rx(wincom_t *w, uint8_t mode, uint16_t tgt, uint8_t req, uint8_t alive, uint32_t t)
{
    uint8_t d[5] = { mode, (uint8_t)(tgt & 0xFFu), (uint8_t)(tgt >> 8), req, alive };
    return wincom_rx(w, d, 5u, t);
}

static void test_boot_baseline(void)
{
    wincom_t w;
    wincom_init(&w);
    CHECK(wincom_dtc_result(&w) == -1);                 /* 감시 전: 미판정 */
    CHECK(wincom_poll(&w, 10000u) == 0);                /* 아무것도 못 받았으면 두절 아님 */
    CHECK(rx(&w, 1u, 500u, 7u, 0u, 100u) == 0);         /* 첫 프레임은 기준값만 (리셋 전 명령) */
    CHECK(w.armed == 1u && w.wait_new == 1u);
    CHECK(rx(&w, 1u, 500u, 8u, 1u, 150u) == 1);         /* req_id가 바뀌어야 실행 */
    CHECK(w.target_pm == 500 && w.mode == 1u && w.wait_new == 0u);
}

static void test_repeat_ignored(void)
{
    wincom_t w;
    wincom_init(&w);
    (void)rx(&w, 1u, 0u, 1u, 0u, 0u);
    CHECK(rx(&w, 1u, 250u, 2u, 1u, 50u) == 1);
    CHECK(rx(&w, 1u, 250u, 2u, 2u, 100u) == 0);         /* 같은 req_id 반복 */
    CHECK(rx(&w, 1u, 900u, 2u, 3u, 150u) == 0);         /* 목표만 바뀌어도 req_id가 같으면 무시 */
    CHECK(w.target_pm == 250);
}

static void test_bad_frames(void)
{
    wincom_t w;
    uint8_t  d[5] = { 1u, 0xE8u, 0x03u, 5u, 0u };        /* 1000 */
    wincom_init(&w);
    CHECK(wincom_rx(&w, d, 4u, 0u) == 0);               /* 짧음 */
    d[0] = 2u;
    CHECK(wincom_rx(&w, d, 5u, 0u) == 0);               /* mode 범위 밖 */
    d[0] = 1u; d[1] = 0xE9u;                            /* 1001 */
    CHECK(wincom_rx(&w, d, 5u, 0u) == 0);
    CHECK(w.rx_bad == 3u && w.armed == 0u);             /* 잘못된 프레임은 감시를 시작시키지 않음 */
}

static void test_timeout_edge(void)
{
    wincom_t w;
    wincom_init(&w);
    (void)rx(&w, 1u, 0u, 1u, 0u, 1000u);
    CHECK(wincom_poll(&w, 1149u) == 0);                 /* 149 ms: 아직 */
    CHECK(wincom_poll(&w, 1150u) == 1);                 /* 150 ms: 두절 */
    CHECK(wincom_poll(&w, 1155u) == 0);                 /* 한 번만 알림 */
    CHECK(w.lost == 1u && w.lost_ms == 1150u && w.lost_n == 1u);
    CHECK(wincom_dtc_result(&w) == 1);
}

static void test_rx_after_now(void)
{
    wincom_t w;
    wincom_init(&w);
    (void)rx(&w, 1u, 0u, 1u, 0u, 2001u);                /* ISR 시각이 now보다 1 ms 뒤 */
    CHECK(wincom_poll(&w, 2000u) == 0);                 /* 음수 차이를 두절로 보지 않음 */
}

static void test_recover_needs_new_req(void)
{
    wincom_t w;
    wincom_init(&w);
    (void)rx(&w, 1u, 0u, 1u, 0u, 0u);
    (void)rx(&w, 1u, 750u, 2u, 1u, 50u);
    (void)wincom_poll(&w, 300u);                        /* 두절 */
    CHECK(w.wait_new == 1u);
    CHECK(rx(&w, 1u, 750u, 2u, 2u, 400u) == 0);         /* 복구 후 같은 명령: 재구동 없음 (H5) */
    CHECK(w.lost == 0u && w.wait_new == 1u);
    CHECK(wincom_dtc_result(&w) == 0);                  /* 통신은 정상으로 돌아옴 */
    CHECK(rx(&w, 1u, 750u, 3u, 3u, 450u) == 1);         /* 새 req_id → 실행 */
    CHECK(w.wait_new == 0u);
}

static void test_tick_wrap(void)
{
    wincom_t w;
    wincom_init(&w);
    (void)rx(&w, 1u, 0u, 1u, 0u, 0xFFFFFFF0u);
    CHECK(wincom_poll(&w, 0x00000050u) == 0);           /* 96 ms: 넘침 뒤에도 아직 */
    CHECK(wincom_poll(&w, 0x00000086u) == 1);           /* 150 ms */
}

static void test_stale_count(void)
{
    wincom_t w;
    wincom_init(&w);
    (void)rx(&w, 1u, 0u, 1u, 5u, 0u);
    (void)rx(&w, 1u, 0u, 1u, 5u, 50u);                  /* 카운터 그대로 */
    (void)rx(&w, 1u, 0u, 1u, 6u, 100u);
    CHECK(w.rx_stale == 1u && w.rx_ok == 3u);
}

static void test_build_sts(void)
{
    uint8_t o[6];
    wincom_build_sts(o, 1u, 1000, WINCOM_STS_LOST | WINCOM_STS_WAIT, 9u, 0x1Au);
    CHECK(o[0] == 1u && o[1] == 0xE8u && o[2] == 0x03u);
    CHECK(o[3] == 0x06u && o[4] == 9u && o[5] == 0x0Au);
    wincom_build_sts(o, 0u, -3, 0u, 0u, 0u);
    CHECK(o[1] == 0u && o[2] == 0u);                    /* 음수 위치는 0으로 */
}

int main(void)
{
    printf("test_boot_baseline\n");         test_boot_baseline();
    printf("test_repeat_ignored\n");        test_repeat_ignored();
    printf("test_bad_frames\n");            test_bad_frames();
    printf("test_timeout_edge\n");          test_timeout_edge();
    printf("test_rx_after_now\n");          test_rx_after_now();
    printf("test_recover_needs_new_req\n"); test_recover_needs_new_req();
    printf("test_tick_wrap\n");             test_tick_wrap();
    printf("test_stale_count\n");           test_stale_count();
    printf("test_build_sts\n");             test_build_sts();

    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}