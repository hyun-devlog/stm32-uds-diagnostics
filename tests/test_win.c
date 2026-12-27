/* PID·창문 위치 제어 단위시험 (맥북 호스트)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_win.c firmware/Core/Src/app/pid.c firmware/Core/Src/app/win.c -o build_test/test_win */
#include <stdio.h>
#include "app/win.h"

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b) ((a) - (b) < 0.01f && (b) - (a) < 0.01f)

static void test_pid_p(void)
{
    pid_ctrl_t p;
    pid_init(&p, 2.0f, 0.0f, -800.0f, 800.0f);
    CHECK(NEAR(pid_step(&p, 100.0f, 0.005f), 200.0f));
    CHECK(NEAR(pid_step(&p, -1000.0f, 0.005f), -800.0f));       /* 출력 제한 */
}

static void test_pid_antiwindup(void)
{
    pid_ctrl_t p;
    pid_init(&p, 2.0f, 10.0f, -800.0f, 800.0f);
    for (int k = 0; k < 200; k++) (void)pid_step(&p, 1000.0f, 0.005f);   /* 1 s 동안 포화 */
    CHECK(NEAR(p.i, 0.0f));                                     /* 포화 중 적분 멈춤 */
    CHECK(pid_step(&p, -10.0f, 0.005f) < 0.0f);                 /* 바로 반대 출력 */
    pid_init(&p, 2.0f, 10.0f, -800.0f, 800.0f);
    for (int k = 0; k < 200; k++) (void)pid_step(&p, 50.0f, 0.005f);     /* 포화 아님 */
    CHECK(NEAR(p.i, 500.0f));                                   /* 10 × 50 × 0.005 × 200 */
}

static void test_conv(void)
{
    CHECK(win_cnt_to_pm(WIN_TRAVEL_CNT) == 1000);
    CHECK(win_cnt_to_pm(1107) == 500);
    CHECK(win_pm_to_cnt(500) == 1107);
    CHECK(win_cnt_to_pm(100000000) == 32767);                   /* int16 넘침 방지 */
}

static void test_win_modes(void)
{
    win_t w;
    win_init(&w, 2.0f, 0.0f, 800.0f);
    CHECK(win_step(&w, 500, 0.005f) == 0);                      /* OFF → 0 */
    win_set_mode(&w, WIN_OPEN); w.duty_cmd = 500;
    CHECK(win_step(&w, 50000, 0.005f) == 500);                  /* 개방 루프: 끝 위치 제한 없음 (시험 전용) */
    win_set_mode(&w, WIN_POS); w.target_pm = 500;
    CHECK(win_step(&w, 1000, 0.005f) == 214);                   /* (1107 - 1000) × 2 */
    CHECK(win_step(&w, 1200, 0.005f) == -186);                  /* (1107 - 1200) × 2 */
}

static void test_win_limits(void)                               /* REQ-WIN-002 */
{
    win_t w;
    win_init(&w, 1.0f, 0.0f, 800.0f);
    win_set_mode(&w, WIN_POS);
    w.target_pm = 1200;                                         /* 범위 밖 목표 → 1000 */
    CHECK(win_step(&w, 2214, 0.005f) == 0);                     /* 오차 0: 정지 밴드 */
    CHECK(w.limit == 0u);
    w.target_pm = 1000; w.pid.i = 300.0f;                       /* 끝 밖에서 적분이 바깥으로 밀어도 */
    CHECK(win_step(&w, 2226, 0.005f) == 0 && w.limit == 1u);
    w.target_pm = 0; w.pid.i = -300.0f;                         /* 0 % 아래에서도 */
    CHECK(win_step(&w, -12, 0.005f) == 0 && w.limit == 1u);
    w.pid.i = 0.0f;
    CHECK(win_step(&w, 2300, 0.005f) < 0);                      /* 넘어간 뒤 돌아오는 출력은 허용 */
}

static void test_deadband(void)                                 /* D-101 데드존 보상, 정지 밴드 */
{
    win_t w;
    win_init(&w, 1.0f, 0.0f, 800.0f);
    win_set_mode(&w, WIN_POS); w.target_pm = 500;               /* 1107 카운트 */
    CHECK(win_step(&w, 1107 - 29, 0.005f) == 100);              /* P 출력 29 → 최소 100 */
    CHECK(win_step(&w, 1107 + 29, 0.005f) == -100);
    CHECK(win_step(&w, 1107 + 11, 0.005f) == 0);                /* 정지 밴드 경계 안 */
    CHECK(win_step(&w, 1107 - 12, 0.005f) == 100);              /* 경계 밖 */
}

static void test_end_cap(void)                                  /* D-101 끝 근처 감속 */
{
    win_t w;
    win_init(&w, 1.0f, 0.0f, 800.0f);
    win_set_mode(&w, WIN_POS); w.target_pm = 1000;
    CHECK(win_step(&w, 0, 0.005f) == 800);                      /* 감속 구간 밖: 상한 그대로 */
    win_init(&w, 4.0f, 0.0f, 800.0f);
    win_set_mode(&w, WIN_POS); w.target_pm = 1000;
    CHECK(win_step(&w, 2214 - 140, 0.005f) == 200);             /* P 560 → 100 + 500×140/700 */
    w.target_pm = 0;
    CHECK(win_step(&w, 140, 0.005f) == -200);                   /* 0 % 쪽도 같음 */
    w.target_pm = 500;
    CHECK(win_step(&w, 140, 0.005f) == 800);                    /* 끝에서 멀어지는 방향은 제한 없음 */
}

static void test_mode_change_resets_i(void)
{
    win_t w;
    win_init(&w, 2.0f, 10.0f, 800.0f);
    win_set_mode(&w, WIN_POS); w.pid.i = 50.0f;
    win_set_mode(&w, WIN_OFF);
    CHECK(NEAR(w.pid.i, 0.0f));
}

int main(void)
{
    printf("test_pid_p\n");                test_pid_p();
    printf("test_pid_antiwindup\n");       test_pid_antiwindup();
    printf("test_conv\n");                 test_conv();
    printf("test_win_modes\n");            test_win_modes();
    printf("test_win_limits\n");           test_win_limits();
    printf("test_deadband\n");             test_deadband();
    printf("test_end_cap\n");              test_end_cap();
    printf("test_mode_change_resets_i\n"); test_mode_change_resets_i();

    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}