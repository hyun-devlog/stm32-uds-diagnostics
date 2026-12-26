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
static uint8_t s_resources[DID_RESOURCES_LEN];   /* logTask가 dtcMutex 안에서 쓰고, diagTask가 dtcMutex 안에서 읽음 */
static uint8_t s_selftest[DID_SELFTEST_LEN];      /* 부팅 시 1회 쓰고 이후 읽기만 함 */

/* ---------- 읽기 함수 ---------- */
static void read_vin(uint8_t *out)        { memcpy(out, k_vin, DID_VIN_LEN); }
static void read_sw_version(uint8_t *out) { memcpy(out, k_sw_version, DID_SW_VERSION_LEN); }
static void read_window_pos(uint8_t *out) { out[0] = s_window_pos; }
static void read_resources(uint8_t *out)  { memcpy(out, s_resources, DID_RESOURCES_LEN); }
static void read_selftest(uint8_t *out)   { memcpy(out, s_selftest, DID_SELFTEST_LEN); }

/* ---------- DID 표 (diag-spec 6절) ---------- */
static const did_entry_t k_dids[] = {
    { DID_VIN,        DID_VIN_LEN,        DID_SESS_ALL,      read_vin        },  /* REQ-DIAG-009 */
    { DID_SW_VERSION, DID_SW_VERSION_LEN, DID_SESS_ALL,      read_sw_version },  /* REQ-DIAG-010 */
    { DID_WINDOW_POS, DID_WINDOW_POS_LEN, DID_SESS_EXTENDED, read_window_pos },  /* REQ-DIAG-011 */
    { DID_RESOURCES,  DID_RESOURCES_LEN,  DID_SESS_EXTENDED, read_resources  },  /* REQ-DIAG-020 */
    { DID_SELFTEST,   DID_SELFTEST_LEN,   DID_SESS_EXTENDED, read_selftest   },  /* REQ-DIAG-021 */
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

void did_set_resources(const uint16_t v[5])
{
    for (int i = 0; i < 5; i++) {
        s_resources[2 * i]      = (uint8_t)(v[i] >> 8);
        s_resources[2 * i + 1]  = (uint8_t)(v[i] & 0xFFu);
    }
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

void did_set_selftest(uint8_t ram_pass, uint32_t ram_us, uint32_t crc, uint32_t len, uint32_t crc_us)
{
    s_selftest[0] = ram_pass;
    put_u32(&s_selftest[1],  ram_us);
    put_u32(&s_selftest[5],  crc);
    put_u32(&s_selftest[9],  len);
    put_u32(&s_selftest[13], crc_us);
}