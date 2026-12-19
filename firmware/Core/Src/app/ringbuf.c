#include "app/ringbuf.h"
#include "stm32f4xx.h"     /* __DMB() */

uint32_t rb_count(const ringbuf_t *rb)
{
    return rb->head - rb->tail;            /* 감지 않은 인덱스의 차 = 들어 있는 개수 */
}

int rb_push(ringbuf_t *rb, const can_frame_t *f)
{
    uint32_t h = rb->head;
    if (h - rb->tail >= RB_SIZE) {         /* 가득 참: 새 프레임을 버리고 센다 */
        rb->dropped++;
        return 0;
    }
    rb->buf[h & (RB_SIZE - 1u)] = *f;      /* 위치는 비트 AND로 */
    __DMB();                               /* 데이터를 다 쓴 뒤에 head가 보이도록 */
    rb->head = h + 1u;

    uint32_t c = h + 1u - rb->tail;
    if (c > rb->hwm) rb->hwm = c;
    return 1;
}

int rb_pop(ringbuf_t *rb, can_frame_t *f)
{
    uint32_t t = rb->tail;
    if (t == rb->head) return 0;           /* 비어 있음 */
    __DMB();                               /* head를 확인한 뒤에 데이터를 읽도록 */
    *f = rb->buf[t & (RB_SIZE - 1u)];
    __DMB();                               /* 다 읽은 뒤에 칸을 돌려주도록 */
    rb->tail = t + 1u;
    return 1;
}