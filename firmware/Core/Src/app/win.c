#include "app/win.h"

int16_t win_cnt_to_pm(int32_t cnt)
{
    int32_t pm = (int32_t)(((int64_t)cnt * WIN_PM_MAX) / WIN_TRAVEL_CNT);

    if (pm >  32767) pm =  32767;
    if (pm < -32767) pm = -32767;
    return (int16_t)pm;
}

int32_t win_pm_to_cnt(int16_t pm) { return ((int32_t)pm * WIN_TRAVEL_CNT) / WIN_PM_MAX; }

void win_init(win_t *w, float kp, float ki, float out_max)
{
    w->mode = WIN_OFF;
    w->duty_cmd = 0;
    w->target_pm = 0;
    w->pos_pm = 0;
    w->out = 0;
    w->limit = 0u;
    pid_init(&w->pid, kp, ki, -out_max, out_max);
}

void win_set_mode(win_t *w, win_mode_t m)
{
    if (m != w->mode)
        pid_reset(&w->pid);
    w->mode = m;
}

int16_t win_step(win_t *w, int32_t cnt, float dt_s)
{
    float u = 0.0f;

    w->pos_pm = win_cnt_to_pm(cnt);
    w->limit  = 0u;
    if (w->mode == WIN_OPEN) {
        u = (float)w->duty_cmd;
    } else if (w->mode == WIN_POS) {
        int16_t tgt = w->target_pm;
        int32_t err, aerr;

        if (tgt < 0)          tgt = 0;              /* REQ-WIN-002: 목표도 범위 안으로 */
        if (tgt > WIN_PM_MAX) tgt = WIN_PM_MAX;
        err  = win_pm_to_cnt(tgt) - cnt;
        aerr = (err < 0) ? -err : err;
        u = pid_step(&w->pid, (float)err, dt_s);

        if (aerr <= WIN_STOP_CNT) {                 /* 정지 밴드: 출력 0, 적분 초기화 (D-101) */
            u = 0.0f;
            pid_reset(&w->pid);
        } else if (u > -(float)WIN_DB_PM && u < (float)WIN_DB_PM) {
            u = (err > 0) ? (float)WIN_DB_PM : -(float)WIN_DB_PM;   /* 데드존 보상 (D-101) */
        }

        if (u != 0.0f) {                            /* 끝 근처 감속: 가는 방향의 끝까지 남은 거리 (D-101) */
            int32_t dist = (u > 0.0f) ? (WIN_TRAVEL_CNT - cnt) : cnt;

            if (dist > 0 && dist < WIN_END_ZONE_CNT) {
                float cap = (float)WIN_DB_PM +
                            (float)(WIN_END_CAP_PM - WIN_DB_PM) * (float)dist / (float)WIN_END_ZONE_CNT;
                if (u >  cap) u =  cap;
                if (u < -cap) u = -cap;
            }
        }

        if ((cnt >= WIN_TRAVEL_CNT && u > 0.0f) || (cnt <= 0 && u < 0.0f)) {
            u = 0.0f;                               /* REQ-WIN-002: 끝 위치 밖으로 미는 출력 차단 */
            w->limit = 1u;
        }
    }
    w->out = (int16_t)u;
    return w->out;
}