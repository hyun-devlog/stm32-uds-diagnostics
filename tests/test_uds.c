/* UDS 디스패처 단위시험 (맥북 호스트)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_uds.c firmware/Core/Src/app/uds.c firmware/Core/Src/app/did.c firmware/Core/Src/app/dtc.c firmware/Core/Src/app/security.c -o build_test/test_uds */
#include <stdio.h>
#include <string.h>
#include "app/uds.h"
#include "app/did.h"
#include "app/dtc.h"
#include "app/security.h"

/* "지원하지 않는 서비스" 시험에 쓰는 SID.
   구현 계획(Day 1~21)에 없는 서비스를 고른다. 서비스를 추가하면 여기부터 확인 */
#define SID_UNSUPPORTED 0x23u   /* ReadMemoryByAddress */

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- 도우미 ---- */
static uint8_t  g_rsp[UDS_RSP_MAX];
static uint16_t g_rsp_len;
static int      g_sent;

/* ---- 0x22 ReadDataByIdentifier (REQ-DIAG-008~011) ----
   기대값은 did.c가 아니라 diag-spec 6절에서 가져온다 */
static const uint8_t k_exp_vin[17] = { 'L','R','N','U','D','S','1','2','3','4','5','6','7','8','9','0','1' };
static const uint8_t k_exp_ver[8]  = { 'S','W',' ','0','.','4','.','0' };


/* 요청 하나를 보내고 응답을 g_rsp에 받는다 */
static void req(uds_t *u, const uint8_t *r, uint16_t n, uint8_t functional, uint32_t now)
{
    memset(g_rsp, 0, sizeof g_rsp);
    g_rsp_len = 0;
    g_sent = uds_handle(u, r, n, functional, now, g_rsp, &g_rsp_len);
}

/* 응답이 정확히 이 바이트들인가 */
static int rsp_is(const uint8_t *exp, uint16_t n)
{
    return g_sent == 1 && g_rsp_len == n && memcmp(g_rsp, exp, n) == 0;
}

/* 부정 응답 7F <sid> <nrc> 인가 */
static int nrc_is(uint8_t sid, uint8_t nrc)
{
    const uint8_t exp[3] = { UDS_NEG_RSP_SID, sid, nrc };
    return rsp_is(exp, 3);
}

/* ---- 0x10 / 0x3E 정상 동작 ---- */
static void test_dsc_extended(void)
{
    uds_t u; uds_init(&u);
    const uint8_t r[2]   = { 0x10, 0x03 };
    const uint8_t exp[6] = { 0x50, 0x03, 0x00, 0x32, 0x01, 0xF4 };  /* P2 50 ms, P2* 500×10 ms */

    CHECK(u.session == UDS_SESSION_DEFAULT);
    req(&u, r, 2, 0, 0);
    CHECK(rsp_is(exp, 6));
    CHECK(u.session == UDS_SESSION_EXTENDED);
}

static void test_dsc_back_to_default(void)
{
    uds_t u; uds_init(&u);
    const uint8_t ext[2] = { 0x10, 0x03 };
    const uint8_t def[2] = { 0x10, 0x01 };
    const uint8_t exp[6] = { 0x50, 0x01, 0x00, 0x32, 0x01, 0xF4 };

    req(&u, ext, 2, 0, 0);
    req(&u, def, 2, 0, 10);
    CHECK(rsp_is(exp, 6));
    CHECK(u.session == UDS_SESSION_DEFAULT);
}

static void test_dsc_suppressed_still_changes_session(void)
{
    /* 10 83: 억제 비트 + 확장 세션 → 응답은 없지만 세션은 바뀐다 */
    uds_t u; uds_init(&u);
    const uint8_t r[2] = { 0x10, 0x83 };
    req(&u, r, 2, 0, 0);
    CHECK(g_sent == 0);
    CHECK(u.session == UDS_SESSION_EXTENDED);
}

static void test_tester_present(void)
{
    uds_t u; uds_init(&u);
    const uint8_t r[2]   = { 0x3E, 0x00 };
    const uint8_t exp[2] = { 0x7E, 0x00 };
    req(&u, r, 2, 0, 0);
    CHECK(rsp_is(exp, 2));
}

static void test_empty_request(void)
{
    uds_t u; uds_init(&u);
    req(&u, NULL, 0, 0, 0);
    CHECK(g_sent == 0);
}

/* ---- 실험 ①: S3 ---- */
static void test_s3_timeout(void)
{
    uds_t u; uds_init(&u);
    const uint8_t r[2] = { 0x10, 0x03 };

    req(&u, r, 2, 0, 100);                         /* 마감 = 100 + 5000 = 5100 */
    uds_poll(&u, 5099);
    CHECK(u.session == UDS_SESSION_EXTENDED);      /* 1 ms 전: 아직 확장 */
    uds_poll(&u, 5100);
    CHECK(u.session == UDS_SESSION_DEFAULT);       /* 마감: 기본으로 복귀 */
    CHECK(u.cnt_s3_timeout == 1);
}

static void test_s3_restarted_by_tester_present(void)
{
    uds_t u; uds_init(&u);
    const uint8_t ext[2] = { 0x10, 0x03 };
    const uint8_t tp[2]  = { 0x3E, 0x80 };         /* 응답 없는 유지 신호 */

    req(&u, ext, 2, 0, 0);
    req(&u, tp, 2, 0, 4000);                       /* 마감 → 9000 */
    CHECK(g_sent == 0);
    uds_poll(&u, 5000);
    CHECK(u.session == UDS_SESSION_EXTENDED);      /* 원래 마감(5000)이 지났지만 유지 */
    uds_poll(&u, 8999);
    CHECK(u.session == UDS_SESSION_EXTENDED);
    uds_poll(&u, 9000);
    CHECK(u.session == UDS_SESSION_DEFAULT);
}

static void test_s3_not_counted_in_default(void)
{
    uds_t u; uds_init(&u);
    uds_poll(&u, 100000);
    CHECK(u.session == UDS_SESSION_DEFAULT && u.cnt_s3_timeout == 0);
}

static void test_s3_wrap(void)
{
    /* 시각이 uint32 끝에서 0으로 넘어가도 S3가 맞아야 한다 */
    uds_t u; uds_init(&u);
    const uint8_t r[2] = { 0x10, 0x03 };
    uint32_t t0 = 0xFFFFFF00u;                     /* 넘어가기 256 ms 전, 마감은 넘은 뒤 */

    req(&u, r, 2, 0, t0);
    uds_poll(&u, t0 + 10u);                        /* 시각은 넘기 전, 마감은 넘은 뒤 */
    CHECK(u.session == UDS_SESSION_EXTENDED);
    uds_poll(&u, t0 + 4999u);
    CHECK(u.session == UDS_SESSION_EXTENDED);
    uds_poll(&u, t0 + 5000u);
    CHECK(u.session == UDS_SESSION_DEFAULT);
}

/* ---- 실험 ②: 오류 하나 ---- */
static void test_single_errors(void)
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ SID_UNSUPPORTED, 0xF1, 0x90 }, 3, 0, 0);
    CHECK(nrc_is(SID_UNSUPPORTED, UDS_NRC_SNS));   /* 미지원 SID */

    req(&u, (const uint8_t[]){ 0x10 }, 1, 0, 0);
    CHECK(nrc_is(0x10, UDS_NRC_IMLOIF));           /* 서브 기능 없음 */

    req(&u, (const uint8_t[]){ 0x10, 0x03, 0x00 }, 3, 0, 0);
    CHECK(nrc_is(0x10, UDS_NRC_IMLOIF));           /* 전체 길이 초과 */
    CHECK(u.session == UDS_SESSION_DEFAULT);       /* 실패한 요청은 세션을 바꾸지 않음 */

    req(&u, (const uint8_t[]){ 0x3E, 0x80 }, 2, 0, 0);
    CHECK(g_sent == 0);                            /* 긍정 응답 억제 */

    req(&u, (const uint8_t[]){ 0x3E }, 1, 0, 0);
    CHECK(nrc_is(0x3E, UDS_NRC_IMLOIF));
}

/* ---- 실험 ③: 오류 두 개 → 판정 순서상 앞선 NRC ---- */
static void test_mixed_errors(void)
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ SID_UNSUPPORTED, 0xF1 }, 2, 0, 0);
    CHECK(nrc_is(SID_UNSUPPORTED, UDS_NRC_SNS));   /* SID(1) > 길이 */

    req(&u, (const uint8_t[]){ 0x10, 0x05, 0x00 }, 3, 0, 0);
    CHECK(nrc_is(0x10, UDS_NRC_SFNS));             /* 서브 기능(5) > 전체 길이(7) */

    req(&u, (const uint8_t[]){ 0x10 }, 1, 0, 0);
    CHECK(nrc_is(0x10, UDS_NRC_IMLOIF));           /* 최소 길이(4) > 서브 기능(5) */

    req(&u, (const uint8_t[]){ 0x3E, 0x05 }, 2, 0, 0);
    CHECK(nrc_is(0x3E, UDS_NRC_SFNS));

    req(&u, (const uint8_t[]){ 0x3E, 0x85, 0x00 }, 3, 0, 0);
    CHECK(nrc_is(0x3E, UDS_NRC_SFNS));             /* 억제 비트가 있어도 NRC는 보냄 */
}

/* ---- 기능 주소(0x7DF)에서의 NRC 억제 ---- */
static void test_functional_suppression(void)
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ SID_UNSUPPORTED, 0xF1 }, 2, 1, 0);
    CHECK(g_sent == 0);                            /* 0x11 억제 */

    req(&u, (const uint8_t[]){ 0x10, 0x05 }, 2, 1, 0);
    CHECK(g_sent == 0);                            /* 0x12 억제 */

    req(&u, (const uint8_t[]){ 0x3E, 0x80, 0x00 }, 3, 1, 0);
    CHECK(nrc_is(0x3E, UDS_NRC_IMLOIF));           /* 0x13은 억제 목록에 없음 */

    req(&u, (const uint8_t[]){ 0x3E, 0x80 }, 2, 1, 0);
    CHECK(g_sent == 0);                            /* 긍정 응답 억제 */

    req(&u, (const uint8_t[]){ 0x3E, 0x00 }, 2, 1, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x7E, 0x00 }, 2));  /* 기능 주소여도 긍정 응답은 보냄 */
}

static void test_s3_restarted_by_negative_request(void)
{
    /* decisions.md A안: 부정 응답을 받은 요청도 S3를 다시 시작한다 */
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ 0x10, 0x03 }, 2, 0, 0);
    req(&u, (const uint8_t[]){ 0x10, 0x05 }, 2, 0, 4000);   /* 마감 → 9000 */
    CHECK(nrc_is(0x10, UDS_NRC_SFNS));
    CHECK(u.session == UDS_SESSION_EXTENDED);                /* 실패한 요청은 세션을 바꾸지 않음 */
    uds_poll(&u, 8999);
    CHECK(u.session == UDS_SESSION_EXTENDED);
    uds_poll(&u, 9000);
    CHECK(u.session == UDS_SESSION_DEFAULT);
}

/* 응답의 off 위치부터 <DID 2B> <데이터>가 있는가 */
static int has_did_at(uint16_t off, uint16_t did, const uint8_t *data, uint16_t n)
{
    return g_rsp_len >= off + 2u + n &&
           g_rsp[off] == (uint8_t)(did >> 8) && g_rsp[off + 1u] == (uint8_t)(did & 0xFFu) &&
           memcmp(&g_rsp[off + 2u], data, n) == 0;
}

static void test_rdbi_vin(void)                       /* REQ-DIAG-009 */
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ 0x22, 0xF1, 0x90 }, 3, 0, 0);      /* 기본 세션 */
    CHECK(g_sent == 1 && g_rsp[0] == 0x62 && g_rsp_len == 1 + 2 + 17);
    CHECK(has_did_at(1, 0xF190, k_exp_vin, 17));

    req(&u, (const uint8_t[]){ 0x10, 0x03 }, 2, 0, 0);            /* 확장 세션 */
    req(&u, (const uint8_t[]){ 0x22, 0xF1, 0x90 }, 3, 0, 0);
    CHECK(has_did_at(1, 0xF190, k_exp_vin, 17));
}

static void test_rdbi_sw_version(void)                /* REQ-DIAG-010 */
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ 0x22, 0xF1, 0x95 }, 3, 0, 0);
    CHECK(g_sent == 1 && g_rsp[0] == 0x62 && g_rsp_len == 1 + 2 + 8);
    CHECK(has_did_at(1, 0xF195, k_exp_ver, 8));
}

static void test_rdbi_window_pos_session(void)        /* REQ-DIAG-011 */
{
    uds_t u; uds_init(&u);
    did_set_window_pos(42);

    req(&u, (const uint8_t[]){ 0x22, 0x01, 0x01 }, 3, 0, 0);      /* 기본 세션: 읽기 불가 */
    CHECK(nrc_is(0x22, UDS_NRC_ROOR));

    req(&u, (const uint8_t[]){ 0x10, 0x03 }, 2, 0, 0);
    req(&u, (const uint8_t[]){ 0x22, 0x01, 0x01 }, 3, 0, 0);      /* 확장 세션: 읽기 가능 */
    CHECK(rsp_is((const uint8_t[]){ 0x62, 0x01, 0x01, 42 }, 4));

    did_set_window_pos(150);                                       /* 범위 밖 → 100으로 */
    req(&u, (const uint8_t[]){ 0x22, 0x01, 0x01 }, 3, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x62, 0x01, 0x01, 100 }, 4));
}

static void test_rdbi_resources(void)                  /* REQ-DIAG-020 */
{
    uds_t u; uds_init(&u);
    did_set_resources((const uint16_t[]){ 1672, 744, 1236, 840, 6344 });

    req(&u, (const uint8_t[]){ 0x22, 0x01, 0x02 }, 3, 0, 0);      /* 기본 세션: 읽기 불가 */
    CHECK(nrc_is(0x22, UDS_NRC_ROOR));

    req(&u, (const uint8_t[]){ 0x10, 0x03 }, 2, 0, 0);
    req(&u, (const uint8_t[]){ 0x22, 0x01, 0x02 }, 3, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x62, 0x01, 0x02,
                                    0x06, 0x88, 0x02, 0xE8, 0x04, 0xD4, 0x03, 0x48, 0x18, 0xC8 }, 13));
}

static void test_rdbi_length(void)                    /* REQ-DIAG-008: 1 + 2n */
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ 0x22 }, 1, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_IMLOIF));                           /* DID 없음 */
    req(&u, (const uint8_t[]){ 0x22, 0xF1 }, 2, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_IMLOIF));                           /* DID 반쪽 */
    req(&u, (const uint8_t[]){ 0x22, 0xF1, 0x90, 0x00 }, 4, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_IMLOIF));                           /* 1바이트 남음 */
    req(&u, (const uint8_t[]){ 0x22, 0x12, 0x34, 0x56 }, 4, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_IMLOIF));                           /* 없는 DID여도 길이가 먼저 */
}

static void test_rdbi_unknown_did(void)               /* REQ-DIAG-008: 0x31, REQ-DIAG-007 */
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ 0x22, 0x12, 0x34 }, 3, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_ROOR));
    req(&u, (const uint8_t[]){ 0x22, 0x12, 0x34 }, 3, 1, 0);      /* 기능 주소: 0x31 억제 */
    CHECK(g_sent == 0);
}

static void test_rdbi_multi(void)                     /* REQ-DIAG-008: 순서, 상한 */
{
    uds_t u; uds_init(&u);
    did_set_window_pos(7);

    req(&u, (const uint8_t[]){ 0x10, 0x03 }, 2, 0, 0);
    req(&u, (const uint8_t[]){ 0x22, 0x01, 0x01, 0xF1, 0x95 }, 5, 0, 0);   /* 요청 순서대로 */
    CHECK(g_sent == 1 && g_rsp[0] == 0x62 && g_rsp_len == 1 + 3 + 10);
    CHECK(has_did_at(1, 0x0101, (const uint8_t[]){ 7 }, 1));
    CHECK(has_did_at(4, 0xF195, k_exp_ver, 8));

    req(&u, (const uint8_t[]){ 0x22, 0xF1,0x90, 0xF1,0x95, 0x01,0x01, 0xF1,0x90 }, 9, 0, 0);
    CHECK(g_sent == 1 && g_rsp_len == 1 + 19 + 10 + 3 + 19);      /* 4개: 상한 안 */

    req(&u, (const uint8_t[]){ 0x22, 0xF1,0x90, 0xF1,0x95, 0x01,0x01, 0xF1,0x90, 0xF1,0x95 }, 11, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_IMLOIF));                           /* 5개: 상한 초과 */
}

static void test_rdbi_partial(void)                   /* REQ-DIAG-008: 일부만 읽기 가능 (설계 가정) */
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ 0x22, 0xF1, 0x90, 0x01, 0x01 }, 5, 0, 0);   /* 기본 세션 */
    CHECK(g_sent == 1 && g_rsp_len == 1 + 2 + 17);                 /* 0x0101은 빠짐 */
    CHECK(has_did_at(1, 0xF190, k_exp_vin, 17));

    req(&u, (const uint8_t[]){ 0x22, 0x12, 0x34, 0xF1, 0x95 }, 5, 0, 0);   /* 없는 DID가 앞 */
    CHECK(g_sent == 1 && g_rsp_len == 1 + 2 + 8);
    CHECK(has_did_at(1, 0xF195, k_exp_ver, 8));
}

/* ---- 0x19 ReadDTCInformation, 0x14 ClearDiagnosticInformation (REQ-DIAG-015~017) ----
   기대값은 diag-spec 7절에서 가져온다 */
static void make_pos_fault(void)                      /* B1601-1C를 등록 상태로 */
{
    for (int i = 0; i < DTC_DEBOUNCE_THRESHOLD; i++) dtc_report(DTC_POS_RANGE, 1);
}

static void test_rdtc_count(void)                     /* REQ-DIAG-015 */
{
    uds_t u; uds_init(&u); dtc_init();

    req(&u, (const uint8_t[]){ 0x19, 0x01, 0x09 }, 3, 0, 0);       /* TF | CDTC */
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x01, 0x7F, 0x04, 0x00, 0x00 }, 6));

    make_pos_fault();
    req(&u, (const uint8_t[]){ 0x19, 0x01, 0x09 }, 3, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x01, 0x7F, 0x04, 0x00, 0x01 }, 6));

    req(&u, (const uint8_t[]){ 0x19, 0x01, 0xFF }, 3, 0, 0);       /* 0x50도 마스크와 겹침 (DTC 4개) */
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x01, 0x7F, 0x04, 0x00, 0x04 }, 6));
}

static void test_rdtc_list(void)                      /* REQ-DIAG-016 */
{
    uds_t u; uds_init(&u); dtc_init();

    req(&u, (const uint8_t[]){ 0x19, 0x02, 0x09 }, 3, 0, 0);       /* 고장 없음 */
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x02, 0x7F }, 3));

    make_pos_fault();
    req(&u, (const uint8_t[]){ 0x19, 0x02, 0x09 }, 3, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x02, 0x7F, 0x96, 0x01, 0x1C, 0x2F }, 7));

    req(&u, (const uint8_t[]){ 0x19, 0x02, 0x80 }, 3, 0, 0);       /* 지원하지 않는 비트만 */
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x02, 0x7F }, 3));
}

static void test_rdtc_format(void)                    /* REQ-DIAG-015, 016: 길이와 서브 기능 */
{
    uds_t u; uds_init(&u); dtc_init();

    req(&u, (const uint8_t[]){ 0x19, 0x01 }, 2, 0, 0);
    CHECK(nrc_is(0x19, UDS_NRC_IMLOIF));
    req(&u, (const uint8_t[]){ 0x19, 0x02, 0x09, 0x00 }, 4, 0, 0);
    CHECK(nrc_is(0x19, UDS_NRC_IMLOIF));
    req(&u, (const uint8_t[]){ 0x19, 0x0A }, 2, 0, 0);             /* 미지원 서브 기능이 길이보다 먼저 */
    CHECK(nrc_is(0x19, UDS_NRC_SFNS));
}

static void test_rdtc_fdc(void)                       /* REQ-DIAG-025 (Day 13, 19 14) */
{
    uds_t u; uds_init(&u); dtc_init();

    req(&u, (const uint8_t[]){ 0x19, 0x14 }, 2, 0, 0);             /* prefailed 없음: 헤더만 */
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x14 }, 2));

    dtc_report(DTC_POS_RANGE, 1); dtc_report(DTC_POS_RANGE, 1);    /* 카운터 2 → FDC 2×127/5 = 50 */
    dtc_report(DTC_BCM_LOST, 1);                                   /* 카운터 1 → FDC 25 */
    req(&u, (const uint8_t[]){ 0x19, 0x14 }, 2, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x14, 0x96, 0x01, 0x1C, 0x32,
                                    0xC1, 0x40, 0x87, 0x19 }, 10)); /* 표 순서 */

    for (int i = 0; i < 3; i++) dtc_report(DTC_POS_RANGE, 1);      /* 확정: FDC 127은 제외 */
    req(&u, (const uint8_t[]){ 0x19, 0x14 }, 2, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x14, 0xC1, 0x40, 0x87, 0x19 }, 6));

    dtc_report(DTC_POS_RANGE, 0);                                  /* 확정 뒤 통과 1회: 카운터 4 → 101 */
    req(&u, (const uint8_t[]){ 0x19, 0x14 }, 2, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x14, 0x96, 0x01, 0x1C, 0x65,
                                    0xC1, 0x40, 0x87, 0x19 }, 10)); /* confirmed여도 prefailed면 보고 */

    dtc_report(DTC_BCM_LOST, 0); dtc_report(DTC_BCM_LOST, 0);      /* 카운터 −1 → 음수는 제외 */
    dtc_report_final(DTC_WDG_RESET, 0);                            /* −128 제외 */
    req(&u, (const uint8_t[]){ 0x19, 0x14 }, 2, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x14, 0x96, 0x01, 0x1C, 0x65 }, 6));

    req(&u, (const uint8_t[]){ 0x14, 0xFF, 0xFF, 0xFF }, 4, 0, 0); /* 삭제하면 FDC 0 */
    req(&u, (const uint8_t[]){ 0x19, 0x14 }, 2, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x14 }, 2));

    req(&u, (const uint8_t[]){ 0x19, 0x14, 0xFF }, 3, 0, 0);       /* 추가 바이트 */
    CHECK(nrc_is(0x19, UDS_NRC_IMLOIF));
    req(&u, (const uint8_t[]){ 0x19, 0x94 }, 2, 0, 0);             /* 긍정 응답 억제 비트 */
    CHECK(g_sent == 0);
}

static void test_clear_dtc(void)                      /* REQ-DIAG-017 */
{
    uds_t u; uds_init(&u); dtc_init();

    make_pos_fault();
    req(&u, (const uint8_t[]){ 0x14, 0xFF, 0xFF, 0xFF }, 4, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x54 }, 1));
    CHECK(dtc_get(DTC_POS_RANGE)->status == DTC_ST_INIT);

    req(&u, (const uint8_t[]){ 0x19, 0x02, 0x09 }, 3, 0, 0);       /* 지운 뒤 조회 */
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x02, 0x7F }, 3));
}

static void test_clear_dtc_errors(void)               /* REQ-DIAG-017, REQ-DIAG-007 */
{
    uds_t u; uds_init(&u); dtc_init();

    make_pos_fault();
    req(&u, (const uint8_t[]){ 0x14, 0xFF, 0xFF }, 3, 0, 0);
    CHECK(nrc_is(0x14, UDS_NRC_IMLOIF));
    req(&u, (const uint8_t[]){ 0x14, 0x96, 0x01, 0x1C }, 4, 0, 0); /* DTC 하나 지우기: 미지원 */
    CHECK(nrc_is(0x14, UDS_NRC_ROOR));
    CHECK(dtc_get(DTC_POS_RANGE)->status & DTC_ST_TF);            /* 실패한 요청은 지우지 않음 */

    req(&u, (const uint8_t[]){ 0x14, 0x96, 0x01, 0x1C }, 4, 1, 0); /* 기능 주소: 0x31 억제 */
    CHECK(g_sent == 0);
    req(&u, (const uint8_t[]){ 0x14, 0xFF, 0xFF, 0xFF }, 4, 1, 0); /* 기능 주소 삭제는 응답 */
    CHECK(rsp_is((const uint8_t[]){ 0x54 }, 1));
}

/* ---- 0x11 ECUReset (REQ-DIAG-018) ---- */
static void test_ecu_reset(void)
{
    uds_t u; uds_init(&u);
    const uint8_t exp[2] = { 0x51, 0x01 };

    CHECK(u.reset_req == 0);
    req(&u, (const uint8_t[]){ 0x11, 0x01 }, 2, 0, 0);
    CHECK(rsp_is(exp, 2));
    CHECK(u.reset_req == UDS_RESET_HARD);          /* 수락만 표시, 리셋은 diag가 */

    /* 리셋 대기 중: 어떤 요청에도 응답하지 않고 상태도 바꾸지 않음 (SWS_Dcm_00834) */
    req(&u, (const uint8_t[]){ 0x3E, 0x00 }, 2, 0, 10);
    CHECK(g_sent == 0);
    req(&u, (const uint8_t[]){ 0x10, 0x03 }, 2, 0, 20);
    CHECK(g_sent == 0);
    CHECK(u.session == UDS_SESSION_DEFAULT);
}

static void test_ecu_reset_suppressed(void)
{
    /* 11 81: 긍정 응답만 억제, 리셋 수락은 그대로 */
    uds_t u; uds_init(&u);
    req(&u, (const uint8_t[]){ 0x11, 0x81 }, 2, 0, 0);
    CHECK(g_sent == 0);
    CHECK(u.reset_req == UDS_RESET_HARD);
}

static void test_ecu_reset_errors(void)
{
    uds_t u; uds_init(&u);

    req(&u, (const uint8_t[]){ 0x11, 0x03 }, 2, 0, 0);
    CHECK(nrc_is(0x11, UDS_NRC_SFNS));             /* softReset 미지원 */
    req(&u, (const uint8_t[]){ 0x11, 0x02 }, 2, 0, 0);
    CHECK(nrc_is(0x11, UDS_NRC_SFNS));             /* keyOffOnReset 미지원 */
    req(&u, (const uint8_t[]){ 0x11 }, 1, 0, 0);
    CHECK(nrc_is(0x11, UDS_NRC_IMLOIF));           /* 서브 기능 없음 */
    req(&u, (const uint8_t[]){ 0x11, 0x01, 0x00 }, 3, 0, 0);
    CHECK(nrc_is(0x11, UDS_NRC_IMLOIF));           /* 길이 초과 */
    CHECK(u.reset_req == 0);                       /* 부정 응답이면 리셋하지 않음 */

    req(&u, (const uint8_t[]){ 0x11, 0x03 }, 2, 1, 0);
    CHECK(g_sent == 0);                            /* 기능 주소: 0x12 억제 */
    CHECK(u.reset_req == 0);
}

static void test_ecu_reset_functional(void)
{
    /* 0x7DF로 온 11 01도 수락하고 응답 (응답 억제 대상 NRC가 아님) */
    uds_t u; uds_init(&u);
    const uint8_t exp[2] = { 0x51, 0x01 };
    req(&u, (const uint8_t[]){ 0x11, 0x01 }, 2, 1, 0);
    CHECK(rsp_is(exp, 2));
    CHECK(u.reset_req == UDS_RESET_HARD);
}

static void test_rdbi_selftest(void)                   /* REQ-DIAG-021 */
{
    uds_t u; uds_init(&u);
    did_set_selftest(1u, 0x00001234u, 0xA1B2C3D4u, 46432u, 0x00000321u);

    req(&u, (const uint8_t[]){ 0x22, 0x01, 0x03 }, 3, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_ROOR));

    req(&u, (const uint8_t[]){ 0x10, 0x03 }, 2, 0, 0);
    req(&u, (const uint8_t[]){ 0x22, 0x01, 0x03 }, 3, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x62, 0x01, 0x03, 0x01,
                                    0x00, 0x00, 0x12, 0x34,  0xA1, 0xB2, 0xC3, 0xD4,
                                    0x00, 0x00, 0xB5, 0x60,  0x00, 0x00, 0x03, 0x21 }, 20));
}

/* ---- 0x27 SecurityAccess, 0x31 RoutineControl (Day 11, REQ-DIAG-022·023) ---- */
static uint32_t rng_fixed(void) { return 0x11223344u; }
static int g_zero_ret, g_zero_calls;
static int zero_stub(void) { g_zero_calls++; return g_zero_ret; }

#define T_SEC 20000u   /* 부팅 지연(10 s)이 끝난 시각 */
static const uint8_t k_ext[]   = { 0x10, 0x03 };
static const uint8_t k_seed[]  = { 0x27, 0x01 };
static const uint8_t k_zero[]  = { 0x31, 0x01, 0x02, 0x01 };

static void sec_setup(uds_t *u)
{
    uds_init(u);
    uds_set_hooks(u, rng_fixed, zero_stub);
    g_zero_ret = 0; g_zero_calls = 0;
}

/* 확장 세션 → Seed → 올바른 Key. 마지막 응답이 67 02이면 1 */
static int sec_unlock(uds_t *u, uint32_t now)
{
    uint8_t key[6] = { 0x27, 0x02 };
    uint32_t k;
    req(u, k_ext, 2, 0, now);
    req(u, k_seed, 2, 0, now);
    if (!(g_sent && g_rsp[0] == 0x67u)) return 0;
    k = sec_compute_key(((uint32_t)g_rsp[2] << 24) | ((uint32_t)g_rsp[3] << 16) |
                        ((uint32_t)g_rsp[4] << 8) | g_rsp[5]);
    key[2] = (uint8_t)(k >> 24); key[3] = (uint8_t)(k >> 16); key[4] = (uint8_t)(k >> 8); key[5] = (uint8_t)k;
    req(u, key, 6, 0, now);
    return rsp_is((const uint8_t[]){ 0x67, 0x02 }, 2);
}

static void test_sa_session(void)
{
    uds_t u; sec_setup(&u);
    req(&u, k_seed, 2, 0, T_SEC);                                  /* 기본 세션 */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x7F }, 3));
}

static void test_sa_boot_delay(void)                               /* H2 */
{
    uds_t u; sec_setup(&u);
    req(&u, k_ext, 2, 0, 3000u);
    req(&u, k_seed, 2, 0, 3000u);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x37 }, 3));
}

static void test_sa_unlock_and_routine(void)
{
    uds_t u; sec_setup(&u);
    CHECK(sec_unlock(&u, T_SEC));
    req(&u, k_seed, 2, 0, T_SEC);                                  /* 해제 상태 Seed 0 */
    CHECK(rsp_is((const uint8_t[]){ 0x67, 0x01, 0, 0, 0, 0 }, 6));
    req(&u, k_zero, 4, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x71, 0x01, 0x02, 0x01 }, 4));
    CHECK(g_zero_calls == 1);
}

static void test_sa_length(void)
{
    uds_t u; sec_setup(&u);
    req(&u, k_ext, 2, 0, T_SEC);
    req(&u, (const uint8_t[]){ 0x27, 0x01, 0x00 }, 3, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x13 }, 3));
    req(&u, (const uint8_t[]){ 0x27, 0x02, 1, 2, 3 }, 5, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x13 }, 3));
    req(&u, (const uint8_t[]){ 0x27, 0x03 }, 2, 0, T_SEC);           /* 레벨 2 없음 */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x12 }, 3));
}

static void test_sa_wrong_keys(void)                               /* H3, D-119 */
{
    uds_t u; sec_setup(&u);
    const uint8_t bad[] = { 0x27, 0x02, 0, 0, 0, 0 };
    req(&u, k_ext, 2, 0, T_SEC);
    req(&u, k_seed, 2, 0, T_SEC); req(&u, bad, 6, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x35 }, 3));
    req(&u, k_seed, 2, 0, T_SEC); req(&u, bad, 6, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x35 }, 3));
    req(&u, bad, 6, 0, T_SEC);                                     /* Seed 없이 */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x24 }, 3));
    req(&u, k_seed, 2, 0, T_SEC); req(&u, bad, 6, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x36 }, 3));
    req(&u, k_seed, 2, 0, T_SEC + 3000u);                          /* 지연 중 (S3 안에서) */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x37 }, 3));
}

static void test_routine_nrc(void)                                 /* H1, D-118, D-125 */
{
    uds_t u; sec_setup(&u);
    req(&u, k_zero, 4, 0, T_SEC);                                  /* 기본 세션 */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x7F }, 3));
    req(&u, k_ext, 2, 0, T_SEC);
    req(&u, k_zero, 4, 0, T_SEC);                                  /* 잠김 */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x33 }, 3));
    req(&u, (const uint8_t[]){ 0x31, 0x02, 0x02, 0x01 }, 4, 0, T_SEC);   /* 잠김이면 서브 기능보다 0x33 먼저 */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x33 }, 3));
    CHECK(sec_unlock(&u, T_SEC));
    req(&u, (const uint8_t[]){ 0x31, 0x02, 0x02, 0x01 }, 4, 0, T_SEC);   /* stopRoutine 미지원 */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x12 }, 3));
    req(&u, (const uint8_t[]){ 0x31, 0x01, 0x02, 0x02 }, 4, 0, T_SEC);   /* 없는 RID */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x31 }, 3));
    req(&u, (const uint8_t[]){ 0x31, 0x01, 0x02 }, 3, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x13 }, 3));
    g_zero_ret = 1;                                                /* 창문이 움직이는 중 */
    req(&u, k_zero, 4, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x22 }, 3));
}

static void test_relock(void)                                      /* D-122 */
{
    uds_t u; sec_setup(&u);
    CHECK(sec_unlock(&u, T_SEC));
    req(&u, k_ext, 2, 0, T_SEC);                                   /* 같은 세션 재진입 */
    req(&u, k_zero, 4, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x33 }, 3));
    CHECK(sec_unlock(&u, T_SEC));
    uds_poll(&u, T_SEC + UDS_S3_MS);                               /* S3 만료 */
    req(&u, k_ext, 2, 0, T_SEC + UDS_S3_MS);
    req(&u, k_zero, 4, 0, T_SEC + UDS_S3_MS);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x31, 0x33 }, 3));
}

static void test_no_hooks(void)
{
    uds_t u; uds_init(&u);
    req(&u, k_ext, 2, 0, T_SEC);
    req(&u, k_seed, 2, 0, T_SEC);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x27, 0x22 }, 3));      /* 난수원 연결 전 */
}

/* ---- 19 04 Freeze Frame (Day 11, REQ-DIAG-024) ---- */
static void snap_fill(uint8_t out[DTC_SNAP_LEN])
{
    static uint8_t n;
    n++;
    for (unsigned i = 0; i < DTC_SNAP_LEN; i++) out[i] = (uint8_t)(n * 16 + (int)i);
}

static void test_rdtc_snapshot(void)                               /* H6, H7 */
{
    uds_t u; uds_init(&u);
    const uint8_t q_all[]   = { 0x19, 0x04, 0xC1, 0x40, 0x87, 0xFF };
    const uint8_t q_first[] = { 0x19, 0x04, 0xC1, 0x40, 0x87, 0x01 };
    dtc_init();
    dtc_set_snapshot_fn(snap_fill);

    req(&u, q_all, 6, 0, 0);                                       /* 기록 없음: DTC + 상태만 */
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x04, 0xC1, 0x40, 0x87, 0x50 }, 6));

    for (int i = 0; i < 5; i++) dtc_report(DTC_BCM_LOST, 1);     /* 1회째 고장 */
    for (int i = 0; i < 10; i++) dtc_report(DTC_BCM_LOST, 0);    /* 복구 */
    for (int i = 0; i < 5; i++) dtc_report(DTC_BCM_LOST, 1);     /* 2회째 고장 */

    req(&u, q_all, 6, 0, 0);
    CHECK(g_sent && g_rsp_len == 36);                             /* 6 + 2 × (4 + 11) */
    CHECK(g_rsp[5] == 0x2F);
    CHECK(g_rsp[6] == 0x01 && g_rsp[7] == 0x01 && g_rsp[8] == 0x01 && g_rsp[9] == 0x20);
    CHECK(g_rsp[21] == 0x02 && g_rsp[24] == 0x20);                /* 두 번째 기록 헤더 */
    CHECK(g_rsp[10] != g_rsp[25]);                                /* 최초와 최근이 다른 순간 */

    req(&u, q_first, 6, 0, 0);
    CHECK(g_sent && g_rsp_len == 21 && g_rsp[6] == 0x01);

    req(&u, (const uint8_t[]){ 0x14, 0xFF, 0xFF, 0xFF }, 4, 0, 0);
    req(&u, q_first, 6, 0, 0);                                     /* 삭제 직후 */
    CHECK(rsp_is((const uint8_t[]){ 0x59, 0x04, 0xC1, 0x40, 0x87, 0x50 }, 6));
    dtc_set_snapshot_fn(NULL);
}

static void test_rdtc_snapshot_nrc(void)
{
    uds_t u; uds_init(&u);
    dtc_init();
    req(&u, (const uint8_t[]){ 0x19, 0x04, 0x12, 0x34, 0x56, 0x01 }, 6, 0, 0);   /* 없는 DTC */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x19, 0x31 }, 3));
    req(&u, (const uint8_t[]){ 0x19, 0x04, 0xC1, 0x40, 0x87, 0x03 }, 6, 0, 0);   /* 없는 기록 번호 */
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x19, 0x31 }, 3));
    req(&u, (const uint8_t[]){ 0x19, 0x04, 0xC1, 0x40, 0x87 }, 5, 0, 0);
    CHECK(rsp_is((const uint8_t[]){ 0x7F, 0x19, 0x13 }, 3));
}

int main(void)
{
    printf("test_dsc_extended\n");                         test_dsc_extended();
    printf("test_dsc_back_to_default\n");                  test_dsc_back_to_default();
    printf("test_dsc_suppressed_still_changes_session\n"); test_dsc_suppressed_still_changes_session();
    printf("test_tester_present\n");                       test_tester_present();
    printf("test_empty_request\n");                        test_empty_request();
    printf("test_s3_timeout\n");                           test_s3_timeout();
    printf("test_s3_restarted_by_tester_present\n");       test_s3_restarted_by_tester_present();
    printf("test_s3_not_counted_in_default\n");            test_s3_not_counted_in_default();
    printf("test_s3_wrap\n");                              test_s3_wrap();
    printf("test_single_errors\n");                        test_single_errors();
    printf("test_mixed_errors\n");                         test_mixed_errors();
    printf("test_functional_suppression\n");               test_functional_suppression();
    printf("test_s3_restarted_by_negative_request\n");     test_s3_restarted_by_negative_request();
    printf("test_rdbi_vin\n");                             test_rdbi_vin();
    printf("test_rdbi_sw_version\n");                      test_rdbi_sw_version();
    printf("test_rdbi_window_pos_session\n");              test_rdbi_window_pos_session();
    printf("test_rdbi_resources\n");                       test_rdbi_resources();
    printf("test_rdbi_length\n");                          test_rdbi_length();
    printf("test_rdbi_unknown_did\n");                     test_rdbi_unknown_did();
    printf("test_rdbi_multi\n");                           test_rdbi_multi();
    printf("test_rdbi_partial\n");                         test_rdbi_partial();
    printf("test_rdtc_count\n");                           test_rdtc_count();
    printf("test_rdtc_list\n");                            test_rdtc_list();
    printf("test_rdtc_format\n");                          test_rdtc_format();
    printf("test_rdtc_fdc\n");                             test_rdtc_fdc();
    printf("test_clear_dtc\n");                            test_clear_dtc();
    printf("test_clear_dtc_errors\n");                     test_clear_dtc_errors();
    printf("test_ecu_reset\n");                            test_ecu_reset();
    printf("test_ecu_reset_suppressed\n");                 test_ecu_reset_suppressed();
    printf("test_ecu_reset_errors\n");                     test_ecu_reset_errors();
    printf("test_ecu_reset_functional\n");                 test_ecu_reset_functional();
    printf("test_rdbi_selftest\n");                        test_rdbi_selftest();
    printf("test_sa_session\n");                           test_sa_session();
    printf("test_sa_boot_delay\n");                        test_sa_boot_delay();
    printf("test_sa_unlock_and_routine\n");                test_sa_unlock_and_routine();
    printf("test_sa_length\n");                            test_sa_length();
    printf("test_sa_wrong_keys\n");                        test_sa_wrong_keys();
    printf("test_routine_nrc\n");                          test_routine_nrc();
    printf("test_relock\n");                               test_relock();
    printf("test_no_hooks\n");                             test_no_hooks();
    printf("test_rdtc_snapshot\n");                        test_rdtc_snapshot();
    printf("test_rdtc_snapshot_nrc\n");                    test_rdtc_snapshot_nrc();

    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}