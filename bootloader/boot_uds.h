#ifndef BOOT_UDS_H
#define BOOT_UDS_H
/* 부트로더 전용 UDS. HAL을 쓰지 않아 PC에서 시험할 수 있다 */
/* 작업이 오래 걸려서 중간에 끊겼다가 다시 불렀을 때 이어서 하려면 필요한 것을 담은 구조체 */
#include <stdint.h>
#include "app/security.h" /* firmware/의 파일을 읽기만 한다 */

#define BU_S3_MS 5000u
#define BU_P2_MS 50u
#define BU_P2STAR_MS 5000u
#define BU_PEND_MS 2000u /* 0x78을 다시 보내는 간격 */

/* 반환값 규칙
- 0 : 완료라서 rsp 채워서 보내기
- BU_PENDING(0x78) : 지금 바로 0x78을 보내라는 의미, 작업을 처음 시작할 때 사용
- BU_WAIT(0xFF) : 아직 진행 중이고, BU_PEND_MS가 지났을 때만 0x78을 보내라는 의미
- 그 밖의 값 : NRC
*/
#define BU_PENDING 0x78u /* 진행 중: 0x78을 지금 보냄 */
#define BU_WAIT 0xFFu    /* 진행 중: BU_PEND_MS가 지났을 때만 0x78 */

typedef struct boot_uds boot_uds_t;

/* 서비스와 이어서 하기 함수의 반환: 0 = 완료(rsp를 채움), BU_PENDING, BU_WAIT, 그 밖 = NRC */
typedef uint8_t (*bu_fn)(boot_uds_t* u, const uint8_t* req, uint16_t len, uint8_t* rsp, uint16_t* n);
typedef uint8_t (*bu_pend_fn)(uint8_t* rsp, uint16_t* n);

typedef struct
{
  uint8_t sid;
  bu_fn fn;
} bu_svc_t; /* 프로그래밍 세션 + 보안 해제가 필요한 서비스 */

struct boot_uds
{
  uint8_t session;      /* 1 기본, 2 프로그래밍 */
  uint8_t reset_req;    /* 1: 응답이 나간 뒤 리셋, 응답 보내기 전에 리셋하면 진단기가 응답을 못받음 */
  uint32_t s3_deadline; /* s3 타이머 : 이 시각이 지나면 기본 세션으로 돌아감, 남은 시간이 아니라 마감 시각(ms) */
  sec_t sec;            /* seed/key 상태 담아서 쓰기 */
  int (*rng_failed)(void);
  const bu_svc_t* svc;
  uint8_t n_svc;
  bu_pend_fn pend;    /* NULL이 아니면 작업 진행 중, 이어서 하는 함수 */
  uint8_t pend_sid;   /* 어떤 서비스의 작업인지 기억, 최종 응답이나 부정 응답 만들 때 필요 */
  uint32_t pend_next; /* 0x78을 보낼 시각, BU_PEND_MS 간격이라 P2*보다 넉넉하게 먼저 보냄 */
};

/* 구조체 초기화, s3_deadline = now + BU_S3_MS */
void boot_uds_init(boot_uds_t* u, uint32_t now, sec_rng_fn rng, int (*rng_failed)(void), const bu_svc_t* svc,
                   uint8_t n_svc);
/* 요청이 왔을 때. pend가 있으면 새 요청은 받지 않고 return 0, 1을 반환하면 rsp를 보내라는 의미 */
int boot_uds_handle(boot_uds_t* u, const uint8_t* req, uint16_t len, uint32_t now, uint8_t* rsp,
                    uint16_t* n); /* 1: rsp를 보낸다 */
/* 주기적으로 불림. 작업을 이어서 하고, 0x78이나 최종 응답을 만듦, 1을 반환하면 rsp를 보내라는 의미 */
int boot_uds_poll(boot_uds_t* u, uint32_t now, uint8_t* rsp, uint16_t* n); /* 1: rsp를 보낸다 */
#endif