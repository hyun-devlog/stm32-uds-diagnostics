/* 모터 듀티 → 비교값 변환 단위시험 (맥북 호스트)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_motor.c -o build_test/test_motor */
#include <stdio.h>
#include "app/motor.h"

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

#define ARR 8399u

static void test_zero(void)                           /* 두 방식 모두 0 → 두 입력 low */
{
    motor_ccr_t c = motor_duty_to_ccr(0, ARR, 0);
    CHECK(c.in1 == 0u && c.in2 == 0u);
    c = motor_duty_to_ccr(0, ARR, 1);
    CHECK(c.in1 == 0u && c.in2 == 0u);
}

static void test_forward_reverse(void)                /* fast decay */
{
    motor_ccr_t c = motor_duty_to_ccr(500, ARR, 0);
    CHECK(c.in1 == 4200u && c.in2 == 0u);
    c = motor_duty_to_ccr(-300, ARR, 0);
    CHECK(c.in1 == 0u && c.in2 == 2520u);
}

static void test_slow_decay(void)                     /* 구동쪽 항상 high, 반대쪽 = 꺼진 구간 */
{
    motor_ccr_t c = motor_duty_to_ccr(500, ARR, 1);
    CHECK(c.in1 == 8400u && c.in2 == 4200u);
    c = motor_duty_to_ccr(-300, ARR, 1);
    CHECK(c.in2 == 8400u && c.in1 == 5880u);
    c = motor_duty_to_ccr(1000, ARR, 1);              /* 80 % 제한 → 꺼진 구간 20 % */
    CHECK(c.in1 == 8400u && c.in2 == 1680u);
}

static void test_clamp(void)                          /* REQ-WIN-003 */
{
    motor_ccr_t c = motor_duty_to_ccr(1000, ARR, 0);
    CHECK(c.in1 == 6720u);
    c = motor_duty_to_ccr(-32768, ARR, 0);
    CHECK(c.in2 == 6720u && c.in1 == 0u);
    CHECK(motor_clamp(801) == 800);
    CHECK(motor_clamp(-801) == -800);
    CHECK(motor_clamp(799) == 799);
}

static void test_brake(void)                          /* D-117: 두 입력 모두 항상 high */
{
    motor_ccr_t c = motor_brake_ccr(ARR);
    CHECK(c.in1 == ARR + 1u && c.in2 == ARR + 1u);
}

int main(void)
{
    printf("test_zero\n");            test_zero();
    printf("test_forward_reverse\n"); test_forward_reverse();
    printf("test_slow_decay\n");      test_slow_decay();
    printf("test_clamp\n");           test_clamp();
    printf("test_brake\n");           test_brake();

    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}