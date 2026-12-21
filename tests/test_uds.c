/* UDS 디스패처 단위시험 (맥북 호스트)
   빌드: cc -std=c11 -Wall -Wextra -I firmware/Core/Inc tests/test_uds.c firmware/Core/Src/app/uds.c -o build_test/test_uds */
#include <stdio.h>
#include <string.h>
#include "app/uds.h"

static int g_checks, g_fails;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- 도우미 ---- */
static uint8_t  g_rsp[UDS_RSP_MAX];
static uint16_t g_rsp_len;
static int      g_sent;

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

    req(&u, (const uint8_t[]){ 0x22, 0xF1, 0x90 }, 3, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_SNS));              /* 미지원 SID */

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

    req(&u, (const uint8_t[]){ 0x22, 0xF1 }, 2, 0, 0);
    CHECK(nrc_is(0x22, UDS_NRC_SNS));              /* SID(1) > 길이 */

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

    req(&u, (const uint8_t[]){ 0x22, 0xF1 }, 2, 1, 0);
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

    printf("\n%d checks, %d failed\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}