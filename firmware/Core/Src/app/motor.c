#include "app/motor.h"
#include "tim.h"

static volatile int16_t s_duty;
static volatile int     s_slow;      /* 기본 slow decay (D-95) */
static volatile int     s_brake;     /* 1: 브레이크 중 (D-117) */

int motor_init(void)
{
    int err = 0;

    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3, 0u);   /* 시작 전 듀티 0 (REQ-SAFE-001) */
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4, 0u);
    err += (HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_3) != HAL_OK);
    err += (HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_4) != HAL_OK);

    __HAL_TIM_SET_COUNTER(&htim5, 0u);
    err += (HAL_TIM_Encoder_Start(&htim5, TIM_CHANNEL_ALL) != HAL_OK);
    s_duty = 0;
    s_brake = 0;
    s_slow = 1;                 /* Day 9 H5·H6: slow decay 출발 문턱 10 % (fast 55 % 이상) */
    return err;
}

void motor_set(int16_t duty_pm)
{
    motor_ccr_t c = motor_duty_to_ccr(duty_pm, __HAL_TIM_GET_AUTORELOAD(&htim1), s_slow);

    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4, c.in1);   /* IN1 = PE14 */
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3, c.in2);   /* IN2 = PE13 */
    s_duty = motor_clamp(duty_pm);
    s_brake = 0;
}

void motor_brake(void)
{
    motor_ccr_t c = motor_brake_ccr(__HAL_TIM_GET_AUTORELOAD(&htim1));

    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4, c.in1);
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3, c.in2);
    s_duty  = 0;
    s_brake = 1;
}

int motor_braking(void) { return s_brake; }

void motor_set_decay(int slow)
{
    s_slow = (slow != 0);       /* PWM은 motorTask의 다음 motor_set에서 반영 (쓰는 곳을 한 태스크로) */
}

int16_t motor_duty(void)        { return s_duty; }
int     motor_decay(void)       { return s_slow; }
int32_t motor_count(void)       { return MOTOR_ENC_SIGN * (int32_t)__HAL_TIM_GET_COUNTER(&htim5); }
void    motor_count_reset(void) { __HAL_TIM_SET_COUNTER(&htim5, 0u); }