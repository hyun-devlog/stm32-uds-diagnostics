#include "app/pid.h"

void pid_init(pid_ctrl_t *p, float kp, float ki, float out_min, float out_max)
{
    p->kp = kp;
    p->ki = ki;
    p->out_min = out_min;
    p->out_max = out_max;
    p->i = 0.0f;
}

void pid_reset(pid_ctrl_t *p) { p->i = 0.0f; }

/* 출력이 포화된 방향으로 오차가 계속되면 적분을 멈춘다 (조건부 적분) */
float pid_step(pid_ctrl_t *p, float err, float dt_s)
{
    float i_new = p->i + p->ki * err * dt_s;
    float u     = p->kp * err + i_new;

    if (u > p->out_max) {
        u = p->out_max;
        if (err > 0.0f) i_new = p->i;
    } else if (u < p->out_min) {
        u = p->out_min;
        if (err < 0.0f) i_new = p->i;
    }
    p->i = i_new;
    return u;
}