/* Fail-safe 상태 머신 단위시험 (Day 13, D-148~151)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_failsafe.c firmware/Core/Src/app/failsafe.c -o build_test/test_failsafe */
#include <stdio.h>
#include <string.h>
#include "app/failsafe.h"

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static fs_in_t in0(void) { fs_in_t i; memset(&i, 0, sizeof i); return i; }

static fs_state_t step(failsafe_t *f, fs_in_t i, uint32_t t) { return fs_step(f, &i, t); }

static void test_init_normal(void)
{
    failsafe_t f; fs_init(&f);
    CHECK(step(&f, in0(), 0u) == FS_NORMAL);
    CHECK(fs_apply(FS_NORMAL, 600) == 600);
    CHECK(fs_apply(FS_NORMAL, -600) == -600);
    CHECK(fs_apply(FS_NORMAL, 900) == FS_DUTY_MAX_PM);     /* 상한 */
    CHECK(fs_apply(FS_NORMAL, -900) == -FS_DUTY_MAX_PM);
}

static void test_warning_hold(void)
{
    failsafe_t f; fs_init(&f);
    fs_in_t w = in0(); w.link_warn = 1u;
    CHECK(step(&f, w, 1000u) == FS_WARNING);
    CHECK(fs_apply(FS_WARNING, 600) == 600);                /* 기능 제한 없음 */
    CHECK(step(&f, in0(), 1000u + FS_WARN_HOLD_MS - 1u) == FS_WARNING);
    CHECK(step(&f, in0(), 1000u + FS_WARN_HOLD_MS) == FS_NORMAL);
    CHECK(step(&f, w, 8000u) == FS_WARNING);
    CHECK(step(&f, w, 12000u) == FS_WARNING);               /* 다시 생기면 유지 시간 재시작 */
    CHECK(step(&f, in0(), 12000u + FS_WARN_HOLD_MS - 1u) == FS_WARNING);
    CHECK(f.enter_n[FS_WARNING] == 2u);
}

static void test_safe_stop_needs_new_req(void)
{
    failsafe_t f; fs_init(&f);
    fs_in_t lost = in0(); lost.link_lost = 1u;
    fs_in_t req  = in0(); req.new_req = 1u;
    CHECK(step(&f, lost, 0u) == FS_SAFE_STOP);
    CHECK(fs_apply(FS_SAFE_STOP, 600) == 0 && fs_apply(FS_SAFE_STOP, -600) == 0);
    CHECK(step(&f, in0(), 10u) == FS_SAFE_STOP);            /* 통신 복구만으로는 안 풀림 */
    CHECK(step(&f, req, 20u) == FS_NORMAL);                 /* 새 명령 */
}

static void test_pinch_degrade(void)
{
    failsafe_t f; fs_init(&f);
    fs_in_t p = in0(); p.pinch = 1u;
    fs_in_t cyc = in0(); cyc.new_cycle = 1u;
    CHECK(step(&f, p, 0u) == FS_NORMAL);                    /* 1번은 정상 */
    CHECK(step(&f, p, FS_PINCH_WINDOW_MS + 1u) == FS_NORMAL);   /* 창 밖: 다시 1번부터 */
    CHECK(step(&f, p, 2u * FS_PINCH_WINDOW_MS) == FS_DEGRADED); /* 창 안 2번 */
    CHECK(fs_apply(FS_DEGRADED, 600) == 0);                 /* 닫힘 금지 */
    CHECK(fs_apply(FS_DEGRADED, -600) == -600);             /* 열림 허용 */
    fs_in_t req = in0(); req.new_req = 1u;
    CHECK(step(&f, req, 2u * FS_PINCH_WINDOW_MS + 100u) == FS_DEGRADED);   /* 새 명령으로는 안 풀림 */
    CHECK(step(&f, cyc, 2u * FS_PINCH_WINDOW_MS + 200u) == FS_NORMAL);     /* 새 운전 사이클 */
}

static void test_fault_priority_and_exit(void)
{
    failsafe_t f; fs_init(&f);
    fs_in_t all = in0(); all.dtc_failed = 1u; all.link_lost = 1u; all.link_warn = 1u; all.pinch = 1u;
    fs_in_t lost = in0(); lost.link_lost = 1u;
    fs_in_t req = in0(); req.new_req = 1u;
    CHECK(step(&f, all, 0u) == FS_FAULT);                   /* 가장 높은 우선순위 */
    CHECK(step(&f, lost, 10u) == FS_FAULT);                 /* testFailed 해제만으로는 안 풀림 */
    CHECK(step(&f, req, 20u) == FS_WARNING);                /* 새 명령: FAULT·SAFE_STOP 함께 해제, 경고는 유지 중 */
    CHECK(step(&f, lost, 30u) == FS_SAFE_STOP);             /* FAULT 아래 순위 */
    fs_in_t bad_req = in0(); bad_req.dtc_failed = 1u; bad_req.new_req = 1u;
    CHECK(step(&f, bad_req, 40u) == FS_FAULT);              /* 원인이 남아 있으면 새 명령도 무시 */
    CHECK(f.enter_n[FS_FAULT] == 2u);
}

static void test_tick_wrap(void)
{
    failsafe_t f; fs_init(&f);
    fs_in_t w = in0(); w.link_warn = 1u;
    fs_in_t p = in0(); p.pinch = 1u;
    uint32_t t0 = 0xFFFFFF00u;
    CHECK(step(&f, w, t0) == FS_WARNING);
    CHECK(step(&f, in0(), t0 + FS_WARN_HOLD_MS - 1u) == FS_WARNING);   /* 넘침을 지나도 시간 차 유지 */
    CHECK(step(&f, in0(), t0 + FS_WARN_HOLD_MS) == FS_NORMAL);
    CHECK(step(&f, p, t0) == FS_NORMAL);
    CHECK(step(&f, p, t0 + 500u) == FS_DEGRADED);
}

int main(void)
{
    printf("test_init_normal\n");             test_init_normal();
    printf("test_warning_hold\n");            test_warning_hold();
    printf("test_safe_stop_needs_new_req\n"); test_safe_stop_needs_new_req();
    printf("test_pinch_degrade\n");           test_pinch_degrade();
    printf("test_fault_priority_and_exit\n"); test_fault_priority_and_exit();
    printf("test_tick_wrap\n");               test_tick_wrap();
    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}