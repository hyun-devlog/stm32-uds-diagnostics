/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "can.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include "app/can_drv.h"
#include "app/ringbuf.h"
#include "app/diag.h"
#include "app/did.h"
#include "app/dtc.h"
#include "app/fault.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define APP_MODE_RX_TEST  0   /* Day 1 수신 시험: 0x7E0 프레임 순번 검사, 응답 없음 */
#define APP_MODE_DIAG     1   /* 진단 ECU: ISO-TP + UDS, 0x7E8로 응답 */
#define APP_MODE          APP_MODE_DIAG
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
#if APP_MODE == APP_MODE_RX_TEST
#define USE_RING 1      /* 1: 링 버퍼 사용, 0: 마지막 값 하나만 (비교용) */
#if USE_RING == 0       /* USE_RING 0에서만 사용 */
static uint32_t seen_isr;
#endif

#define WORK_US  1000u  /* 프레임 하나 처리 시간 흉내 */
#define RESET_STATS_ON_SEQ0 0 /* 1: 순번 0에서 drop·hwm도 초기화 (연속 송신용, Day 1 방식)
   0: 이 셋은 보드 리셋으로만 초기화 (메인 루프가 멈추는 시험용) */
static uint32_t isr_base;   /* 시험 시작 프레임의 ISR 순번 - 1 */
static uint32_t processed, lost, last_seq;
static int      have_seq;
#endif
#if APP_MODE == APP_MODE_DIAG
#define DIAG_HEARTBEAT 1   /* 0: 1초 상태 출력 끔 (응답 지연 대조 시험용, Day 7) */
static uint32_t s_uart_ore;   /* USART1 수신 오버런 횟수 */
#endif
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
#if APP_MODE == APP_MODE_RX_TEST
/* DWT 사이클 카운터로 µs 단위 바쁜 대기 (168 MHz → 1 µs = 168 사이클) */
static void busy_wait_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * (SystemCoreClock / 1000000u);
    while ((DWT->CYCCNT - start) < ticks) { }
}

/* 프레임 하나 처리: 순번 확인 + 처리 시간 흉내 */
static void handle_frame(const can_frame_t *f)
{
    uint32_t seq = f->data[0] | (f->data[1] << 8) | (f->data[2] << 16) | ((uint32_t)f->data[3] << 24);

    if (seq == 0) {                          /* 새 시험 시작 */
        processed = 0; lost = 0; have_seq = 0;
        isr_base = f->n - 1u;                /* 카운터를 지우지 않고 기준점만 잡음 */
#if RESET_STATS_ON_SEQ0
        g_fovr_isr = 0;
        can_drv_reset_stats(0);              /* drop, hwm */
#endif
    } else if (have_seq && seq != last_seq + 1u) {
        lost += seq - last_seq - 1u;         /* 순번 빈틈 = 놓친 개수 */
    }
    last_seq = seq;
    have_seq = 1;
    processed++;
    busy_wait_us(WORK_US);
}
#endif
#if APP_MODE == APP_MODE_DIAG
static void uart_print(const char *s, int n)
{
    HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)n, 100);
}

/* USART1 수신 폴링: 한 글자 명령 (fault.h) */
static void uart_poll_command(uint32_t now)
{
    uint32_t sr = huart1.Instance->SR;
    if (sr & (USART_SR_RXNE | USART_SR_ORE)) {
        uint8_t ch = (uint8_t)(huart1.Instance->DR & 0xFFu);   /* SR 다음 DR 읽기: RXNE, ORE 함께 지움 */
        if (sr & USART_SR_ORE)  s_uart_ore++;
        if (sr & USART_SR_RXNE) {
            uint8_t before = dtc_get(DTC_POS_RANGE)->status;
            fault_command((char)ch, now);
            if (ch == 'y') {                                     /* 실험 ③: 사이클 경계의 상태 */
                char s[64];
                int k = snprintf(s, sizeof s, "evt cycle t=%lu st=%02X->%02X\r\n",
                                 (unsigned long)now, before, dtc_get(DTC_POS_RANGE)->status);
                uart_print(s, k);
            }
        }
    }
}

/* DTC가 새로 등록되면 한 줄 출력 (실험 ①) */
static void print_new_regs(uint8_t mask, uint32_t now)
{
    char s[96];
    for (int i = 0; i < DTC_COUNT; i++) {
        if ((mask & (1u << i)) == 0u) continue;
        const fault_info_t *f = fault_info((dtc_id_t)i);
        int k = snprintf(s, sizeof s, "evt reg dtc=%06lX t=%lu lat=%lu regs=%lu\r\n",
                         (unsigned long)dtc_get((uint8_t)i)->code, (unsigned long)now,
                         (unsigned long)f->latency_ms, (unsigned long)f->regs);
        uart_print(s, k);
    }
}

/* FDC가 바뀔 때만 한 줄 출력 (실험 ④) */
static void print_fdc(uint32_t now)
{
    static int8_t last[DTC_COUNT];
    static int    printed;
    int changed = !printed;
    for (int i = 0; i < DTC_COUNT; i++)
        if (dtc_fdc((dtc_id_t)i) != last[i]) changed = 1;
    if (!changed) return;
    for (int i = 0; i < DTC_COUNT; i++) last[i] = dtc_fdc((dtc_id_t)i);
    printed = 1;
    char s[64];
    int k = snprintf(s, sizeof s, "fdc t=%lu %d %d %d\r\n", (unsigned long)now, last[0], last[1], last[2]);
    uart_print(s, k);
}

/* diag.c가 0x11 응답 송신을 마친 뒤(또는 시간 초과 때) 부른다 (D-65) */
void diag_reset_hook(uint8_t type, uint8_t tx_done, uint32_t waited_ms)
{
    char s[80];
    int k = snprintf(s, sizeof s, "evt reset type=%02X tx_done=%u waited=%lu t=%lu\r\n",
                     type, tx_done, (unsigned long)waited_ms, (unsigned long)HAL_GetTick());
    uart_print(s, k);
    while ((huart1.Instance->SR & USART_SR_TC) == 0u) { }   /* 마지막 글자까지 다 나간 뒤 */
    NVIC_SystemReset();
}
#endif
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_CAN1_Init();
  /* USER CODE BEGIN 2 */
  char boot[128];
#if APP_MODE == APP_MODE_DIAG
  int len = snprintf(boot, sizeof boot,
                     "\r\nboot fw=%s mode=diag deb=%d built=%s %s\r\n",
                     DID_SW_VERSION_STR, DTC_DEBOUNCE_THRESHOLD, __DATE__, __TIME__);
#else
  int len = snprintf(boot, sizeof boot,
                     "\r\nboot fw=%s mode=rx_test built=%s %s WORK_US=%lu RB_SIZE=%lu ISR_DELAY_US=%lu\r\n",
                     DID_SW_VERSION_STR, __DATE__, __TIME__,
                     (unsigned long)WORK_US, (unsigned long)RB_SIZE,
                     (unsigned long)ISR_DELAY_US);
#endif
  HAL_UART_Transmit(&huart1, (uint8_t *)boot, (uint16_t)len, 100);

    {
    uint32_t csr = RCC->CSR;                 /* 리셋 원인 플래그 */
    __HAL_RCC_CLEAR_RESET_FLAGS();           /* 지우지 않으면 다음 리셋 때 쌓여 보임 */
    char r[96];
    int k = snprintf(r, sizeof r, "rst csr=%08lX%s%s%s%s%s%s\r\n", (unsigned long)csr,
                     (csr & RCC_CSR_PORRSTF)  ? " POR"  : "",
                     (csr & RCC_CSR_BORRSTF)  ? " BOR"  : "",
                     (csr & RCC_CSR_PINRSTF)  ? " PIN"  : "",
                     (csr & RCC_CSR_SFTRSTF)  ? " SFT"  : "",
                     (csr & RCC_CSR_IWDGRSTF) ? " IWDG" : "",
                     (csr & RCC_CSR_WWDGRSTF) ? " WWDG" : "");
    HAL_UART_Transmit(&huart1, (uint8_t *)r, (uint16_t)k, 100);
  }

  HAL_StatusTypeDef st = can_drv_init(&hcan1);
#if APP_MODE == APP_MODE_DIAG
  diag_init();
  fault_init(HAL_GetTick());
#endif

  char msg[80];
  int n = snprintf(msg, sizeof msg, "can_drv_init=%d state=%d err=0x%08lX\r\n",
                   st, HAL_CAN_GetState(&hcan1),
                   (unsigned long)HAL_CAN_GetError(&hcan1));
  HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)n, 100);

  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;   /* 추적 기능 켜기 */
  DWT->CYCCNT = 0;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;             /* 사이클 카운터 시작 */
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
#if APP_MODE == APP_MODE_DIAG
    uint32_t now = HAL_GetTick();
    can_frame_t f;
    while (can_drv_pop(0, &f)) diag_on_frame(&f, now);   /* 0x7E0 물리 */
    while (can_drv_pop(1, &f)) diag_on_frame(&f, now);   /* 0x7DF 기능 */
    diag_poll(now);
    uart_poll_command(now);
    uint8_t new_regs;
    if (fault_poll(now, &new_regs)) {
        if (new_regs)        print_new_regs(new_regs, now);
        if (fault_fdc_log()) print_fdc(now);
    }

    static uint32_t last_hb;
    if (now - last_hb >= 1000u) {
        last_hb = now;
        const diag_stats_t *ds = diag_stats();
        char s[128];
        int k = snprintf(s, sizeof s,
            "diag phys=%lu func=%lu sent=%lu busy=%lu err=%lu fbad=%lu drop0=%lu drop1=%lu\r\n",
            (unsigned long)ds->req_phys, (unsigned long)ds->req_func,
            (unsigned long)ds->rsp_sent, (unsigned long)ds->rsp_busy,
            (unsigned long)ds->rsp_err,  (unsigned long)ds->func_bad,
            (unsigned long)can_drv_dropped(0), (unsigned long)can_drv_dropped(1));
    #if DIAG_HEARTBEAT
        HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)k, 100);
    #endif

        const dtc_entry_t *d0 = dtc_get(0), *d1 = dtc_get(1), *d2 = dtc_get(2);
        k = snprintf(s, sizeof s,
            "dtc st=%02X/%02X/%02X fdc=%d/%d/%d regs=%lu/%lu/%lu gapmax=%lu ore=%lu\r\n",
            d0->status, d1->status, d2->status,
            dtc_fdc(DTC_POS_RANGE), dtc_fdc(DTC_MOTOR_OVERCURRENT), dtc_fdc(DTC_BCM_LOST),
            (unsigned long)fault_info(DTC_POS_RANGE)->regs,
            (unsigned long)fault_info(DTC_MOTOR_OVERCURRENT)->regs,
            (unsigned long)fault_info(DTC_BCM_LOST)->regs,
            (unsigned long)fault_max_gap_ms(), (unsigned long)s_uart_ore);
    #if DIAG_HEARTBEAT
        HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)k, 100);
    #endif
        HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_10);
    }
#else
#if USE_RING
    can_frame_t f;
    while (can_drv_pop(0, &f)) {            /* 쌓인 프레임을 모두 꺼내 처리 */
        handle_frame(&f);
    }
#else
    uint32_t n = g_rx_count[0];
    if (n != seen_isr) {                    /* 마지막 값 하나만 처리 */
        seen_isr = n;       
        can_frame_t f = g_last_rx[0];
        handle_frame(&f);
    }
#endif

    static uint32_t last_hb;
    if (HAL_GetTick() - last_hb >= 1000) {
        last_hb = HAL_GetTick();
        char s[128];
        int k = snprintf(s, sizeof s,
            "ring=%d isr=%lu proc=%lu lost=%lu drop=%lu hwm=%lu fovr=%lu last=%lu\r\n",
            USE_RING,
            (unsigned long)(g_rx_count[0] - isr_base), (unsigned long)processed,
            (unsigned long)lost, (unsigned long)can_drv_dropped(0),
            (unsigned long)can_drv_hwm(0), (unsigned long)g_fovr_isr, (unsigned long)last_seq);
        HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)k, 100);
#if 0   /* 진단용: RF0R·IER·HAL 오류 코드 확인 (Day 2 FOVR 추적) */
        k = snprintf(s, sizeof s, "  rf0r=0x%02lX seen=0x%02lX g_fovr_isr=%lu ier=0x%08lX err=0x%08lX\r\n",
                     (unsigned long)CAN1->RF0R, (unsigned long)g_rf0r_seen,
                     (unsigned long)g_fovr_isr,
                     (unsigned long)CAN1->IER, (unsigned long)hcan1.ErrorCode);
        HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)k, 100);
#endif
        HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_10);
    }
#endif
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  const char *e = "\r\nError_Handler\r\n";
  HAL_UART_Transmit(&huart1, (uint8_t *)e, strlen(e), 100);
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
