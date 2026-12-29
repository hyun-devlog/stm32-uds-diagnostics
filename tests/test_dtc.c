/* DTC 디바운스·상태 비트 단위시험 (맥북 호스트)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_dtc.c firmware/Core/Src/app/dtc.c -o build_test/test_dtc */
#include <stdio.h>
#include "app/dtc.h"

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

#define ST(id)   (dtc_get((uint8_t)(id))->status)
#define FAILED_ST (DTC_ST_TF | DTC_ST_TFTOC | DTC_ST_PDTC | DTC_ST_CDTC | DTC_ST_TFSLC)   /* 0x2F */

static void report_n(dtc_id_t id, int failed, int n)
{
    for (int i = 0; i < n; i++) dtc_report(id, failed);
}

static void test_init_status(void)                    /* diag-spec 7절 */
{
    dtc_init();
    CHECK(dtc_count() == 4);
    CHECK(dtc_get(0)->code == 0x96011Cu);
    CHECK(dtc_get(1)->code == 0x960219u);
    CHECK(dtc_get(2)->code == 0xC14087u);
    CHECK(dtc_get(3)->code == 0xF00047u);
    CHECK(dtc_get(4) == NULL);
    CHECK(ST(DTC_POS_RANGE) == 0x50);                   /* 아직 검사 안 함 */
    CHECK(ST(DTC_WDG_RESET) == 0x50);
}

static void test_persistent_fault(void)               /* H2: 문턱 5번째 판정에서 등록 */
{
    dtc_init();
    report_n(DTC_POS_RANGE, 1, 4);
    CHECK((ST(DTC_POS_RANGE) & DTC_ST_TF) == 0);
    dtc_report(DTC_POS_RANGE, 1);
    CHECK(ST(DTC_POS_RANGE) == FAILED_ST);
    CHECK(ST(DTC_MOTOR_OVERCURRENT) == 0x50);           /* 다른 DTC는 그대로 */
}

static void test_transient_filtered(void)             /* H1: 순간 고장 20회 → 등록 0 */
{
    int registered = 0;
    dtc_init();
    for (int k = 0; k < 20; k++) {
        dtc_report(DTC_POS_RANGE, 1);                   /* 판정 1회만 실패 */
        if (ST(DTC_POS_RANGE) & DTC_ST_TF) registered++;
        report_n(DTC_POS_RANGE, 0, 9);
    }
    CHECK(registered == 0);
    CHECK((ST(DTC_POS_RANGE) & DTC_ST_TFSLC) == 0);
}

static void test_jump_up(void)                        /* 정상 상태(−5)에서도 5번이면 등록 */
{
    dtc_init();
    report_n(DTC_POS_RANGE, 0, 10);
    CHECK(dtc_get(0)->counter == -DTC_DEBOUNCE_THRESHOLD);
    CHECK(ST(DTC_POS_RANGE) == 0x00);                   /* 검사 끝, 통과 */
    report_n(DTC_POS_RANGE, 1, 5);
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_TF);
}

static void test_heal_hysteresis(void)                /* 등록 뒤 통과 1번으로는 해제 안 됨 */
{
    dtc_init();
    report_n(DTC_POS_RANGE, 1, 5);
    dtc_report(DTC_POS_RANGE, 0);
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_TF);
    report_n(DTC_POS_RANGE, 0, 9);                      /* +5 → −5: 통과 10번 */
    CHECK((ST(DTC_POS_RANGE) & DTC_ST_TF) == 0);
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_CDTC);             /* 확정 기록은 남음 */
}

static void test_operation_cycle(void)                /* H4 */
{
    dtc_init();
    report_n(DTC_POS_RANGE, 1, 5);                      /* 사이클 1: 고장 */
    report_n(DTC_POS_RANGE, 0, 10);                     /* 같은 사이클에서 회복 */
    dtc_new_cycle();                                    /* 사이클 1 끝: 실패했으므로 pending 유지 */
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_PDTC);
    CHECK((ST(DTC_POS_RANGE) & DTC_ST_TFTOC) == 0);
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_TNCTOC);

    report_n(DTC_POS_RANGE, 0, DTC_DEBOUNCE_THRESHOLD); /* 사이클 2: 카운터 0에서 통과 5번 → 검사 완료 */
    CHECK((ST(DTC_POS_RANGE) & DTC_ST_TNCTOC) == 0);
    dtc_new_cycle();                                    /* 사이클 2 끝 */
    CHECK((ST(DTC_POS_RANGE) & DTC_ST_PDTC) == 0);      /* pending 해제 */
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_CDTC);             /* confirmed 유지 */
}

static void test_cycle_fault_persists(void)           /* 고장이 켜진 채 사이클 경계를 넘음 (SWS_Dem_00344) */
{
    dtc_init();
    report_n(DTC_POS_RANGE, 1, DTC_DEBOUNCE_THRESHOLD);
    CHECK(dtc_fdc(DTC_POS_RANGE) == 127);
    dtc_new_cycle();
    CHECK(dtc_fdc(DTC_POS_RANGE) == 0);                 /* 카운터 초기화 */
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_TF);               /* testFailed는 유지 */
    CHECK((ST(DTC_POS_RANGE) & DTC_ST_TFTOC) == 0);
    report_n(DTC_POS_RANGE, 1, DTC_DEBOUNCE_THRESHOLD - 1);
    CHECK((ST(DTC_POS_RANGE) & DTC_ST_TFTOC) == 0);     /* 4번: 아직 이번 사이클 실패 아님 */
    dtc_report(DTC_POS_RANGE, 1);
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_TFTOC);            /* 5번째 판정에서 다시 실패 확정 */
    CHECK(dtc_fdc(DTC_POS_RANGE) == 127);
}

static void test_cycle_not_tested(void)               /* 검사 안 한 사이클은 pending을 건드리지 않음 */
{
    dtc_init();
    report_n(DTC_POS_RANGE, 1, 5);
    dtc_new_cycle();
    dtc_new_cycle();                                    /* 사이클 2: 판정 없음 */
    CHECK(ST(DTC_POS_RANGE) & DTC_ST_PDTC);
}

static void test_clear_and_reoccur(void)              /* H3 */
{
    dtc_init();
    report_n(DTC_MOTOR_OVERCURRENT, 1, 5);
    dtc_clear_all();
    CHECK(ST(DTC_MOTOR_OVERCURRENT) == 0x50);
    CHECK(dtc_get(1)->counter == 0);
    report_n(DTC_MOTOR_OVERCURRENT, 1, 4);
    CHECK((ST(DTC_MOTOR_OVERCURRENT) & DTC_ST_TF) == 0); /* 처음부터 다시 셈 */
    dtc_report(DTC_MOTOR_OVERCURRENT, 1);
    CHECK(ST(DTC_MOTOR_OVERCURRENT) == FAILED_ST);
}

static void test_fdc(void)                            /* 실험 ④ */
{
    dtc_init();
    CHECK(dtc_fdc(DTC_BCM_LOST) == 0);
    dtc_report(DTC_BCM_LOST, 1);
    CHECK(dtc_fdc(DTC_BCM_LOST) == 25);                 /* 1 × 127 / 5 */
    report_n(DTC_BCM_LOST, 1, 4);
    CHECK(dtc_fdc(DTC_BCM_LOST) == 127);
    report_n(DTC_BCM_LOST, 0, 10);
    CHECK(dtc_fdc(DTC_BCM_LOST) == -128);
}

static void test_report_final(void)                   /* REQ-DIAG-019: 부팅 시 1회, 디바운스 없음 */
{
    dtc_init();
    dtc_report_final(DTC_WDG_RESET, 1);                 /* WWDG 리셋 후 부팅 */
    CHECK(ST(DTC_WDG_RESET) == FAILED_ST);
    CHECK(dtc_fdc(DTC_WDG_RESET) == 127);
    CHECK(ST(DTC_POS_RANGE) == 0x50);                   /* 다른 DTC는 그대로 */

    dtc_init();
    dtc_report_final(DTC_WDG_RESET, 0);                 /* 정상 부팅 */
    CHECK(ST(DTC_WDG_RESET) == 0x00);
    CHECK(dtc_fdc(DTC_WDG_RESET) == -128);

    dtc_report_final(DTC_WDG_RESET, 1);
    dtc_clear_all();                                    /* 삭제 후 다음 부팅까지 미시험 */
    CHECK(ST(DTC_WDG_RESET) == 0x50);

    dtc_report_final((dtc_id_t)DTC_COUNT, 1);           /* 범위 밖: 무시 */
    CHECK(ST(DTC_WDG_RESET) == 0x50);
}

static void test_invalid_id(void)
{
    dtc_init();
    dtc_report((dtc_id_t)7, 1);
    CHECK(dtc_fdc((dtc_id_t)7) == 0);
    CHECK(ST(DTC_POS_RANGE) == 0x50);
}

/* ---- Freeze Frame (Day 11, D-127~130) ---- */
static int g_snap_calls;
static void snap_stub(uint8_t out[DTC_SNAP_LEN])
{
    g_snap_calls++;
    for (unsigned i = 0; i < DTC_SNAP_LEN; i++)
        out[i] = (uint8_t)(g_snap_calls * 16 + (int)i);   /* 몇 번째 호출인지 첫 바이트로 구분 */
}

static void test_snap_first_last(void)
{
    uint8_t b[DTC_SNAP_LEN];
    dtc_init();
    dtc_set_snapshot_fn(NULL);
    report_n(DTC_BCM_LOST, 1, 5);
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_FIRST, b) == 0);     /* 함수 없으면 기록 없음 */

    dtc_init();
    g_snap_calls = 0;
    dtc_set_snapshot_fn(snap_stub);
    report_n(DTC_BCM_LOST, 1, 4);
    CHECK(g_snap_calls == 0);                                           /* 확정 전 */
    report_n(DTC_BCM_LOST, 1, 1);
    CHECK(g_snap_calls == 1);                                           /* 5번째 판정 = TF 0→1 */
    report_n(DTC_BCM_LOST, 1, 20);
    CHECK(g_snap_calls == 1);                                           /* 고장이 이어지는 동안 다시 찍지 않음 */
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_FIRST, b) == 1 && b[0] == 0x10);
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_LAST, b) == 1 && b[0] == 0x10);

    report_n(DTC_BCM_LOST, 0, 10);                                      /* 복구: TF 해제 */
    CHECK((ST(DTC_BCM_LOST) & DTC_ST_TF) == 0);
    report_n(DTC_BCM_LOST, 1, 5);                                       /* 재발 */
    CHECK(g_snap_calls == 2);
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_FIRST, b) == 1 && b[0] == 0x10);   /* 최초 유지 */
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_LAST, b) == 1 && b[0] == 0x20 && b[10] == 0x2A);
    CHECK(dtc_snapshot(DTC_POS_RANGE, DTC_SNAP_REC_FIRST, b) == 0);    /* 다른 DTC는 영향 없음 */
}

static void test_snap_clear(void)                                       /* H6, D-129 */
{
    uint8_t b[DTC_SNAP_LEN];
    dtc_init();
    dtc_set_snapshot_fn(snap_stub);
    report_n(DTC_BCM_LOST, 1, 5);
    dtc_clear_all();
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_FIRST, b) == 0);
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_LAST, b) == 0);
    g_snap_calls = 0;
    report_n(DTC_BCM_LOST, 1, 5);                                       /* 삭제 후 다시 최초가 됨 */
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_FIRST, b) == 1 && b[0] == 0x10);
}

static void test_snap_cycle_keeps(void)                                 /* 운전 사이클 변경은 기록을 지우지 않음 */
{
    uint8_t b[DTC_SNAP_LEN];
    dtc_init();
    dtc_set_snapshot_fn(snap_stub);
    report_n(DTC_POS_RANGE, 1, 5);
    dtc_new_cycle();
    CHECK(dtc_snapshot(DTC_POS_RANGE, DTC_SNAP_REC_FIRST, b) == 1);
}

static void test_snap_final(void)
{
    uint8_t b[DTC_SNAP_LEN];
    dtc_init();
    g_snap_calls = 0;
    dtc_set_snapshot_fn(snap_stub);
    dtc_report_final(DTC_WDG_RESET, 1);
    dtc_report_final(DTC_WDG_RESET, 1);                                 /* 이미 TF: 다시 찍지 않음 */
    CHECK(g_snap_calls == 1);
    CHECK(dtc_snapshot(DTC_WDG_RESET, DTC_SNAP_REC_LAST, b) == 1);
}

static void test_snap_bad_args(void)
{
    uint8_t b[DTC_SNAP_LEN];
    dtc_init();
    dtc_set_snapshot_fn(snap_stub);
    report_n(DTC_BCM_LOST, 1, 5);
    CHECK(dtc_snapshot(DTC_BCM_LOST, 0x03u, b) == 0);
    CHECK(dtc_snapshot(DTC_BCM_LOST, DTC_SNAP_REC_ALL, b) == 0);       /* 0xFF는 uds.c가 풀어서 부름 */
    CHECK(dtc_snapshot((dtc_id_t)DTC_COUNT, DTC_SNAP_REC_FIRST, b) == 0);
    dtc_set_snapshot_fn(NULL);
}

int main(void)
{
    printf("test_init_status\n");        test_init_status();
    printf("test_persistent_fault\n");   test_persistent_fault();
    printf("test_transient_filtered\n"); test_transient_filtered();
    printf("test_jump_up\n");            test_jump_up();
    printf("test_heal_hysteresis\n");    test_heal_hysteresis();
    printf("test_operation_cycle\n");    test_operation_cycle();
    printf("test_cycle_fault_persists\n"); test_cycle_fault_persists();
    printf("test_cycle_not_tested\n");   test_cycle_not_tested();
    printf("test_clear_and_reoccur\n");  test_clear_and_reoccur();
    printf("test_fdc\n");                test_fdc();
    printf("test_report_final\n");       test_report_final();
    printf("test_invalid_id\n");         test_invalid_id();
    printf("test_snap_first_last\n");    test_snap_first_last();
    printf("test_snap_clear\n");         test_snap_clear();
    printf("test_snap_cycle_keeps\n");   test_snap_cycle_keeps();
    printf("test_snap_final\n");         test_snap_final();
    printf("test_snap_bad_args\n");      test_snap_bad_args();

    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}