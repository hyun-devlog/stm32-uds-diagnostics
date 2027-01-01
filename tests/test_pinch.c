/* 끼임 감지 단위시험 (Day 13, D-140~143)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_pinch.c firmware/Core/Src/app/pinch.c -o build_test/test_pinch */
#include <stdio.h>
#include "app/pinch.h"

#define TRAVEL 2214
static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

/* n주기 동안 같은 조건으로 돌려 처음 감지한 주기(1부터)를 돌려준다. 없으면 0 */
static int run(pinch_t *p, int n, int16_t out, int32_t dcnt, int32_t cnt)
{
    for (int k = 1; k <= n; k++)
        if (pinch_step(p, out, dcnt, cnt, TRAVEL))
            return k;
    return 0;
}

static void test_normal_close_no_trip(void)
{
    pinch_t p; pinch_init(&p);
    CHECK(run(&p, 200, 600, 16, 1000) == 0);                 /* 정상 속도로 1 s 닫힘 */
    CHECK(p.events == 0u);
}

static void test_stall_trips_after_debounce(void)
{
    pinch_t p; pinch_init(&p);
    CHECK(run(&p, PINCH_BLANK, 600, 16, 1000) == 0);         /* 가속 구간 통과 */
    CHECK(run(&p, 10, 600, 0, 1000) == PINCH_DEBOUNCE);      /* 막힘 4주기째에 감지 */
    CHECK(p.events == 1u);
    CHECK(p.blank == 0u);                                    /* 감지 뒤 다시 가속 구간부터 */
}

static void test_blank_at_start(void)
{
    pinch_t p; pinch_init(&p);
    CHECK(run(&p, PINCH_BLANK, 600, 0, 1000) == 0);          /* 출발 100 ms 동안 느려도 무시 */
    CHECK(run(&p, 10, 600, 0, 1000) == PINCH_DEBOUNCE);      /* 그 뒤에도 막혀 있으면 감지 */
}

static void test_brief_dip_no_trip(void)
{
    pinch_t p; pinch_init(&p);
    (void)run(&p, PINCH_BLANK, 600, 16, 1000);
    CHECK(run(&p, PINCH_DEBOUNCE - 1, 600, 0, 1000) == 0);   /* 3주기만 느림 */
    CHECK(run(&p, 1, 600, 16, 1000) == 0);                   /* 다시 정상: 연속 수 초기화 */
    CHECK(run(&p, PINCH_DEBOUNCE - 1, 600, 0, 1000) == 0);
    CHECK(p.events == 0u);
}

static void test_threshold_boundary(void)
{
    pinch_t p; pinch_init(&p);
    (void)run(&p, PINCH_BLANK, 600, 16, 1000);
    CHECK(run(&p, 10, 600, PINCH_STALL_CNT + 1, 1000) == 0); /* 4카운트: 막힘 아님 */
    CHECK(run(&p, 10, 600, PINCH_STALL_CNT, 1000) == PINCH_DEBOUNCE);
}

static void test_opening_and_low_duty_ignored(void)
{
    pinch_t p; pinch_init(&p);
    CHECK(run(&p, 100, -600, 0, 1000) == 0);                 /* 여는 방향 */
    CHECK(run(&p, 100, PINCH_MIN_DUTY_PM - 1, 0, 1000) == 0);/* 약한 출력 (끝 근처 감속 등) */
    CHECK(p.blank == 0u);                                    /* 출발 판정도 다시 시작 */
}

static void test_end_zone_ignored(void)
{
    pinch_t p; pinch_init(&p);
    int32_t end = TRAVEL - PINCH_END_EXCL_CNT;
    (void)run(&p, PINCH_BLANK, 600, 16, 1000);
    CHECK(run(&p, 50, 600, 0, end) == 0);                    /* 닫힘 끝 구간 */
    CHECK(run(&p, 10, 600, 0, end - 1) == PINCH_DEBOUNCE);   /* 바로 앞은 판정 */
}

static void test_reverse_target(void)
{
    CHECK(pinch_reverse_target(800) == 550);
    CHECK(pinch_reverse_target(100) == 0);                   /* 0 아래로는 가지 않음 */
    CHECK(pinch_reverse_target(0) == 0);
}

int main(void)
{
    printf("test_normal_close_no_trip\n");         test_normal_close_no_trip();
    printf("test_stall_trips_after_debounce\n");   test_stall_trips_after_debounce();
    printf("test_blank_at_start\n");               test_blank_at_start();
    printf("test_brief_dip_no_trip\n");            test_brief_dip_no_trip();
    printf("test_threshold_boundary\n");           test_threshold_boundary();
    printf("test_opening_and_low_duty_ignored\n"); test_opening_and_low_duty_ignored();
    printf("test_end_zone_ignored\n");             test_end_zone_ignored();
    printf("test_reverse_target\n");               test_reverse_target();
    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}