/* selftest.h - 시작 시 자가 점검 (Day 8, D-88~D-90) */
#ifndef APP_SELFTEST_H
#define APP_SELFTEST_H

#include <stdint.h>

typedef struct
{
  uint8_t ram_pass;      /* 1: PASS, 0: FAIL */
  uint32_t ram_bad_addr; /* FAIL일 때 처음 틀린 주소 */
  uint32_t ram_exp;      /* 그 주소의 기대값 */
  uint32_t ram_got;      /* 읽은 값 */
  uint32_t ram_us;       /* RAM 시험 시간 (µs) */
  uint32_t flash_crc;    /* 이미지 CRC (CRC-32/MPEG-2, 32비트 단위) */
  uint32_t flash_len;    /* 계산한 바이트 수 */
  uint32_t flash_us;     /* CRC 계산 시간 (µs) */
} selftest_result_t;

/* 스케줄러 시작 전, FreeRTOS 힙을 쓰기 전에 한 번 호출 */
void selftest_run(selftest_result_t* r);

#endif