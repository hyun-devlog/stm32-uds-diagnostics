#ifndef APP_SECURITY_H
#define APP_SECURITY_H
/* security - UDS 0x27 SecurityAccess 레벨 1 (Day 11, D-119~124)
   HAL·RTOS를 쓰지 않는다: 시각과 난수 함수는 호출하는 쪽이 넘긴다 (PC 단위시험용)
   학습용 대칭 알고리즘이다. 양산 보안(0x29 인증서, HSM 키 보관)을 대신하지 않는다 */
#include <stdint.h>

#define SEC_SEED_LEN 4u     /* Seed·Key 길이 (바이트) */
#define SEC_MAX_ATTEMPTS 3u /* 틀린 키 3번째에 0x36 (D-119) */
#define SEC_DELAY_MS 10000u /* 초과 후 지연, 부팅 직후 지연 (D-119, D-120) */

/* 반환 NRC (0 = 성공). uds.h와 같은 값 */
#define SEC_NRC_CNC 0x22u   /* conditionsNotCorrect: 난수 함수 없음 또는 난수 실패 (D-133) */
#define SEC_NRC_RSE 0x24u   /* requestSequenceError: 유효한 Seed 없이 Key */
#define SEC_NRC_IK 0x35u    /* invalidKey */
#define SEC_NRC_ENOA 0x36u  /* exceededNumberOfAttempts */
#define SEC_NRC_RTDNE 0x37u /* requiredTimeDelayNotExpired */

/* 난수 함수: 32비트 난수, 실패하면 0 (D-133). 0을 받으면 Seed를 만들지 않는다 */
typedef uint32_t (*sec_rng_fn)(void);

typedef struct
{
  uint8_t unlocked;   /* 1: 레벨 1 해제 */
  uint8_t seed_valid; /* 1: Key를 기다리는 Seed가 있음 */
  uint8_t attempts;   /* 연속으로 틀린 횟수 */
  uint8_t delay_on;   /* 1: 지연 중 */
  uint32_t seed;
  uint32_t delay_until; /* delay_on일 때 끝나는 시각 */
  sec_rng_fn rng;       /* NULL이면 Seed를 만들지 않음 (0x22) */
  uint32_t cnt_unlock, cnt_fail, cnt_lockout;
} sec_t;

/* 부팅 시 한 번. 부팅 직후부터 SEC_DELAY_MS 지연 (D-120) */
void sec_init(sec_t* s, uint32_t now_ms, sec_rng_fn rng);

/* 다시 잠근다 (0x10, S3 만료). 시도 횟수와 지연은 유지 (D-122) */
void sec_lock(sec_t* s);

/* 27 01: 성공하면 0과 seed_out 4바이트(빅 엔디언). 해제 상태면 Seed 0.
   난수 함수가 없거나 0을 돌려주면 0x22 (D-126, D-133) */
uint8_t sec_request_seed(sec_t* s, uint32_t now_ms, uint8_t seed_out[SEC_SEED_LEN]);

/* 27 02: 성공하면 0 (해제) */
uint8_t sec_send_key(sec_t* s, uint32_t now_ms, const uint8_t key[SEC_SEED_LEN]);

int sec_unlocked(const sec_t* s);

/* 학습용 Key 계산 (D-123). 진단기(Pi)도 같은 식을 쓴다 */
uint32_t sec_compute_key(uint32_t seed);

#endif