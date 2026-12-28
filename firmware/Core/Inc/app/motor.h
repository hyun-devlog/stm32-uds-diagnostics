#ifndef APP_MOTOR_H
#define APP_MOTOR_H
#include <stdint.h>

/* M1 포트: IN1 = PE14(TIM1_CH4), IN2 = PE13(TIM1_CH3), 엔코더 = TIM5 (PA0/PA1)
   듀티 단위: ‰(0.1 %). +는 IN1 쪽 구동(차 앞쪽 회전), -는 IN2 쪽 구동 */
#define MOTOR_DUTY_MAX_PM 800 /* 80.0 % 상한 (REQ-WIN-003) */
#define MOTOR_ENC_SIGN (-1)   /* + 듀티(차 앞쪽 회전)에 카운트가 감소 → 부호 반전 (Day 9 실험 ①) */

typedef struct
{
  uint32_t in1, in2;
} motor_ccr_t;

static inline int16_t motor_clamp(int16_t pm)
{
  if (pm > MOTOR_DUTY_MAX_PM)
    return MOTOR_DUTY_MAX_PM;
  if (pm < -MOTOR_DUTY_MAX_PM)
    return -MOTOR_DUTY_MAX_PM;
  return pm;
}

/* 하드웨어 비의존: 듀티(‰) → IN1/IN2 비교값.
   PWM mode 1: CNT < CCR 동안 high. CCR = ARR+1 이면 항상 high.
   slow = 0: fast decay (반대쪽 0, 꺼진 구간 관성 회전)
   slow = 1: slow decay (구동쪽 항상 high, 반대쪽이 꺼진 구간 동안 high → 브레이크)
   0 은 두 방식 모두 두 입력 low: 리셋 때와 같은 상태 (REQ-SAFE-001) */
static inline motor_ccr_t motor_duty_to_ccr(int16_t pm, uint32_t arr, int slow)
{
  motor_ccr_t c = { 0u, 0u };
  int16_t d = motor_clamp(pm);
  uint32_t mag = (uint32_t)((d < 0) ? -d : d);
  uint32_t top = arr + 1u;
  uint32_t on = (top * mag) / 1000u;

  if (d == 0)
    return c;
  if (!slow)
  {
    if (d > 0)
      c.in1 = on;
    else
      c.in2 = on;
  }
  else
  {
    if (d > 0)
    {
      c.in1 = top;
      c.in2 = top - on;
    }
    else
    {
      c.in2 = top;
      c.in1 = top - on;
    }
  }
  return c;
}

/* 브레이크: 두 입력 모두 항상 high (SA8870C: 권선 단락, slow decay). 통신 두절 정지용 (D-117) */
static inline motor_ccr_t motor_brake_ccr(uint32_t arr)
{
  motor_ccr_t c = { arr + 1u, arr + 1u };
  return c;
}

int motor_init(void);            /* 반환: 0 성공, 그 외 실패한 HAL 호출 수 */
void motor_set(int16_t duty_pm); /* 브레이크도 풀린다 */
void motor_brake(void);          /* 듀티 0 + 브레이크. 다음 motor_set까지 유지 (D-117) */
int motor_braking(void);         /* 1: 브레이크 중 */
int16_t motor_duty(void);
void motor_set_decay(int slow); /* 다음 motor_set부터 반영 */
int motor_decay(void);          /* 1: slow, 0: fast */
int32_t motor_count(void);
void motor_count_reset(void);

#endif