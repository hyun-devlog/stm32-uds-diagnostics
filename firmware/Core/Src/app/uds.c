#include "app/uds.h"
#include "app/did.h"
#include "app/dtc.h"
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
    uint8_t            sec;        /* 필요한 보안 레벨 (0: 없음, 1: 0x27 레벨 1 해제) */
} uds_service_t;

static uint8_t svc_session_control(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len);
static uint8_t svc_ecu_reset(uds_t *u, const uint8_t *req, uint16_t len,
                             uint8_t *rsp, uint16_t *rsp_len);                                
static uint8_t svc_tester_present(uds_t *u, const uint8_t *req, uint16_t len,
                                  uint8_t *rsp, uint16_t *rsp_len);
static uint8_t svc_read_data_by_id(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len);     
static uint8_t svc_clear_dtc(uds_t *u, const uint8_t *req, uint16_t len,
                             uint8_t *rsp, uint16_t *rsp_len);
static uint8_t svc_read_dtc_info(uds_t *u, const uint8_t *req, uint16_t len,
                                 uint8_t *rsp, uint16_t *rsp_len);  
static uint8_t svc_security_access(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len);
static uint8_t svc_routine_control(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len);                           

static const uds_subfn_t k_dsc_subfns[] = {
    { UDS_SESSION_DEFAULT,  SESS_ALL },
    { UDS_SESSION_EXTENDED, SESS_ALL },
};
static const uds_subfn_t k_er_subfns[] = {
    { UDS_RESET_HARD, SESS_ALL },    /* hardReset만 지원 */
};
static const uds_subfn_t k_tp_subfns[] = {
    { 0x00u, SESS_ALL },             /* zeroSubFunction */
};

static const uds_subfn_t k_sa_subfns[] = {
    { 0x01u, SESS_EXTENDED },        /* requestSeed 레벨 1 */
    { 0x02u, SESS_EXTENDED },        /* sendKey 레벨 1 */
};
static const uds_subfn_t k_rc_subfns[] = {
    { 0x01u, SESS_EXTENDED },        /* startRoutine만 지원 */
};

static const uds_subfn_t k_rdtc_subfns[] = {
    { 0x01u, SESS_ALL },             /* reportNumberOfDTCByStatusMask */
    { 0x02u, SESS_ALL },             /* reportDTCByStatusMask */
    { 0x04u, SESS_ALL },             /* reportDTCSnapshotRecordByDTCNumber (Day 11) */
    { 0x14u, SESS_ALL },             /* reportDTCFaultDetectionCounter (Day 13) */
};

/* 서비스 표 (SID 순서대로). 마지막 칸: 필요한 보안 레벨 (Day 11) */
static const uds_service_t k_services[] = {
    { 0x10u, SESS_ALL,      k_dsc_subfns,  2u, svc_session_control, 0u },  /* REQ-DIAG-002 */
    { 0x11u, SESS_ALL,      k_er_subfns,   1u, svc_ecu_reset,       0u },  /* REQ-DIAG-018 */
    { 0x14u, SESS_ALL,      NULL,          0u, svc_clear_dtc,       0u },  /* REQ-DIAG-017 */
    { 0x19u, SESS_ALL,      k_rdtc_subfns, 4u, svc_read_dtc_info,   0u },  /* REQ-DIAG-015, 016, 025 */
    { 0x22u, SESS_ALL,      NULL,          0u, svc_read_data_by_id, 0u },  /* REQ-DIAG-008 */
    { 0x27u, SESS_EXTENDED, k_sa_subfns,   2u, svc_security_access, 0u },  /* REQ-DIAG-022 (Day 11) */
    { 0x31u, SESS_EXTENDED, k_rc_subfns,   1u, svc_routine_control, 1u },  /* REQ-DIAG-023 (Day 11) */
    { 0x3Eu, SESS_ALL,      k_tp_subfns,   1u, svc_tester_present,  0u },  /* REQ-DIAG-004 */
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
    u->reset_req      = 0u;
    u->zero_pos       = NULL;
    u->now_ms         = 0u;
    sec_init(&u->sec, 0u, NULL);                   /* 부팅 직후 10 s 지연 (D-120) */
}

void uds_set_hooks(uds_t *u, sec_rng_fn rng, uds_routine_fn zero_pos)
{
    u->sec.rng  = rng;
    u->zero_pos = zero_pos;
}

int uds_handle(uds_t *u, const uint8_t *req, uint16_t len, uint8_t functional,
               uint32_t now_ms, uint8_t *rsp, uint16_t *rsp_len)
{
    const uds_service_t *svc;
    const uds_subfn_t   *sf;
    uint8_t suppress = 0u;
    uint8_t nrc;
    int     send;

    if (u->reset_req != 0u)
        return 0;                                  /* 리셋 대기 중: 새 요청은 처리하지 않음 (SWS_Dcm_00834) */

    if (len == 0u)
        return 0;                                  /* SID조차 없으면 응답할 대상이 없음 */

    u->now_ms = now_ms;                            /* 0x27 지연 판정용 (서비스 함수 인자를 늘리지 않음) */

    /* 1. SID 지원 → 0x11 */
    svc = find_service(req[0]);
    if (svc == NULL) { nrc = UDS_NRC_SNS; goto negative; }

    /* 2. SID가 현재 세션에서 허용 → 0x7F */
    if ((svc->sessions & sess_bit(u->session)) == 0u) { nrc = UDS_NRC_SNSIAS; goto negative; }

    /* 3. 보안 수준 → 0x33 (Day 11, D-118) */
    if (svc->sec != 0u && !sec_unlocked(&u->sec)) { nrc = UDS_NRC_SAD; goto negative; }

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
        sec_lock(&u->sec);                         /* S3 만료로 다시 잠금 (D-122) */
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
    sec_lock(&u->sec);                             /* 0x10을 받으면 다시 잠금 (D-122) */

    rsp[0] = 0x50u;
    rsp[1] = session;
    rsp[2] = (uint8_t)(p2 >> 8);
    rsp[3] = (uint8_t)(p2 & 0xFFu);
    rsp[4] = (uint8_t)(p2star >> 8);
    rsp[5] = (uint8_t)(p2star & 0xFFu);
    *rsp_len = 6u;
    return 0u;
}

/* 0x11 ECUReset: 11 01 → 51 01. 여기서는 리셋을 "수락"만 표시하고,
   실제 리셋은 응답이 버스로 나간 뒤 diag가 실행한다 (SWS_Dcm_00373, 00594) */
static uint8_t svc_ecu_reset(uds_t *u, const uint8_t *req, uint16_t len,
                             uint8_t *rsp, uint16_t *rsp_len)
{
    uint8_t type = (uint8_t)(req[1] & (uint8_t)~UDS_SPRMIB);

    if (len != 2u)
        return UDS_NRC_IMLOIF;

    u->reset_req = type;
    rsp[0] = 0x51u;
    rsp[1] = type;
    *rsp_len = 2u;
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

/* 0x14 ClearDiagnosticInformation: 14 FF FF FF → 54 (모든 DTC 그룹만 지원) */
static uint8_t svc_clear_dtc(uds_t *u, const uint8_t *req, uint16_t len,
                             uint8_t *rsp, uint16_t *rsp_len)
{
    uint32_t group;

    (void)u;
    if (len != 4u)
        return UDS_NRC_IMLOIF;

    group = ((uint32_t)req[1] << 16) | ((uint32_t)req[2] << 8) | req[3];
    if (group != 0xFFFFFFu)
        return UDS_NRC_ROOR;                          /* DTC 하나만 지우기는 지원 안 함 */

    dtc_clear_all();
    rsp[0] = 0x54u;
    *rsp_len = 1u;
    return 0u;
}

/* 19 04 <DTC 3B> <기록 번호> → 59 04 <DTC 3B> <상태> (<기록 번호> 01 <DID 2B> <데이터 11B>)...
   기록 번호: 01 최초, 02 최근, FF 전체. 저장된 기록이 없으면 DTC와 상태만 (Day 11, D-128) */
static uint8_t read_dtc_snapshot(const uint8_t *req, uint16_t len,
                                 uint8_t *rsp, uint16_t *rsp_len)
{
    static const uint8_t k_recs[] = { DTC_SNAP_REC_FIRST, DTC_SNAP_REC_LAST };
    uint32_t code;
    uint8_t  rec, idx;
    uint16_t pos;
    const dtc_entry_t *e = NULL;

    if (len != 6u)
        return UDS_NRC_IMLOIF;
    code = ((uint32_t)req[2] << 16) | ((uint32_t)req[3] << 8) | req[4];
    rec  = req[5];
    for (idx = 0u; idx < dtc_count(); idx++) {
        if (dtc_get(idx)->code == code) { e = dtc_get(idx); break; }
    }
    if (e == NULL)
        return UDS_NRC_ROOR;                          /* 없는 DTC */
    if (rec != DTC_SNAP_REC_FIRST && rec != DTC_SNAP_REC_LAST && rec != DTC_SNAP_REC_ALL)
        return UDS_NRC_ROOR;                          /* 지원하지 않는 기록 번호 */

    rsp[0] = 0x59u;
    rsp[1] = 0x04u;
    rsp[2] = req[2];
    rsp[3] = req[3];
    rsp[4] = req[4];
    rsp[5] = e->status;
    pos    = 6u;
    for (uint8_t i = 0u; i < sizeof k_recs; i++) {
        if (rec != DTC_SNAP_REC_ALL && rec != k_recs[i])
            continue;
        if (!dtc_snapshot((dtc_id_t)idx, k_recs[i], &rsp[pos + 4u]))
            continue;                                 /* 저장된 기록 없음: 건너뜀 */
        rsp[pos]      = k_recs[i];
        rsp[pos + 1u] = 1u;                           /* 식별자 수: DID 0x0120 하나 */
        rsp[pos + 2u] = (uint8_t)(DTC_SNAP_DID >> 8);
        rsp[pos + 3u] = (uint8_t)(DTC_SNAP_DID & 0xFFu);
        pos = (uint16_t)(pos + 4u + DTC_SNAP_LEN);
    }
    *rsp_len = pos;
    return 0u;
}

/* 19 14 → 59 14 (<DTC 3B> <FDC 1B>)...
   FDC가 1~0x7E(prefailed)인 DTC만 보낸다. 0x7F(failed), 0 이하는 제외 (ISO 14229-1 reportDTCFaultDetectionCounter) */
static uint8_t read_dtc_fdc(uint16_t len, uint8_t *rsp, uint16_t *rsp_len)
{
    uint16_t pos = 2u;

    if (len != 2u)
        return UDS_NRC_IMLOIF;
    rsp[0] = 0x59u;
    rsp[1] = 0x14u;
    for (uint8_t i = 0u; i < dtc_count(); i++) {
        const dtc_entry_t *e = dtc_get(i);
        int8_t             f = dtc_fdc((dtc_id_t)i);

        if (f <= 0 || f >= 127)
            continue;
        if ((uint32_t)pos + 4u > UDS_RSP_MAX)
            return UDS_NRC_RTL;
        rsp[pos++] = (uint8_t)(e->code >> 16);
        rsp[pos++] = (uint8_t)(e->code >> 8);
        rsp[pos++] = (uint8_t)(e->code & 0xFFu);
        rsp[pos++] = (uint8_t)f;
    }
    *rsp_len = pos;
    return 0u;
}

/* 0x19 ReadDTCInformation
   19 01 <mask> → 59 01 <가용 마스크> <형식 식별자> <개수 2B>
   19 02 <mask> → 59 02 <가용 마스크> (<DTC 3B> <상태>)... */
static uint8_t svc_read_dtc_info(uds_t *u, const uint8_t *req, uint16_t len,
                                 uint8_t *rsp, uint16_t *rsp_len)
{
    uint8_t  sf = (uint8_t)(req[1] & (uint8_t)~UDS_SPRMIB);
    uint8_t  mask;
    uint16_t n = 0u;
    uint16_t pos;

    (void)u;
    if (sf == 0x04u)
        return read_dtc_snapshot(req, len, rsp, rsp_len);
    if (sf == 0x14u)
        return read_dtc_fdc(len, rsp, rsp_len);
    if (len != 3u)
        return UDS_NRC_IMLOIF;
    mask = req[2];   /* 지원하지 않는 비트(bit 7)는 상태에 1이 될 일이 없어 저절로 무시됨 */

    rsp[0] = 0x59u;
    rsp[1] = sf;
    rsp[2] = DTC_AVAIL_MASK;
    pos    = 3u;

    for (uint8_t i = 0u; i < dtc_count(); i++) {
        const dtc_entry_t *e = dtc_get(i);
        if ((e->status & mask) == 0u)
            continue;
        n++;
        if (sf == 0x02u) {
            if ((uint32_t)pos + 4u > UDS_RSP_MAX)
                return UDS_NRC_RTL;
            rsp[pos++] = (uint8_t)(e->code >> 16);
            rsp[pos++] = (uint8_t)(e->code >> 8);
            rsp[pos++] = (uint8_t)(e->code & 0xFFu);
            rsp[pos++] = e->status;
        }
    }

    if (sf == 0x01u) {
        rsp[3] = DTC_FORMAT_ID;
        rsp[4] = (uint8_t)(n >> 8);
        rsp[5] = (uint8_t)(n & 0xFFu);
        pos    = 6u;
    }
    *rsp_len = pos;
    return 0u;
}

/* 0x27 SecurityAccess 레벨 1 (Day 11)
   27 01 → 67 01 <Seed 4B>,  27 02 <Key 4B> → 67 02
   판정 순서: 길이 0x13 → (security.c) 지연 0x37 → 순서 0x24 → 키 0x35/0x36 (D-124) */
static uint8_t svc_security_access(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len)
{
    uint8_t sf = (uint8_t)(req[1] & (uint8_t)~UDS_SPRMIB);
    uint8_t nrc;

    if (sf == 0x01u) {
        if (len != 2u)
            return UDS_NRC_IMLOIF;
        nrc = sec_request_seed(&u->sec, u->now_ms, &rsp[2]);
        if (nrc != 0u)
            return nrc;
        rsp[0] = 0x67u;
        rsp[1] = sf;
        *rsp_len = (uint16_t)(2u + SEC_SEED_LEN);
        return 0u;
    }

    /* sf == 0x02 (서브 기능 표에서 걸러짐) */
    if (len != (uint16_t)(2u + SEC_SEED_LEN))
        return UDS_NRC_IMLOIF;
    nrc = sec_send_key(&u->sec, u->now_ms, &req[2]);
    if (nrc != 0u)
        return nrc;
    rsp[0] = 0x67u;
    rsp[1] = sf;
    *rsp_len = 2u;
    return 0u;
}

/* 0x31 RoutineControl startRoutine (Day 11)
   31 01 02 01 → 71 01 02 01. 세션(0x7F)·보안(0x33)은 uds_handle이 먼저 판정 */
static uint8_t svc_routine_control(uds_t *u, const uint8_t *req, uint16_t len,
                                   uint8_t *rsp, uint16_t *rsp_len)
{
    uint16_t rid;

    if (len != 4u)
        return UDS_NRC_IMLOIF;
    rid = (uint16_t)(((uint16_t)req[2] << 8) | req[3]);
    if (rid != UDS_RID_ZERO_POS)
        return UDS_NRC_ROOR;
    if (u->zero_pos == NULL || u->zero_pos() != 0)
        return UDS_NRC_CNC;                        /* 창문이 정지 상태가 아님 (D-125) */

    rsp[0] = 0x71u;
    rsp[1] = 0x01u;
    rsp[2] = req[2];
    rsp[3] = req[3];
    *rsp_len = 4u;
    return 0u;
}