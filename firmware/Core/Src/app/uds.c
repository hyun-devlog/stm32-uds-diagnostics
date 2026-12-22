#include "app/uds.h"
#include "app/did.h"
#include <stddef.h>

/* ---------- 세션을 비트로: 서비스 표에서 "허용 세션"을 한 바이트로 적기 위해 ---------- */
#define SESS_DEFAULT   (1u << 0)
#define SESS_EXTENDED  (1u << 1)
#define SESS_ALL       (SESS_DEFAULT | SESS_EXTENDED)

static uint8_t sess_bit(uint8_t session)
{
    switch (session) {
    case UDS_SESSION_DEFAULT:  return SESS_DEFAULT;
    case UDS_SESSION_EXTENDED: return SESS_EXTENDED;
    default:                   return 0u;
    }
}

/* ---------- 서비스 표 ---------- */
/* 서비스 처리 함수: 0이면 긍정 응답을 rsp에 채움, 0이 아니면 그 값이 NRC */
typedef uint8_t (*uds_svc_fn)(uds_t *u, const uint8_t *req, uint16_t len,
                              uint8_t *rsp, uint16_t *rsp_len);

typedef struct {
    uint8_t id;         /* 서브 기능 값 (억제 비트 제외) */
    uint8_t sessions;   /* 이 서브 기능을 허용하는 세션 (SESS_*) */
} uds_subfn_t;

typedef struct {
    uint8_t            sid;
    uint8_t            sessions;   /* 이 서비스를 허용하는 세션 (SESS_*) */
    const uds_subfn_t *subfns;     /* 서브 기능이 없는 서비스는 NULL */
    uint8_t            n_subfn;
    uds_svc_fn         fn;
} uds_service_t;

static uint8_t svc_session_control(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len);
static uint8_t svc_tester_present(uds_t *u, const uint8_t *req, uint16_t len,
                                  uint8_t *rsp, uint16_t *rsp_len);
static uint8_t svc_read_data_by_id(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len);                                  

static const uds_subfn_t k_dsc_subfns[] = {
    { UDS_SESSION_DEFAULT,  SESS_ALL },
    { UDS_SESSION_EXTENDED, SESS_ALL },
};
static const uds_subfn_t k_tp_subfns[] = {
    { 0x00u, SESS_ALL },             /* zeroSubFunction */
};

/* 서비스 표 (SID 순서대로) */
static const uds_service_t k_services[] = {
    { 0x10u, SESS_ALL, k_dsc_subfns, 2u, svc_session_control },  /* REQ-DIAG-002 */
    { 0x22u, SESS_ALL, NULL,         0u, svc_read_data_by_id },  /* REQ-DIAG-008 */
    { 0x3Eu, SESS_ALL, k_tp_subfns,  1u, svc_tester_present  },  /* REQ-DIAG-004 */
};
#define N_SERVICES (sizeof k_services / sizeof k_services[0])

static const uds_service_t *find_service(uint8_t sid)
{
    for (size_t i = 0; i < N_SERVICES; i++)
        if (k_services[i].sid == sid)
            return &k_services[i];
    return NULL;
}

static const uds_subfn_t *find_subfn(const uds_service_t *svc, uint8_t id)
{
    for (uint8_t i = 0; i < svc->n_subfn; i++)
        if (svc->subfns[i].id == id)
            return &svc->subfns[i];
    return NULL;
}

/* 기능 주소 요청에서 보내지 않는 NRC (AUTOSAR SWS_Dcm_00001) */
static int nrc_suppressed_on_functional(uint8_t nrc)
{
    /* nrc_suppressed_on_functional: 숫자 0x31u를 이름으로 */
    return nrc == UDS_NRC_SNS || nrc == UDS_NRC_SFNS || nrc == UDS_NRC_ROOR ||
           nrc == UDS_NRC_SFNSIAS || nrc == UDS_NRC_SNSIAS;
}

/* 마감 시각이 지났는지. uint32 넘침에도 맞도록 뺄셈으로 비교 (isotp.c와 같은 방식) */
static int time_reached(uint32_t now_ms, uint32_t deadline)
{
    return (int32_t)(now_ms - deadline) >= 0;
}

/* ---------- 공개 함수 ---------- */
void uds_init(uds_t *u)
{
    u->session        = UDS_SESSION_DEFAULT;
    u->s3_deadline    = 0u;
    u->cnt_s3_timeout = 0u;
}

int uds_handle(uds_t *u, const uint8_t *req, uint16_t len, uint8_t functional,
               uint32_t now_ms, uint8_t *rsp, uint16_t *rsp_len)
{
    const uds_service_t *svc;
    const uds_subfn_t   *sf;
    uint8_t suppress = 0u;
    uint8_t nrc;
    int     send;

    if (len == 0u)
        return 0;                                  /* SID조차 없으면 응답할 대상이 없음 */

    /* 1. SID 지원 → 0x11 */
    svc = find_service(req[0]);
    if (svc == NULL) { nrc = UDS_NRC_SNS; goto negative; }

    /* 2. SID가 현재 세션에서 허용 → 0x7F */
    if ((svc->sessions & sess_bit(u->session)) == 0u) { nrc = UDS_NRC_SNSIAS; goto negative; }

    /* (3. 보안 수준 → 0x33: 범위 밖) */

    if (svc->subfns != NULL) {
        /* 4. 최소 길이: SID + 서브 기능 → 0x13 */
        if (len < 2u) { nrc = UDS_NRC_IMLOIF; goto negative; }

        suppress = req[1] & UDS_SPRMIB;
        /* 5. 서브 기능 지원 → 0x12 */
        sf = find_subfn(svc, (uint8_t)(req[1] & (uint8_t)~UDS_SPRMIB));
        if (sf == NULL) { nrc = UDS_NRC_SFNS; goto negative; }

        /* 6. 서브 기능이 현재 세션에서 허용 → 0x7E */
        if ((sf->sessions & sess_bit(u->session)) == 0u) { nrc = UDS_NRC_SFNSIAS; goto negative; }
    }

    /* 7·8. 서비스별 전체 길이(0x13)와 조건(0x22)은 처리 함수가 판단 */
    nrc = svc->fn(u, req, len, rsp, rsp_len);
    if (nrc != 0u) goto negative;

    send = suppress ? 0 : 1;                       /* 긍정 응답만 억제 */
    goto done;

negative:
    if (functional && nrc_suppressed_on_functional(nrc)) {
        send = 0;
    } else {
        rsp[0] = UDS_NEG_RSP_SID;
        rsp[1] = req[0];
        rsp[2] = nrc;
        *rsp_len = 3u;
        send = 1;
    }

done:
    /* 요청을 받을 때마다 S3를 다시 시작 (세션이 바뀐 뒤의 값 기준) */
    u->s3_deadline = now_ms + UDS_S3_MS;
    return send;
}

void uds_poll(uds_t *u, uint32_t now_ms)
{
    /* S3는 기본 세션이 아닐 때만 의미가 있다 */
    if (u->session != UDS_SESSION_DEFAULT && time_reached(now_ms, u->s3_deadline)) {
        u->session = UDS_SESSION_DEFAULT;
        u->cnt_s3_timeout++;
    }
}

/* ---------- 서비스 처리 함수 ---------- */

/* 0x10 DiagnosticSessionControl: 10 <session> → 50 <session> <P2 2B> <P2* 2B, 10 ms 단위> */
static uint8_t svc_session_control(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len)
{
    uint8_t  session = (uint8_t)(req[1] & (uint8_t)~UDS_SPRMIB);
    uint16_t p2      = (uint16_t)UDS_P2_MS;
    uint16_t p2star  = (uint16_t)(UDS_P2STAR_MS / 10u);

    if (len != 2u)
        return UDS_NRC_IMLOIF;

    u->session = session;                          /* 같은 세션으로 다시 들어와도 허용 */

    rsp[0] = 0x50u;
    rsp[1] = session;
    rsp[2] = (uint8_t)(p2 >> 8);
    rsp[3] = (uint8_t)(p2 & 0xFFu);
    rsp[4] = (uint8_t)(p2star >> 8);
    rsp[5] = (uint8_t)(p2star & 0xFFu);
    *rsp_len = 6u;
    return 0u;
}

/* 0x3E TesterPresent: 3E 00 → 7E 00. 하는 일은 S3 재시작뿐 (uds_handle이 처리) */
static uint8_t svc_tester_present(uds_t *u, const uint8_t *req, uint16_t len,
                                  uint8_t *rsp, uint16_t *rsp_len)
{
    (void)u; (void)req;
    if (len != 2u)
        return UDS_NRC_IMLOIF;
    rsp[0] = 0x7Eu;
    rsp[1] = 0x00u;
    *rsp_len = 2u;
    return 0u;
}

/* 0x22 ReadDataByIdentifier: 22 <DID 2B>... → 62 (<DID 2B> <데이터>)... */
static uint8_t svc_read_data_by_id(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len)
{
    uint16_t n_did;
    uint16_t pos  = 1u;      /* rsp[0]은 0x62 */
    uint8_t  n_ok = 0u;      /* 응답에 실은 DID 개수 */

    /* 1. 길이: 1 + 2n (n >= 1) → 0x13 */
    if (len < 3u || ((len - 1u) % 2u) != 0u)
        return UDS_NRC_IMLOIF;

    /* 2. DID 개수 상한 → 0x13 (SWS_Dcm_01335) */
    n_did = (uint16_t)((len - 1u) / 2u);
    if (n_did > UDS_RDBI_MAX_DID)
        return UDS_NRC_IMLOIF;

    rsp[0] = 0x62u;
    for (uint16_t i = 0u; i < n_did; i++) {
        uint16_t id = (uint16_t)(((uint16_t)req[1u + 2u * i] << 8) | req[2u + 2u * i]);
        const did_entry_t *d = did_find(id);

        /* 3. 없는 DID, 현재 세션에서 읽을 수 없는 DID는 건너뜀 (설계 가정) */
        if (d == NULL || !did_allowed(d, u->session))
            continue;

        /* 4. 응답이 버퍼를 넘으면 → 0x14 (데이터를 쓰기 전에 판단) */
        if ((uint32_t)pos + 2u + d->len > UDS_RSP_MAX)
            return UDS_NRC_RTL;

        rsp[pos++] = (uint8_t)(id >> 8);
        rsp[pos++] = (uint8_t)(id & 0xFFu);
        d->read(&rsp[pos]);
        pos = (uint16_t)(pos + d->len);
        n_ok++;
    }

    /* 5. 하나도 읽지 못함 → 0x31 (SWS_Dcm_00438, SWS_Dcm_00434) */
    if (n_ok == 0u)
        return UDS_NRC_ROOR;

    *rsp_len = pos;
    return 0u;
}