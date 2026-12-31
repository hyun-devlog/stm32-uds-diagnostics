#include "board.h"
#include <stdarg.h>
#include <stdio.h>
#include "main.h"
#include "can.h"
#include "usart.h"

// board.c는 clock 켜기 - UART, CAN 켜기 - 글자 찍기 순서

/* HAL이 실패했을 때 불리는 함수
- 인터럽트를 끄고, 무한 루프에서 멈춤
*/
void Error_Handler(void) { __disable_irq(); for (;;) { } }

/* firmware/의 main.c와 같은 168 MHz. 다른 점은 PLLQ = 7 (RNG 48 MHz) */
static void clock_init(void) { // clock 설정 
    RCC_OscInitTypeDef o = {0};
    RCC_ClkInitTypeDef c = {0};

    // 전원 제어 블록의 클럭을 켜기
    __HAL_RCC_PWR_CLK_ENABLE();
    // 168 MHz로 달릴 수 있는 전압 모드(Scale1)으로 맞추기 
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    o.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    /* 외부 크리스털(HSE) 켜기
    - 정확하고 안정적인 클럭이 필요
    - CAN 500 kbps, UART 보드레이트, PLL 입력
    */ 
    o.HSEState       = RCC_HSE_ON; 
    // PLL 설정
    o.PLL.PLLState   = RCC_PLL_ON;
    o.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    o.PLL.PLLM = 8; o.PLL.PLLN = 168; o.PLL.PLLP = RCC_PLLP_DIV2; o.PLL.PLLQ = 7;
    if (HAL_RCC_OscConfig(&o) != HAL_OK) Error_Handler();
    c.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    c.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    c.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    c.APB1CLKDivider = RCC_HCLK_DIV4;
    c.APB2CLKDivider = RCC_HCLK_DIV2;
    // HAL_RCC_ClockConfig : SYSCLK 소스를 PLL로 바꾸고, 버스 분주를 정하기
    // FLASH_LATENCY_5 : 168 MHz에서는 Flash 읽기에 대기 5 사이클이 필요
    if (HAL_RCC_ClockConfig(&c, FLASH_LATENCY_5) != HAL_OK) Error_Handler();
}

void board_init(void) {
    HAL_Init();                     // SysTick(1 ms), 인터럽트 우선순위 등 HAL 기본 준비
    clock_init();                   // 위의 클럭 설정
    __HAL_RCC_GPIOA_CLK_ENABLE();   // GPIOA 클럭 켜기
    __HAL_RCC_GPIOB_CLK_ENABLE();   // GPIOB 클럭 켜기
    /* firmware/의 생성 코드를 그대로 사용 */
    MX_USART1_UART_Init();          // firmware의 usart.c
    MX_CAN1_Init();                 // firmware의 can.c
}

/* board_print : printf 처럼 사용하는 함수 */
void board_print(const char *fmt, ...) {
    char s[96];     // 96 바이트 버퍼에 vsnprintf로 문자열 만들기
    va_list a;
    int n;

    va_start(a, fmt);
    n = vsnprintf(s, sizeof s, fmt, a);
    va_end(a);
    if (n > (int)sizeof s - 1) n = (int)sizeof s - 1;
    // UART1 로 전송 
    // 보내는 길이 n이 버퍼보다 길어지면 잘라서 보내고, 전송 시간은 100 ms
    // 글자를 다 보낼 때까지 기다리는 블로킹 방식
    if (n > 0) (void)HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)n, 100u);   
}

// 인터럽트 핸들러 
void SysTick_Handler(void) { HAL_IncTick(); }                   // 1 ms마다 불러서 HAL_GetTick() 값을 올림, HAL_Delay()와 타임아웃이 이걸로 동작
// CAN 수신 인터럽트를 HAL에 넘김
void CAN1_RX0_IRQHandler(void) { HAL_CAN_IRQHandler(&hcan1); }  
void CAN1_RX1_IRQHandler(void) { HAL_CAN_IRQHandler(&hcan1); } 