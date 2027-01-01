#include "boot_uds.h"
#include <string.h>

// 타이머 숫자가 한 바퀴 돌아도 올바르게 비교됨
static int reached(uint32_t now, uint32_t t) { return (int32_t)(now - t) >= 0; }

static int negative(uint8_t sid, uint8_t nrc, uint8_t *rsp, uint16_t *n)
{
    rsp[0] = 0x7Fu; rsp[1] = sid; rsp[2] = nrc;
    *n = 3u;
    return 1;
}

void boot_uds_init(boot_uds_t *u, uint32_t now, sec_rng_fn rng, int (*rng_failed)(void), const bu_svc_t *svc, uint8_t n_svc) {
    memset(u, 0, sizeof *u);
    u->session = 1u;
    u->rng_failed = rng_failed;
    u->svc = svc;
    u->n_svc = n_svc;
    sec_init(&u->sec, now, rng);
}

/* 0x10: 기본(01)과 프로그래밍(02)만 */
static uint8_t svc_session(boot_uds_t *u, const uint8_t *req, uint16_t len, uint8_t *rsp, uint16_t *n) {
    if (len != 2u)                       return 0x13u;
    if (req[1] != 1u && req[1] != 2u)    return 0x12u;
    u->session = req[1];
    sec_lock(&u->sec);
    rsp[0] = 0x50u; rsp[1] = req[1];
    rsp[2] = 0u;    rsp[3] = (uint8_t)BU_P2_MS;
    rsp[4] = (uint8_t)((BU_P2STAR_MS / 10u) >> 8);
    rsp[5] = (uint8_t)((BU_P2STAR_MS / 10u) & 0xFFu);
    *n = 6u;
    return 0u;
}

// 프로그래밍 세션(02)이 아니면 0x7F 돌려줌
// 27 01 (길이 2) : Seed 요청, 27 02 (길이 6, Key 4 바이트) : Key 전송
static uint8_t svc_security(boot_uds_t *u, const uint8_t *req, uint16_t len, uint32_t now,
                            uint8_t *rsp, uint16_t *n)
{
    uint8_t nrc;

    if (u->session != 2u) return 0x7Fu;
    if (len < 2u)         return 0x13u;
    if (req[1] == 1u) {
        if (len != 2u) return 0x13u;
        nrc = sec_request_seed(&u->sec, now, &rsp[2]);
        if (nrc == 0u && !sec_unlocked(&u->sec) && u->rng_failed != NULL && u->rng_failed()) {
            sec_lock(&u->sec);           /* 고장 난 난수로 만든 Seed는 버린다 */
            nrc = 0x22u;
        }
        *n = 6u;
    } else if (req[1] == 2u) {
        if (len != 6u) return 0x13u;
        nrc = sec_send_key(&u->sec, now, &req[2]);
        *n = 2u;
    } else {
        return 0x12u;
    }
    rsp[0] = 0x67u; rsp[1] = req[1];
    return nrc;
}

// 서비스 고르기
static uint8_t dispatch(boot_uds_t *u, const uint8_t *req, uint16_t len, uint32_t now,
                        uint8_t *rsp, uint16_t *n)
{
    switch (req[0]) {
    // 0x10, 0x27, 0x11, 0x3E는 부트로더가 직접 처리
    case 0x10u: return svc_session(u, req, len, rsp, n);
    case 0x27u: return svc_security(u, req, len, now, rsp, n);
    case 0x11u:
        if (len != 2u)    return 0x13u;
        if (req[1] != 1u) return 0x12u;
        u->reset_req = 1u;
        rsp[0] = 0x51u; rsp[1] = 1u; *n = 2u;
        return 0u;
    case 0x3Eu:
        if (len != 2u)    return 0x13u;
        if (req[1] != 0u) return 0x12u;
        rsp[0] = 0x7Eu; rsp[1] = 0u; *n = 2u;
        return 0u;
    default: break;
    }
    // 그 밖의 SID는 u->svc[] 표에서 찾음
    for (uint8_t i = 0u; i < u->n_svc; i++) {
        if (u->svc[i].sid != req[0]) continue;
        if (u->session != 2u)        return 0x7Fu;  // 세션이 02가 아니면 0x7F
        if (!sec_unlocked(&u->sec))  return 0x33u;  // 보안이 잠겨있으면 0x33
        return u->svc[i].fn(u, req, len, rsp, n);   // 둘다 통과하면 서비스 함수 부르기
    }
    return 0x11u;
}

// 요청 한 건을 받는 곳
int boot_uds_handle(boot_uds_t *u, const uint8_t *req, uint16_t len, uint32_t now,
                    uint8_t *rsp, uint16_t *n)
{
    uint8_t nrc;

    // u->pend != NULL : 앞 작업이 남아있는 경우
    // u->reset_req : 리셋 예약이 있는 경우
    if (len == 0u || u->pend != NULL || u->reset_req)
        return 0;                        /* 앞 작업을 하는 중이면 받지 않음 */

    /* 응답을 억제한 TesterPresent(3E 80): S3만 다시 센다 */
    if (len == 2u && req[0] == 0x3Eu && req[1] == 0x80u) {
        u->s3_deadline = now + BU_S3_MS; // S3 기한만 새로 잡음
        return 0;
    }
    // 그 밖의 요청은 dispatch에 맡김
    nrc = dispatch(u, req, len, now, rsp, n);
    u->s3_deadline = now + BU_S3_MS;     /* 작업 중이면 끝날 때 다시 정함, 결과와 상관없이 다시 기한 잡음 */
    // dispatch()가 BU_PENDING이나 BU_WAIT을 돌려주면
    if (nrc == BU_PENDING || nrc == BU_WAIT) {
        u->pend_sid  = req[0];              // 어떤 서비스 였는지 
        u->pend_next = now + BU_PEND_MS;    // 다음 0x78을 보낼 시각 저장
        nrc = BU_PENDING;                /* 접수했다는 첫 0x78 */
    }
    // negative()가 7F <SID> <NRC> 3 바이트 만들어줌, 이 경우 NRC는 0x78
    return (nrc == 0u) ? 1 : negative(req[0], nrc, rsp, n);
}

// 메인 루프에서 계속 부르는 함수
// 맡은 작업이 없을 때는 s3만 봄
// 기본 세션이 아니고 s3_deadline이 지났으면 세션을 01로 돌리고 보안을 잠금
int boot_uds_poll(boot_uds_t *u, uint32_t now, uint8_t *rsp, uint16_t *n)
{
    uint8_t nrc;

    if (u->pend == NULL) {
        if (u->session != 1u && reached(now, u->s3_deadline)) {
            u->session = 1u;
            sec_lock(&u->sec);
        }
        return 0;
    }

    // 작업이 있을 때는 u->pend()를 한 번씩 부른다.
    nrc = u->pend(rsp, n);               /* 작업 중에는 S3를 세지 않는다 */
    if (nrc == BU_WAIT) { // BU_WAIT이면 아직 하는 중이라는 뜻
        if (!reached(now, u->pend_next)) return 0;
        nrc = BU_PENDING; // 시작이 되면 BU_PENDING으로 변경해서 0x78을 다시 보냄 
    }
    if (nrc == BU_PENDING) {
        u->pend_next = now + BU_PEND_MS;
    } else {
        u->pend        = NULL;
        u->s3_deadline = now + BU_S3_MS; /* 최종 응답부터 다시 센다 */
    }
    return (nrc == 0u) ? 1 : negative(u->pend_sid, nrc, rsp, n);
}