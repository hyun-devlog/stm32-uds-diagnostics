#include "app/pinch.h"

void pinch_init(pinch_t *p)
{
    p->blank  = 0u;
    p->low_n  = 0u;
    p->events = 0u;
}

void pinch_reset(pinch_t *p)
{
    p->blank = 0u;
    p->low_n = 0u;
}

int pinch_step(pinch_t *p, int16_t out_pm, int32_t dcnt, int32_t cnt, int32_t travel_cnt)
{
    if (out_pm < PINCH_MIN_DUTY_PM) {          /* 닫는 중이 아니거나 약하게 움직임: 다음 출발을 위해 초기화 */
        pinch_reset(p);
        return 0;
    }
    if (p->blank < PINCH_BLANK) {              /* 출발 직후 가속 구간 */
        p->blank++;
        p->low_n = 0u;
        return 0;
    }
    if (cnt >= travel_cnt - PINCH_END_EXCL_CNT) {   /* 닫힘 끝 근처 */
        p->low_n = 0u;
        return 0;
    }
    if (dcnt <= PINCH_STALL_CNT) {
        if (++p->low_n >= PINCH_DEBOUNCE) {
            pinch_reset(p);
            p->events++;
            return 1;
        }
    } else {
        p->low_n = 0u;
    }
    return 0;
}

int16_t pinch_reverse_target(int16_t pos_pm)
{
    int32_t t = (int32_t)pos_pm - PINCH_REVERSE_PM;

    return (int16_t)((t < 0) ? 0 : t);
}