#include "app/can_drv.h"
#include "app/ringbuf.h"
#include "app/wincom.h"

static ringbuf_t s_rb[2];   /* FIFO0용, FIFO1용 */
static CAN_HandleTypeDef *s_hcan;   /* 송신에 쓸 핸들 (can_drv_init에서 저장) */

volatile uint32_t g_rf0r_seen;   /* 진단용: ISR에서 본 RF0R 값을 OR로 누적 */
volatile uint32_t g_fovr_isr;    /* ISR에서 FIFO0 오버런(FOVR0)을 발견한 횟수 */
volatile uint32_t    g_rx_count[2];
volatile can_frame_t g_last_rx[2];

/* 32비트 ID 리스트 모드로 표준 ID 하나를 지정한 FIFO에 연결한다 */
static HAL_StatusTypeDef filter_list_std(CAN_HandleTypeDef *hcan,
                                         uint32_t bank, uint16_t std_id,
                                         uint32_t fifo)
{
    CAN_FilterTypeDef f = {0};

    f.FilterBank           = bank;
    f.FilterMode           = CAN_FILTERMODE_IDLIST;   /* 마스크가 아니라 "이 ID만" */
    f.FilterScale          = CAN_FILTERSCALE_32BIT;   /* 뱅크 하나에 ID 2개 */
    f.FilterIdHigh         = (uint32_t)std_id << 5;   /* STID[10:0] → 레지스터 bit 31:21 */
    f.FilterIdLow          = 0;                       /* IDE=0(표준 ID), RTR=0(데이터 프레임만) */
    f.FilterMaskIdHigh     = (uint32_t)std_id << 5;   /* 리스트 모드에서는 두 번째 ID 자리. 같은 ID로 채움 */
    f.FilterMaskIdLow      = 0;
    f.FilterFIFOAssignment = fifo;
    f.FilterActivation     = CAN_FILTER_ENABLE;
    f.SlaveStartFilterBank = 14;                      /* 뱅크 0~13은 CAN1, 14~27은 CAN2 */

    return HAL_CAN_ConfigFilter(hcan, &f);
}

HAL_StatusTypeDef can_drv_init(CAN_HandleTypeDef *hcan)
{
    s_hcan = hcan;
    if (filter_list_std(hcan, 0, 0x7E0, CAN_FILTER_FIFO0) != HAL_OK) return HAL_ERROR; /* 물리 진단 요청 */
    if (filter_list_std(hcan, 1, 0x7DF, CAN_FILTER_FIFO1) != HAL_OK) return HAL_ERROR; /* 기능 진단 요청 */
    if (filter_list_std(hcan, 2, WINCOM_CMD_ID, CAN_FILTER_FIFO0) != HAL_OK) return HAL_ERROR; /* 창문 명령 (D-107: 진단과 같은 FIFO, 분리 전) */

    if (HAL_CAN_Start(hcan) != HAL_OK) return HAL_ERROR;

    return HAL_CAN_ActivateNotification(hcan,
               CAN_IT_RX_FIFO0_MSG_PENDING | CAN_IT_RX_FIFO1_MSG_PENDING);
}

/* 두 FIFO의 공통 처리: 한 프레임을 꺼내 기록만 하고 바로 나온다 */
static void on_rx(CAN_HandleTypeDef *hcan, uint32_t fifo, uint8_t idx)
{
    CAN_RxHeaderTypeDef hdr;
    can_frame_t f;

    if (fifo == CAN_RX_FIFO0) {
        uint32_t r = hcan->Instance->RF0R;
        g_rf0r_seen |= r;
        if (r & CAN_RF0R_FOVR0) {
            g_fovr_isr++;
            hcan->Instance->RF0R = CAN_RF0R_FOVR0;   /* 1을 써서 지움 */
        }
    }
    if (HAL_CAN_GetRxMessage(hcan, fifo, &hdr, f.data) != HAL_OK) return;

    f.id   = hdr.StdId;
    f.dlc  = (uint8_t)hdr.DLC;
    f.fifo = idx;
    f.fmi  = (uint8_t)hdr.FilterMatchIndex;
    f.tick = HAL_GetTick();
    f.n    = ++g_rx_count[idx];     /* ISR 순번을 프레임에 같이 담음 */

    g_last_rx[idx] = f;             /* 링 버퍼 미적용 비교용 (USE_RING 0) */
    rb_push(&s_rb[idx], &f);        /* 링 버퍼에 넣기 */

#if ISR_DELAY_US > 0
    uint32_t start  = DWT->CYCCNT;
    uint32_t cycles = ISR_DELAY_US * (SystemCoreClock / 1000000u);
    while ((DWT->CYCCNT - start) < cycles) { }
#endif
    can_drv_rx_isr_hook();          /* 처리할 프레임이 생겼음을 알림 (RTOS: diagTask 깨움) */
}

/* HAL이 RX0/RX1 인터럽트에서 부르는 콜백 (weak 함수를 여기서 덮어씀) */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan) { on_rx(hcan, CAN_RX_FIFO0, 0); }
void HAL_CAN_RxFifo1MsgPendingCallback(CAN_HandleTypeDef *hcan) { on_rx(hcan, CAN_RX_FIFO1, 1); }

int      can_drv_pop(uint8_t fifo, can_frame_t *f) { return rb_pop(&s_rb[fifo], f); }
uint32_t can_drv_dropped(uint8_t fifo)              { return s_rb[fifo].dropped; }
uint32_t can_drv_hwm(uint8_t fifo)                  { return s_rb[fifo].hwm; }
void     can_drv_reset_stats(uint8_t fifo)          { s_rb[fifo].dropped = 0; s_rb[fifo].hwm = 0; }

int can_drv_send(uint32_t id, const uint8_t *data, uint8_t len)
{
    CAN_TxHeaderTypeDef h;
    uint32_t mailbox;

    if (s_hcan == NULL || len > 8u)
        return -1;
    if (HAL_CAN_GetTxMailboxesFreeLevel(s_hcan) == 0u)
        return -1;                                   /* 메일박스 3개가 모두 차 있음 */

    h.StdId              = id;
    h.ExtId              = 0u;
    h.IDE                = CAN_ID_STD;
    h.RTR                = CAN_RTR_DATA;
    h.DLC                = len;
    h.TransmitGlobalTime = DISABLE;

    return (HAL_CAN_AddTxMessage(s_hcan, &h, (uint8_t *)data, &mailbox) == HAL_OK) ? 0 : -1;
}

int can_drv_tx_idle(void)
{
    return (s_hcan != NULL) && (HAL_CAN_GetTxMailboxesFreeLevel(s_hcan) == 3u);
}

/* RTOS가 없을 때의 기본 동작: 아무것도 하지 않는다. tasks.c가 덮어쓴다 */
__weak void can_drv_rx_isr_hook(void) { }

int can_drv_tx_free(void)
{
    return (s_hcan != NULL) && (HAL_CAN_GetTxMailboxesFreeLevel(s_hcan) > 0u);
}