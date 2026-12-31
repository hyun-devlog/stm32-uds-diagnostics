#include "app/security.h"
#include <string.h>

#define SEC_SECRET 0x5A3C96E1u   /* 학습용 고정 비밀: 펌웨어를 분석하면 드러난다 (D-123 한계) */
#define SEC_OFFSET 0x13572468u

/* 지연이 끝났으면 풀고 시도 횟수를 0으로 (D-119). 넘침에도 맞도록 뺄셈 비교 */
static void delay_update(sec_t *s, uint32_t now_ms)
{
    if (s->delay_on && (int32_t)(now_ms - s->delay_until) >= 0) {
        s->delay_on = 0u;
        s->attempts = 0u;
    }
}

void sec_init(sec_t *s, uint32_t now_ms, sec_rng_fn rng)
{
    memset(s, 0, sizeof *s);
    s->rng         = rng;
    s->delay_on    = 1u;                       /* 리셋으로 시도 횟수를 지우는 우회를 막음 (D-120) */
    s->delay_until = now_ms + SEC_DELAY_MS;
}

void sec_lock(sec_t *s)
{
    s->unlocked   = 0u;
    s->seed_valid = 0u;
}

uint8_t sec_request_seed(sec_t *s, uint32_t now_ms, uint8_t seed_out[SEC_SEED_LEN])
{
    uint32_t v;

    delay_update(s, now_ms);
    if (s->delay_on)
        return SEC_NRC_RTDNE;
    if (s->unlocked) {                         /* 이미 해제: Seed 0 (ISO 14229-1) */
        memset(seed_out, 0, SEC_SEED_LEN);
        return 0u;
    }
    if (s->rng == NULL)
        return SEC_NRC_CNC;                    /* 난수원이 없으면 Seed를 만들지 않음 */

    v = s->rng();
    if (v == 0u)
        return SEC_NRC_CNC;                    /* 0 = 난수 실패. 고정 Seed로 대체하지 않음 (D-133) */
    s->seed       = v;
    s->seed_valid = 1u;                        /* 다시 요청하면 새 Seed로 바뀜 */
    seed_out[0] = (uint8_t)(v >> 24);
    seed_out[1] = (uint8_t)(v >> 16);
    seed_out[2] = (uint8_t)(v >> 8);
    seed_out[3] = (uint8_t)v;
    return 0u;
}

uint8_t sec_send_key(sec_t *s, uint32_t now_ms, const uint8_t key[SEC_SEED_LEN])
{
    uint32_t k;

    delay_update(s, now_ms);
    if (s->delay_on)
        return SEC_NRC_RTDNE;                  /* 지연 중에는 Key를 비교하지 않음 (D-124) */
    if (!s->seed_valid)
        return SEC_NRC_RSE;

    s->seed_valid = 0u;                        /* 한 Seed에 Key는 한 번만 (D-121) */
    k = ((uint32_t)key[0] << 24) | ((uint32_t)key[1] << 16) |
        ((uint32_t)key[2] << 8) | key[3];

    if (k == sec_compute_key(s->seed)) {
        s->unlocked = 1u;
        s->attempts = 0u;
        s->cnt_unlock++;
        return 0u;
    }

    s->attempts++;
    s->cnt_fail++;
    if (s->attempts >= SEC_MAX_ATTEMPTS) {
        s->delay_on    = 1u;
        s->delay_until = now_ms + SEC_DELAY_MS;
        s->cnt_lockout++;
        return SEC_NRC_ENOA;
    }
    return SEC_NRC_IK;
}

int sec_unlocked(const sec_t *s)
{
    return s->unlocked != 0u;
}

uint32_t sec_compute_key(uint32_t seed)
{
    uint32_t x = seed ^ SEC_SECRET;
    x = (x << 7) | (x >> 25);
    return x + SEC_OFFSET;
}