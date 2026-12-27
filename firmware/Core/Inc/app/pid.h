#ifndef APP_PID_H
#define APP_PID_H

/* PI 제어 + 조건부 적분(anti-windup). D항은 쓰지 않음 (엔코더 양자화 잡음, Day 9 범위) */
typedef struct
{
  float kp, ki; /* 출력 단위 / 오차 단위, 출력 단위 / (오차 단위·s) */
  float i;      /* 적분항 (출력 단위) */
  float out_min, out_max;
} pid_ctrl_t;

void pid_init(pid_ctrl_t* p, float kp, float ki, float out_min, float out_max);
void pid_reset(pid_ctrl_t* p);
float pid_step(pid_ctrl_t* p, float err, float dt_s);

#endif