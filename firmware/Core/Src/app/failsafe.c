#include "app/failsafe.h"

void fs_init(failsafe_t *f)
{
    f->st          = FS_NORMAL;
    f->warn_on     = 0u;
    f->stop_latch  = 0u;
    f->fault_latch = 0u;
    f->degraded    = 0u;
    f->pinch_n     = 0u;
    f->warn_ms     = 0u;
    f->pinch_ms    = 0u;
    for (int i = 0; i < (int)FS_STATE_COUNT; i++)
        f->enter_n[i] = 0u;
}

fs_state_t fs_step(failsafe_t *f, const fs_in_t *in, uint32_t now_ms)
{
    fs_state_t st;

    if (in->new_cycle) {                        /* DEGRADED는 새 운전 사이클에서만 해제 (D-149) */
        f->degraded = 0u;
        f->pinch_n  = 0u;
    }

    if (in->pinch) {                            /* 창 안의 반복 끼임 세기. 시각 차는 부호 없는 뺄셈 (틱 넘침 안전) */
        if (f->pinch_n == 0u || (uint32_t)(now_ms - f->pinch_ms) > FS_PINCH_WINDOW_MS)
            f->pinch_n = 1u;
        else if (f->pinch_n < 255u)
            f->pinch_n++;
        f->pinch_ms = now_ms;
        if (f->pinch_n >= FS_PINCH_DEGRADE_N)
            f->degraded = 1u;
    }

    if (in->link_warn) {                        /* 경고 사건마다 유지 시간을 다시 시작 */
        f->warn_on = 1u;
        f->warn_ms = now_ms;
    } else if (f->warn_on && (uint32_t)(now_ms - f->warn_ms) >= FS_WARN_HOLD_MS) {
        f->warn_on = 0u;
    }

    /* 출력 금지 상태는 원인이 사라지고 새 명령이 와야 풀린다 (D-105와 같은 원칙, D-149) */
    if (in->link_lost)
        f->stop_latch = 1u;
    else if (f->stop_latch && in->new_req)
        f->stop_latch = 0u;

    if (in->dtc_failed)
        f->fault_latch = 1u;
    else if (f->fault_latch && in->new_req)
        f->fault_latch = 0u;

    st = f->fault_latch ? FS_FAULT :
         f->stop_latch  ? FS_SAFE_STOP :
         f->degraded    ? FS_DEGRADED :
         f->warn_on     ? FS_WARNING : FS_NORMAL;
    if (st != f->st)
        f->enter_n[st]++;
    f->st = st;
    return st;
}

fs_out_t fs_limits(fs_state_t st)
{
    fs_out_t o = { 0u, 0u, 0 };

    switch (st) {
    case FS_NORMAL:
    case FS_WARNING:  o.allow_close = 1u; o.allow_open = 1u; o.duty_max_pm = FS_DUTY_MAX_PM; break;
    case FS_DEGRADED: o.allow_open  = 1u;                    o.duty_max_pm = FS_DUTY_MAX_PM; break;
    default:          break;                    /* SAFE_STOP, FAULT: 출력 금지 */
    }
    return o;
}

int16_t fs_apply(fs_state_t st, int16_t out_pm)
{
    fs_out_t o = fs_limits(st);

    if (out_pm > 0 && !o.allow_close) return 0;
    if (out_pm < 0 && !o.allow_open)  return 0;
    if (out_pm >  o.duty_max_pm) return o.duty_max_pm;
    if (out_pm < -o.duty_max_pm) return (int16_t)-o.duty_max_pm;
    return out_pm;
}