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
#include "cmsis_os.h"
#include "can.h"
#include "rng.h"
#include "tim.h"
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
#include "app/wdg.h"
#include "app/selftest.h"
#include "app/motor.h"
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
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
void MX_FREERTOS_Init(void);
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
  MX_TIM1_Init();
  MX_TIM5_Init();
  MX_RNG_Init();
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

#if APP_MODE == APP_MODE_DIAG
  uint32_t boot_csr = RCC->CSR;   /* 리셋 원인 DTC용: 플래그를 지우기 전에 읽음 (D-84) */
#endif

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

  /* 이전 부팅의 감시 기록 출력 후 지움 (D-81) */
  wdg_rec_init();
  {
    volatile wdg_rec_t *w = wdg_rec();
    if (w->magic == WDG_REC_MAGIC) {
      char r[128];
      int k = snprintf(r, sizeof r, "wdg rec miss=%lX hang=%lu detect=%lu lastref=%lu ewi=%lu\r\n",
                       (unsigned long)w->miss, (unsigned long)w->t_hang, (unsigned long)w->t_detect,
                       (unsigned long)w->t_last_ref, (unsigned long)w->t_ewi);
      HAL_UART_Transmit(&huart1, (uint8_t *)r, (uint16_t)k, 100);
      if (w->fault != WDG_FAULT_NONE) {
        k = snprintf(r, sizeof r, "fault rec cause=%s task=%s t=%lu\r\n",
                     (w->fault == WDG_FAULT_STKOVF) ? "STKOVF" :
                     (w->fault == WDG_FAULT_HARD)   ? "HARD"   : "?",
                     (w->fault == WDG_FAULT_STKOVF) ? (const char *)w->task : "-",
                     (unsigned long)w->t_fault);
        HAL_UART_Transmit(&huart1, (uint8_t *)r, (uint16_t)k, 100);
      }
    }
    w->magic = 0u; w->miss = 0u; w->t_hang = 0u;
    w->t_detect = 0u; w->t_last_ref = 0u; w->t_ewi = 0u;
    w->fault = 0u; w->t_fault = 0u; w->task[0] = '\0';
  }

  /* 시작 시 자가 점검: RAM(FreeRTOS 힙 영역), Flash CRC (D-88~D-90) */
  {
    selftest_result_t t;
    char r[128];
    int k;

    selftest_run(&t);
    k = snprintf(r, sizeof r, "selftest ram=%s t=%luus flash crc=%08lX len=%lu t=%luus\r\n",
                 t.ram_pass ? "PASS" : "FAIL", (unsigned long)t.ram_us,
                 (unsigned long)t.flash_crc, (unsigned long)t.flash_len, (unsigned long)t.flash_us);
    HAL_UART_Transmit(&huart1, (uint8_t *)r, (uint16_t)k, 100);
    if (!t.ram_pass) {
      k = snprintf(r, sizeof r, "selftest ram FAIL addr=%08lX exp=%08lX got=%08lX -> halt\r\n",
                   (unsigned long)t.ram_bad_addr, (unsigned long)t.ram_exp, (unsigned long)t.ram_got);
      HAL_UART_Transmit(&huart1, (uint8_t *)r, (uint16_t)k, 100);
      for (;;) { }   /* 안전 상태: 애플리케이션(태스크, CAN 응답)을 시작하지 않음 */
    }
    did_set_selftest(t.ram_pass, t.ram_us, t.flash_crc, t.flash_len, t.flash_us);
  }

  HAL_StatusTypeDef st = can_drv_init(&hcan1);
#if APP_MODE == APP_MODE_DIAG
  diag_init();
  dtc_report_final(DTC_WDG_RESET, (boot_csr & RCC_CSR_WWDGRSTF) != 0u);   /* REQ-DIAG-019 */
  int mot_err = motor_init();
#endif

  char msg[80];
  int n = snprintf(msg, sizeof msg, "can_drv_init=%d state=%d err=0x%08lX\r\n",
                   st, HAL_CAN_GetState(&hcan1),
                   (unsigned long)HAL_CAN_GetError(&hcan1));
  HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)n, 100);
#if APP_MODE == APP_MODE_DIAG
  n = snprintf(msg, sizeof msg, "motor init=%d arr=%lu\r\n",
               mot_err, (unsigned long)__HAL_TIM_GET_AUTORELOAD(&htim1));
  HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)n, 100);
#endif

  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;   /* 추적 기능 켜기 */
  DWT->CYCCNT = 0;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;             /* 사이클 카운터 시작 */
  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();  /* Call init function for freertos objects (in cmsis_os2.c) */
  MX_FREERTOS_Init();

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
#if APP_MODE == APP_MODE_DIAG
    /* 진단 모드의 처리는 FreeRTOS 태스크로 옮김 (Core/Src/app/tasks.c, D-78). osKernelStart() 이후 여기는 실행되지 않음 */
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
  RCC_OscInitStruct.PLL.PLLQ = 7;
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
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM6 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM6)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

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
