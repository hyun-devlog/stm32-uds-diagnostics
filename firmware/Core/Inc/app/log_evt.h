/* log_evt.h - logTask로 보내는 사건 (D-75) */
#ifndef APP_LOG_EVT_H
#define APP_LOG_EVT_H

#include <stdint.h>

typedef enum
{
  LOG_EVT_REG = 1, /* DTC 새 등록: id=DTC 번호, v1=등록 시간(ms), v2=등록 횟수 */
  LOG_EVT_CYCLE,   /* 운전 사이클 전환: v1=전환 전 상태, v2=전환 후 상태 (DTC_POS_RANGE) */
  LOG_EVT_FDC      /* FDC 변화: v1 = fdc0 | fdc1<<8 | fdc2<<16 (각 int8_t) */
} log_evt_type_t;

typedef struct
{
  uint32_t t; /* 사건이 일어난 HAL 틱 (출력 시각이 아님) */
  uint32_t v1;
  uint16_t v2;
  uint8_t type; /* log_evt_type_t */
  uint8_t id;
} log_evt_t;

_Static_assert(sizeof(log_evt_t) == 12u, "log_evt_t는 12바이트여야 함");

#endif