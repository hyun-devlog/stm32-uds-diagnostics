#include "app/did.h"
#include "app/uds.h"
#include <stddef.h>
#include <string.h>

/* ---------- 고정 데이터 ---------- */
/* 문자열 끝의 '\0'은 응답에 싣지 않는다. 길이는 컴파일할 때 검사 */
static const char k_vin[]        = "LRNUDS12345678901";   /* 학습용 가짜 VIN (I, O, Q 없음) */
static const char k_sw_version[] = DID_SW_VERSION_STR;

_Static_assert(sizeof k_vin - 1u == DID_VIN_LEN, "VIN must be 17 bytes");
_Static_assert(sizeof k_sw_version - 1u == DID_SW_VERSION_LEN, "SW version length");

/* ---------- 바뀌는 데이터 ---------- */
static uint8_t s_window_pos = 0u;   /* 메인 루프에서만 쓰고 읽음 */

/* ---------- 읽기 함수 ---------- */
static void read_vin(uint8_t *out)        { memcpy(out, k_vin, DID_VIN_LEN); }
static void read_sw_version(uint8_t *out) { memcpy(out, k_sw_version, DID_SW_VERSION_LEN); }
static void read_window_pos(uint8_t *out) { out[0] = s_window_pos; }

/* ---------- DID 표 (diag-spec 6절) ---------- */
static const did_entry_t k_dids[] = {
    { DID_VIN,        DID_VIN_LEN,        DID_SESS_ALL,      read_vin        },  /* REQ-DIAG-009 */
    { DID_SW_VERSION, DID_SW_VERSION_LEN, DID_SESS_ALL,      read_sw_version },  /* REQ-DIAG-010 */
    { DID_WINDOW_POS, DID_WINDOW_POS_LEN, DID_SESS_EXTENDED, read_window_pos },  /* REQ-DIAG-011 */
};
#define N_DIDS (sizeof k_dids / sizeof k_dids[0])

/* ---------- 공개 함수 ---------- */
const did_entry_t *did_find(uint16_t id)
{
    for (size_t i = 0; i < N_DIDS; i++)
        if (k_dids[i].id == id)
            return &k_dids[i];
    return NULL;
}

int did_allowed(const did_entry_t *d, uint8_t session)
{
    uint8_t bit;
    switch (session) {
    case UDS_SESSION_DEFAULT:  bit = DID_SESS_DEFAULT;  break;
    case UDS_SESSION_EXTENDED: bit = DID_SESS_EXTENDED; break;
    default:                   return 0;
    }
    return (d->sessions & bit) != 0u;
}

void did_set_window_pos(uint8_t percent)
{
    s_window_pos = (percent > 100u) ? 100u : percent;
}