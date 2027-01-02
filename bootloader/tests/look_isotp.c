/* firmware/의 isotp.c를 고치지 않고 지금 동작을 관찰한다 (합격·불합격 시험이 아님) */
#include <stdio.h>
#include "app/isotp.h"

static int g_fail, g_sent;
static int tx(uint32_t id, const uint8_t *d, uint8_t n, void *u)
{ (void)id; (void)d; (void)n; (void)u; if (g_fail) return -1; g_sent++; return 0; }

int main(void)
{
    isotp_t t; uint8_t out[256]; uint16_t n; int k = 0;
    const isotp_config_t c = { .tx_id = 0x7E8, .rx_id = 0x7E0, .can_tx = tx };
    const uint8_t a[8] = {2, 0x3E, 0}, b[8] = {3, 0x22, 0xF1, 0x95}, ff[8] = {0x10, 20, 1, 2, 3, 4, 5, 6};

    isotp_init(&t, &c);
    isotp_on_can_rx(&t, a, 8, 0);
    isotp_on_can_rx(&t, b, 8, 0);
    while (isotp_take(&t, out, sizeof out, &n)) k++;
    printf("SF 2개 수신 -> 꺼낸 요청 %d개, 오류 카운터 sn=%u ovf=%u\n", k, (unsigned)t.err_sn, (unsigned)t.err_overflow);

    isotp_init(&t, &c);
    g_fail = 1; isotp_on_can_rx(&t, ff, 8, 0); g_fail = 0;
    for (uint32_t ms = 1; ms <= 1000; ms++) isotp_poll(&t, ms);
    printf("FC 송신 실패 -> 다시 보낸 FC %d개, 1초 뒤 err_timeout_cr=%u\n", g_sent, (unsigned)t.err_timeout_cr);
    return 0;
}