#ifndef APP_RINGBUF_H
#define APP_RINGBUF_H

#include <stdint.h>
#include "app/can_drv.h" /* can_frame_t */

#define RB_SIZE 64u /* 반드시 2의 거듭제곱 */

typedef struct
{
  can_frame_t buf[RB_SIZE];
  volatile uint32_t head;    /* ISR(생산자)만 증가 */
  volatile uint32_t tail;    /* 메인 루프(소비자)만 증가 */
  volatile uint32_t dropped; /* 가득 차서 버린 프레임 수 */
  volatile uint32_t hwm;     /* 최대 사용 칸 수 (high-water mark) */
} ringbuf_t;

int rb_push(ringbuf_t* rb, const can_frame_t* f); /* ISR에서 호출 */
int rb_pop(ringbuf_t* rb, can_frame_t* f);        /* 메인 루프에서 호출 */
uint32_t rb_count(const ringbuf_t* rb);

#endif