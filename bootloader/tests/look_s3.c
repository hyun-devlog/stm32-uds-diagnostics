/* firmware/의 uds.c를 고치지 않고, 긴 처리 뒤에 세션이 어떻게 되는지 관찰 */
#include <stdio.h>
#include "app/uds.h"

int main(void) {
    // u : UDS 상태를 담는 구조체
    // rsp : 응답 바이트를 받을 버퍼 (response)
    // n : 응답 길이
    // ext : 0x10(세션 전환 서비스), 0x03(확장 세션) 요청 2 바이트
    uds_t u; uint8_t rsp[UDS_RSP_MAX]; uint16_t n = 0;
    const uint8_t ext[2] = {0x10, 0x03};

    // 처음 상태(기본 세션 01) 만들기
    uds_init(&u);
    // 확장 세션 요청 : u.session이 03이 된다
    uds_handle(&u, ext, 2, 0, 0, rsp, &n);          /* 0초: 확장 세션 요청 */
    printf("0.0초 요청 직후 세션 = %02X\n", u.session);
    // 지금 시각을 알려주며 타이머 검사
    // 6001 ms 넘기면 마지막 요청 이후 5초(s3)가 지났다고 보고 세션 01로 돌리기
    uds_poll(&u, 6001);                             /* 처리하느라 6초 뒤에야 다시 호출 */
    printf("6.0초 처리 직후 세션 = %02X\n", u.session); 
    return 0;
}