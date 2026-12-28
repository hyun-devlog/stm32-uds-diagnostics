/* 고장 주입·판정 주기 단위시험 (맥북 호스트)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_fault.c firmware/Core/Src/app/fault.c firmware/Core/Src/app/dtc.c -o build_test/test_fault */
#include <stdio.h>
#include "app/fault.h"

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t g_new;

/* t0부터 1 ms씩 t1까지 메인 루프를 흉내 낸다. 판정 횟수를 돌려준다 */
static int run(uint32_t t0, uint32_t t1)
{
    int n = 0; uint8_t nr;
    g_new = 0;
    for (uint32_t t = t0; t <= t1; t++) { n += fault_poll(t, &nr); g_new |= nr; }
    return n;
}

static void test_period(void)                         /* 10 ms마다 판정 */
{
    dtc_init(); fault_init(0);
    CHECK(run(1, 100) == 10);
    CHECK(fault_max_gap_ms() == 10);
}

static void test_pulse_once(void)                     /* 순간 고장 = 판정 1회 실패 */
{
    dtc_init(); fault_init(0);
    run(1, 10);                                       /* 판정 1회 (카운터 −1) */
    fault_command('p', 13);
    run(11, 20);                                      /* 다음 판정에서 1회 실패 */
    CHECK(dtc_get(DTC_POS_RANGE)->counter == 1);      /* jump up 0 → +1 */
    run(21, 30);
    CHECK(dtc_get(DTC_POS_RANGE)->counter == 0);      /* 다음 판정은 통과 */
    CHECK(fault_info(DTC_POS_RANGE)->regs == 0);
}

static void test_persistent_latency(void)             /* H2: 켠 뒤 판정 5회째 등록 */
{
    dtc_init(); fault_init(0);
    run(1, 100);
    fault_command('P', 103);                          /* 판정은 110, 120, 130, 140, 150 */
    run(101, 149);
    CHECK(fault_info(DTC_POS_RANGE)->regs == 0);
    run(150, 150);
    CHECK(g_new == (1u << DTC_POS_RANGE));
    CHECK(fault_info(DTC_POS_RANGE)->regs == 1);
    CHECK(fault_info(DTC_POS_RANGE)->latency_ms == 47);
}

static void test_transient_20(void)                   /* H1: 순간 고장 20회 → 등록 0 */
{
    dtc_init(); fault_init(0);
    for (int k = 0; k < 20; k++) {
        fault_command('p', (uint32_t)(k * 100 + 1));
        run((uint32_t)(k * 100 + 1), (uint32_t)(k * 100 + 100));
    }
    CHECK(fault_info(DTC_POS_RANGE)->regs == 0);
}

static void test_reoccur_after_clear(void)            /* H3: 지운 뒤 재등록도 센다 */
{
    dtc_init(); fault_init(0);
    fault_command('I', 0);
    run(1, 60);
    CHECK(fault_info(DTC_MOTOR_OVERCURRENT)->regs == 1);
    dtc_clear_all();
    run(61, 120);
    CHECK(fault_info(DTC_MOTOR_OVERCURRENT)->regs == 2);
    CHECK(fault_info(DTC_MOTOR_OVERCURRENT)->latency_ms == 40);   /* 삭제 뒤 첫 판정(70) → 재등록(110) */
}

static void test_cycle_and_off(void)                  /* y, 0 명령 */
{
    dtc_init(); fault_init(0);
    fault_command('B', 0);
    run(1, 60);
    fault_command('0', 61);
    run(61, 200);                                     /* 회복 */
    fault_command('y', 201);
    CHECK(dtc_get(DTC_BCM_LOST)->status & DTC_ST_PDTC);   /* 고장 난 사이클: pending 유지 */
    run(201, 250);                                    /* 판정 5번(210~250): 카운터 0에서 검사 완료 */
    fault_command('y', 251);
    CHECK((dtc_get(DTC_BCM_LOST)->status & DTC_ST_PDTC) == 0);
    CHECK(dtc_get(DTC_BCM_LOST)->status & DTC_ST_CDTC);
}

static void test_late_loop(void)                      /* 메인 루프가 18 ms 멈추면 */
{
    dtc_init(); fault_init(0);
    run(1, 10);
    run(28, 40);                                      /* 11~27 ms 동안 루프가 멈춘 것처럼 */
    CHECK(fault_max_gap_ms() == 18);
}

static void test_monitor(void)                        /* Day 10 D-110: 실제 감시 결과 */
{
    const dtc_entry_t *e = dtc_get(DTC_BCM_LOST);
    dtc_init(); fault_init(0);
    fault_set_monitor(DTC_BCM_LOST, -1);
    run(1, 100);                                      /* 판정 10번: 미판정이면 보고 안 함 */
    CHECK(e->status == DTC_ST_INIT);                  /* 0x50 유지: 부팅 직후 오검출·오통과 없음 */
    fault_set_monitor(DTC_BCM_LOST, 1);
    run(101, 140);                                    /* 판정 4번: 아직 문턱 미만 */
    CHECK((e->status & DTC_ST_TF) == 0);
    run(141, 150);                                    /* 5번째 판정에서 확정 */
    CHECK((e->status & (DTC_ST_TF | DTC_ST_CDTC)) == (DTC_ST_TF | DTC_ST_CDTC));
    CHECK(g_new & (1u << DTC_BCM_LOST));
    fault_set_monitor(DTC_BCM_LOST, 0);
    run(151, 240);                                    /* 통과 9번: +5 → −4, 아직 해제 안 됨 */
    CHECK(e->status & DTC_ST_TF);
    run(241, 250);                                    /* 10번째: −5 → testFailed 해제, confirmed 유지 */
    CHECK((e->status & DTC_ST_TF) == 0 && (e->status & DTC_ST_CDTC));
    fault_set_monitor(DTC_BCM_LOST, -1);
    fault_command('b', 251);                          /* 미판정이어도 주입 고장은 보고 */
    run(251, 260);
    CHECK(fault_info(DTC_BCM_LOST)->was_tf == 0u && e->counter == 1);
}

int main(void)
{
    printf("test_period\n");              test_period();
    printf("test_pulse_once\n");          test_pulse_once();
    printf("test_persistent_latency\n");  test_persistent_latency();
    printf("test_transient_20\n");        test_transient_20();
    printf("test_reoccur_after_clear\n"); test_reoccur_after_clear();
    printf("test_cycle_and_off\n");       test_cycle_and_off();
    printf("test_late_loop\n");           test_late_loop();
    printf("test_monitor\n");             test_monitor();

    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}