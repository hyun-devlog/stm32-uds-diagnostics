#include "app/fault.h"
#include <string.h>

static fault_info_t s_f[DTC_COUNT];
static uint32_t     s_next_ms;       /* 다음 판정 시각 */
static uint32_t     s_last_ms;       /* 직전 판정 시각 */
static uint32_t     s_max_gap_ms;
static int          s_fdc_log;
static uint32_t     s_seen_clear;    /* 마지막으로 본 dtc_clear_count() */

/* 마감 시각이 지났는지. uint32 넘침에도 맞도록 뺄셈으로 비교 (isotp.c, uds.c와 같은 방식) */
static int time_reached(uint32_t now_ms, uint32_t deadline)
{
    return (int32_t)(now_ms - deadline) >= 0;
}

void fault_init(uint32_t now_ms)
{
    memset(s_f, 0, sizeof s_f);
    s_next_ms    = now_ms + DTC_JUDGE_PERIOD_MS;
    s_last_ms    = now_ms;
    s_max_gap_ms = 0u;
    s_fdc_log    = 0;
    s_seen_clear = dtc_clear_count();
}

static void toggle(dtc_id_t id, uint32_t now_ms)
{
    s_f[id].on = (uint8_t)!s_f[id].on;
    if (s_f[id].on)
        s_f[id].t_on_ms = now_ms;
}

void fault_command(char c, uint32_t now_ms)
{
    switch (c) {
    case 'p': s_f[DTC_POS_RANGE].pulse = 1u;         break;
    case 'P': toggle(DTC_POS_RANGE, now_ms);         break;
    case 'i': s_f[DTC_MOTOR_OVERCURRENT].pulse = 1u; break;
    case 'I': toggle(DTC_MOTOR_OVERCURRENT, now_ms); break;
    case 'b': s_f[DTC_BCM_LOST].pulse = 1u;          break;
    case 'B': toggle(DTC_BCM_LOST, now_ms);          break;
    case '0':
        for (int i = 0; i < DTC_COUNT; i++) s_f[i].on = 0u;
        break;
    case 'y': dtc_new_cycle();                       break;
    case 'f': s_fdc_log = !s_fdc_log;                break;
    default:                                         break;   /* 줄바꿈 등은 무시 */
    }
}

int fault_poll(uint32_t now_ms, uint8_t *new_regs)
{
    uint32_t gap;

    *new_regs = 0u;
    if (!time_reached(now_ms, s_next_ms))
        return 0;

    gap = now_ms - s_last_ms;
    if (gap > s_max_gap_ms)
        s_max_gap_ms = gap;
    s_last_ms  = now_ms;
    s_next_ms += DTC_JUDGE_PERIOD_MS;                /* 평균 주기 유지 */
    if (time_reached(now_ms, s_next_ms))
        s_next_ms = now_ms + DTC_JUDGE_PERIOD_MS;    /* 한 주기 이상 밀리면 따라잡지 않음 */

    /* 0x14로 지워졌으면, 켜져 있는 지속 고장의 측정 기준을 지금으로 (H3: 삭제 → 재등록 시간) */
    if (dtc_clear_count() != s_seen_clear) {
        s_seen_clear = dtc_clear_count();
        for (int i = 0; i < DTC_COUNT; i++)
            if (s_f[i].on) s_f[i].t_on_ms = now_ms;
    }

    for (int i = 0; i < DTC_MON_COUNT; i++) {        /* 리셋 원인 DTC는 판정 대상 아님 (D-84) */
        fault_info_t *f = &s_f[i];
        int failed = f->on || f->pulse || (f->mon > 0);   /* 주입 고장 또는 실제 감시 결과 (D-110) */
        uint8_t tf;

        f->pulse = 0u;                               /* 순간 고장은 판정 1회로 끝 */
        if (!failed && f->mon < 0)
            continue;                                /* 감시 시작 전: 통과로도 보고하지 않음 (TNC 비트 유지) */
        dtc_report((dtc_id_t)i, failed);

        tf = (uint8_t)((dtc_get((uint8_t)i)->status & DTC_ST_TF) != 0u);
        if (tf && !f->was_tf) {
            f->regs++;
            f->latency_ms = f->on ? (now_ms - f->t_on_ms) : 0u;
            *new_regs |= (uint8_t)(1u << i);
        }
        f->was_tf = tf;
    }
    return 1;
}

void fault_set_monitor(dtc_id_t id, int8_t result)
{
    if ((unsigned)id < (unsigned)DTC_COUNT)
        s_f[id].mon = result;
}

const fault_info_t *fault_info(dtc_id_t id)
{
    return ((unsigned)id < (unsigned)DTC_COUNT) ? &s_f[id] : NULL;
}

uint32_t fault_max_gap_ms(void) { return s_max_gap_ms; }
int      fault_fdc_log(void)    { return s_fdc_log; }