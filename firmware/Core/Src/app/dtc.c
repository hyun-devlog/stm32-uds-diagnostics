#include "app/dtc.h"
#include <stddef.h>

#define T  DTC_DEBOUNCE_THRESHOLD

_Static_assert(T >= 1 && T <= 100, "debounce threshold must fit int8_t counter");

/* ---------- DTC 번호 (diag-spec 7절) ---------- */
static const uint32_t k_codes[DTC_COUNT] = {
    0x96011Cu,   /* B1601-1C  REQ-DIAG-012 */
    0x960219u,   /* B1602-19  REQ-DIAG-013 */
    0xC14087u,   /* U0140-87  REQ-DIAG-014 */
    0xF00047u,   /* U3000-47  REQ-DIAG-019 (decisions.md 2026-12-26) */
};

static dtc_entry_t s_dtc[DTC_COUNT];   /* RAM에만 저장 (D6) */
static uint32_t    s_clear_count;

static void reset_entry(dtc_entry_t *e, uint32_t code)
{
    e->code    = code;
    e->status  = DTC_ST_INIT;
    e->counter = 0;
}

/* 디바운스가 실패로 확정됨 */
static void on_failed(dtc_entry_t *e)
{
    e->status |= (uint8_t)(DTC_ST_TF | DTC_ST_TFTOC | DTC_ST_PDTC | DTC_ST_CDTC | DTC_ST_TFSLC);
    e->status &= (uint8_t)~(DTC_ST_TNCSLC | DTC_ST_TNCTOC);
}

/* 디바운스가 통과로 확정됨 */
static void on_passed(dtc_entry_t *e)
{
    e->status &= (uint8_t)~(DTC_ST_TF | DTC_ST_TNCSLC | DTC_ST_TNCTOC);
}

void dtc_init(void)
{
    for (int i = 0; i < DTC_COUNT; i++)
        reset_entry(&s_dtc[i], k_codes[i]);
}

void dtc_report(dtc_id_t id, int failed)
{
    dtc_entry_t *e;

    if ((unsigned)id >= (unsigned)DTC_COUNT)
        return;
    e = &s_dtc[id];

    if (failed) {
        if (e->counter < 0)
            e->counter = 0;                 /* jump up: 정상 이력이 고장 검출을 늦추지 않게 */
        if (e->counter < T)
            e->counter++;
        if (e->counter >= T)
            on_failed(e);
    } else {
        if (e->counter > -T)
            e->counter--;
        if (e->counter <= -T)
            on_passed(e);
    }
}

void dtc_report_final(dtc_id_t id, int failed)
{
    dtc_entry_t *e;

    if ((unsigned)id >= (unsigned)DTC_COUNT)
        return;
    e = &s_dtc[id];
    if (failed) {
        e->counter = T;          /* 디바운스를 다 마친 것과 같은 상태 */
        on_failed(e);
    } else {
        e->counter = -T;
        on_passed(e);
    }
}

void dtc_new_cycle(void)
{
    for (int i = 0; i < DTC_COUNT; i++) {
        uint8_t st = s_dtc[i].status;

        /* 끝난 사이클에서 검사를 마쳤고(TNCTOC=0) 실패하지 않았으면(TFTOC=0) pending 해제 */
        if ((st & DTC_ST_TNCTOC) == 0u && (st & DTC_ST_TFTOC) == 0u)
            st &= (uint8_t)~DTC_ST_PDTC;

        /* 새 사이클 시작: 이번 사이클 비트 초기화. confirmed는 유지(aging 미구현) */
        st &= (uint8_t)~DTC_ST_TFTOC;
        st |= DTC_ST_TNCTOC;
        s_dtc[i].status = st;
        /* 새 사이클 시작: 디바운스 카운터 초기화 (SWS_Dem_00344) */
        s_dtc[i].counter = 0;
    }
}

void dtc_clear_all(void)
{
    for (int i = 0; i < DTC_COUNT; i++)
        reset_entry(&s_dtc[i], k_codes[i]);
    s_clear_count++;
}

uint32_t dtc_clear_count(void) { return s_clear_count; }

uint8_t dtc_count(void) { return (uint8_t)DTC_COUNT; }

const dtc_entry_t *dtc_get(uint8_t index)
{
    return (index < (uint8_t)DTC_COUNT) ? &s_dtc[index] : NULL;
}

int8_t dtc_fdc(dtc_id_t id)
{
    int16_t c;

    if ((unsigned)id >= (unsigned)DTC_COUNT)
        return 0;
    c = s_dtc[id].counter;
    /* +T → +127, −T → −128. 곱셈을 먼저 해서 정수 나눗셈의 버림을 줄인다 */
    return (int8_t)((c >= 0) ? (c * 127) / T : (c * 128) / T);
}