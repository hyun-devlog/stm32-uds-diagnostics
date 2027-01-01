/* tasks.c - FreeRTOS 태스크 본문 (Day 8, D-78)
   freertos.c가 weak로 만든 DiagTask, FaultTask, LogTask, SuperTask를 여기서 덮어쓴다.
   설계 근거: docs/decisions.md 2026-12-26 항목 */
#include <stdio.h>
#include <string.h>
#include "main.h"
#include "usart.h"
#include "cmsis_os.h"
#include "FreeRTOS.h"
#include "task.h"
#include "app/can_drv.h"
#include "app/diag.h"
#include "app/dtc.h"
#include "app/fault.h"
#include "app/log_evt.h"
#include "wwdg.h"
#include "app/wdg.h"
#include "app/did.h"
#include "app/motor.h"
#include "app/win.h"
#include "app/wincom.h"
#include "app/rng_hw.h"
#include "app/pinch.h"

#define DIAG_HEARTBEAT 1   /* 0: 1초 상태 출력 끔 (Day 7 D-71 스위치를 main.c에서 옮김) */
#define DIAG_CF_BURST  16u /* 한 번 깨어났을 때 이어서 보낼 CF 최대 개수 */
#define CF_WAIT_MS     2u  /* 송신 메일박스가 빌 때까지 기다릴 최대 시간 */
#define MTX_WAIT_MS    5u  /* dtcMutex 최대 대기 */
#define LOG_PERIOD_MS  10u /* logTask 루프 주기 (큐 대기 제한 시간) */
#define SUP_PERIOD_MS  20u  /* superTask 감시·WWDG 갱신 주기 */
#define LOG_ALIVE_MS   100u /* logTask 보고 허용 간격 (하트비트 3줄 송신 중 약 30 ms 멈춤) */
#define WDG_TEST_KEYS  1    /* 1: 'H'(diagTask 무한 루프), 'J'(diagTask 영구 대기) 시험 명령 사용 */
#define MOTOR_TEST_KEYS 1   /* 개방: '1' 30% '2' 50% '3' 80% '4' -50% '+'/'-' 5%p, 위치: 'q' 0 'w' 25 'e' 50 'r' 75 't' 100 %,
                               'g' Kp 순환, 'n' Ki 켜기/끄기, 'v' 기록 출력, 'd' 구동 방식, 'x' 정지, 'c' 카운트 0 (정지 중) */

_Static_assert(DTC_MON_COUNT == 3, "LOG_EVT_FDC는 판정 대상 DTC 3개를 v1 하나에 담는다");

/* freertos.c가 만든 객체 */
extern osThreadId_t diagTaskHandle, faultTaskHandle, logTaskHandle, superTaskHandle;
extern osMessageQueueId_t logQueueHandle, cmdQueueHandle;
extern osMutexId_t dtcMutexHandle;

/* 하트비트 rtos 줄에 찍는 진단용 횟수 */
static volatile uint32_t s_uart_ore;    /* USART1 수신 오버런 */
static volatile uint32_t s_log_drop;    /* logQueue가 가득 차 버린 사건 */
static volatile uint32_t s_cmd_drop;    /* cmdQueue가 가득 차 버린 글자 */
static volatile uint32_t s_log_qmax;    /* logQueue 최대 대기 개수 */
static volatile uint32_t s_mtx_fail;    /* dtcMutex를 MTX_WAIT_MS 안에 못 얻은 횟수 */
static volatile uint32_t s_fault_retry; /* HAL 틱 위상 보정으로 판정을 1 ms 미룬 횟수 */
/* 생존 보고: 각 태스크가 증가시키고 superTask가 읽는다 (32비트 단일 읽기·쓰기) */
static volatile uint32_t s_alive_diag, s_alive_fault, s_alive_log;
static volatile uint8_t  s_hang_req;                  /* 시험용: 1=무한 루프, 2=영구 대기 */
static volatile uint8_t  s_stack_eat_req;     /* 시험용: 'S' → faultTask 스택 넘침 */
static volatile uint32_t s_wdg_ref;                   /* WWDG 갱신 횟수 */
static volatile uint32_t s_ref_min = 0xFFFFFFFFu, s_ref_max;   /* 갱신 간격 ms */

/* ---------- 공통 ---------- */

static int dtc_lock(void)
{
    if (osMutexAcquire(dtcMutexHandle, pdMS_TO_TICKS(MTX_WAIT_MS)) == osOK)
        return 1;
    s_mtx_fail++;          /* 여러 태스크가 증가시키므로 근사값 (진단용) */
    return 0;
}

static void dtc_unlock(void) { (void)osMutexRelease(dtcMutexHandle); }

/* 사건을 logQueue에 넣는다. 절대 기다리지 않는다: 가득 차면 버리고 센다 */
static void log_post(uint8_t type, uint8_t id, uint32_t t, uint32_t v1, uint16_t v2)
{
    log_evt_t e = { .t = t, .v1 = v1, .v2 = v2, .type = type, .id = id };
    uint32_t  n;

    if (osMessageQueuePut(logQueueHandle, &e, 0u, 0u) != osOK) {
        s_log_drop++;
        return;
    }
    n = osMessageQueueGetCount(logQueueHandle);
    if (n > s_log_qmax)
        s_log_qmax = n;
}

/* ---------- CAN 수신 인터럽트 → diagTask (can_drv.c weak 훅을 덮어씀) ---------- */

void can_drv_rx_isr_hook(void)
{
    BaseType_t woken = pdFALSE;

    /* can_drv_init()은 스케줄러 시작 전에 수신을 켠다. 그 사이 프레임은 링 버퍼에 남아 있다 */
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED || diagTaskHandle == NULL)
        return;
    vTaskNotifyGiveFromISR((TaskHandle_t)diagTaskHandle, &woken);
    portYIELD_FROM_ISR(woken);   /* diagTask가 더 높으면 인터럽트가 끝나자마자 실행 */
}

/* ---------- 협조 제어 (Day 10): 본문은 모터 공유 상태 아래 ---------- */
static void wc_on_frame(const can_frame_t *f);
static void wc_send_sts(uint32_t now);
static int diag_zero_pos(void);                 /* 0x31 RID 0x0201 (Day 11) */
static void dtc_snap_fill(uint8_t out[DTC_SNAP_LEN]);   /* Freeze Frame (Day 11) */

/* ---------- diagTask ---------- */

static void diag_step(void)
{
    can_frame_t f;
    uint32_t    now = HAL_GetTick();

    /* 0x19/0x14가 DTC 표를 읽고 쓰므로 수신 처리와 요청 처리를 뮤텍스 안에서 */
    if (!dtc_lock())
        return;                                   /* 프레임은 링 버퍼에 남아 다음 1 ms에 처리 */
    while (can_drv_pop(0, &f)) {                  /* 0x7E0 물리 + 0x2A0 창문 명령 (D-107: 분리 전) */
        if (f.id == WINCOM_CMD_ID) { wc_on_frame(&f); continue; }
        diag_on_frame(&f, now);
    }
    while (can_drv_pop(1, &f)) diag_on_frame(&f, now);   /* 0x7DF 기능 */
    diag_poll(now);
    dtc_unlock();

    /* STmin이 지난 CF를 이어서 보낸다 (D-77). 여기서는 새 요청을 받지 않으므로 DTC를 건드리지 않는다 */
    for (uint32_t i = 0u; i < DIAG_CF_BURST; i++) {
        uint32_t t0 = HAL_GetTick();

        if (!diag_cf_due(t0))
            break;
        while (!can_drv_tx_free()) {              /* 프레임 하나 송신 ≈ 0.23 ms */
            if (HAL_GetTick() - t0 >= CF_WAIT_MS)
                return;                           /* ACK 없음 등: 다음 1 ms에 다시 */
        }
        diag_poll(HAL_GetTick());
    }
}

void DiagTask(void *argument)
{
    (void)argument;
    rng_hw_init();                              /* PLL48CLK 48 MHz (D-131) */
    diag_set_hooks(rng_hw_read, diag_zero_pos); /* Day 12: 하드웨어 난수 연결 (D-132, 이슈 #12) */
    dtc_set_snapshot_fn(dtc_snap_fill);         /* 부팅 시 U3000-47 판정보다 늦게 연결됨 (한계) */
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1));
#if WDG_TEST_KEYS
        if (s_hang_req != 0u) {                 /* 시험: diagTask를 일부러 멈춤 (D-82) */
            wdg_rec()->t_hang = HAL_GetTick();
            if (s_hang_req == 1u)
                for (;;) { }                    /* CPU 점유: 아래 우선순위 태스크도 함께 멈춤 */
            vTaskSuspend(NULL);                 /* 영구 대기: 다른 태스크는 계속 실행 */
        }
#endif
        diag_step();
        wc_send_sts(HAL_GetTick());             /* WIN_STS 50 ms 주기 송신. CAN 송신은 diagTask만 (D-111) */
        s_alive_diag++;
    }
}

/* ---------- faultTask ---------- */

static void post_fdc_if_changed(uint32_t now)
{
    static int8_t last[DTC_MON_COUNT];
    static int    sent;
    int8_t        cur[DTC_MON_COUNT];
    int           changed = !sent;

    for (int i = 0; i < DTC_MON_COUNT; i++) {
        cur[i] = dtc_fdc((dtc_id_t)i);
        if (cur[i] != last[i])
            changed = 1;
    }
    if (!changed)
        return;
    memcpy(last, cur, sizeof last);
    sent = 1;
    log_post(LOG_EVT_FDC, 0u, now,
             (uint32_t)(uint8_t)cur[0] | ((uint32_t)(uint8_t)cur[1] << 8) |
             ((uint32_t)(uint8_t)cur[2] << 16), 0u);
}

/* ---------- 모터 제어 공유 상태 (D-98) ---------- */
#define MOT_PERIOD_MS  5u
#define REC_N          400u                         /* 5 ms × 400 = 2 s */
#define KI_ON          5.0f                         /* ‰ / (카운트·s) */
enum { REC_NONE = 0, REC_RUN, REC_DONE, REC_DUMP };

static const int16_t k_kp_x100[3] = { 100, 200, 400 };   /* Kp ×100 (‰ / 카운트) */

static win_t             s_win;                     /* motorTask만 씀 */
static volatile uint32_t s_alive_motor;
static volatile uint32_t s_mot_gap_min = 0xFFFFFFFFu, s_mot_gap_max;   /* 제어 주기 간격 µs (DWT) */
static volatile uint8_t  s_kp_idx = 0u, s_ki_on;    /* 기본 Kp = 1.00 (Day 9 실험 ②) */
static volatile uint8_t  s_cnt_reset_req, s_dump_req;
static struct { uint8_t pending, mode, rec; int16_t duty, target; } s_req;   /* 임계 구역으로 보호 */

static int16_t           s_rec_pos[REC_N], s_rec_out[REC_N];
static volatile uint16_t s_rec_n;
static volatile uint8_t  s_rec_state;
static int16_t           s_rec_tgt, s_rec_from;
static uint8_t           s_rec_kp, s_rec_ki, s_rec_dec;
static pinch_t           s_pinch;                   /* motorTask만 씀 (D-140) */
static volatile uint8_t  s_pinch_on = 1u, s_pinch_flag;   /* 'k'로 켜고 끔 / STS 0x08 (D-144) */
static volatile int32_t  s_pinch_cnt, s_pinch_dcnt;       /* 마지막 감지 위치·그때 5 ms 변화량 */
static volatile uint32_t s_pinch_ms;

static void mot_post(uint8_t mode, int16_t duty, int16_t target, uint8_t rec)
{
    taskENTER_CRITICAL();
    s_req.mode = mode;
    s_req.duty = duty;
    s_req.target = target;
    s_req.rec = rec;
    s_req.pending = 1u;
    taskEXIT_CRITICAL();
}

/* ---------- 협조 제어 공유 상태 (Day 10, D-102~111) ---------- */
/* diagTask(수신·송신), motorTask(두절 판정), faultTask(DTC), logTask(출력)가 함께 쓴다: 임계 구역으로 보호 */
static wincom_t          s_wc = { .wait_new = 1u };  /* wincom_init()과 같은 초기값 */
static volatile uint32_t s_wc_stop_dt;               /* 마지막 수신 → PWM 0 (ms, H2) */
static volatile int32_t  s_wc_stop_cnt;              /* PWM 0 순간의 엔코더 카운트 (H3) */
static volatile uint32_t s_wc_tx_fail;               /* WIN_STS 송신 실패 (메일박스 가득) */

static void wc_on_frame(const can_frame_t *f)
{
    int     go;
    uint8_t mode;
    int16_t tgt;

    taskENTER_CRITICAL();
    go   = wincom_rx(&s_wc, f->data, f->dlc, f->tick);   /* 수신 시각은 ISR 기준 */
    mode = s_wc.mode;
    tgt  = s_wc.target_pm;
    taskEXIT_CRITICAL();
    if (go)
        mot_post((mode == WINCOM_MODE_POS) ? WIN_POS : WIN_OFF, 0, tgt, 1u);   /* UART 키와 같은 길 */
}

static void wc_send_sts(uint32_t now)
{
    static uint32_t next;
    static uint8_t  alive;
    uint8_t         d[WINCOM_STS_DLC], fl = 0u, req, m;

    if ((int32_t)(now - next) < 0)
        return;
    next = now + WINCOM_PERIOD_MS;

    taskENTER_CRITICAL();
    req = s_wc.req_id;
    if (s_wc.lost)     fl |= WINCOM_STS_LOST;
    if (s_wc.wait_new) fl |= WINCOM_STS_WAIT;
    taskEXIT_CRITICAL();
    if (s_win.limit)   fl |= WINCOM_STS_LIMIT;
    if (s_pinch_flag)  fl |= WINCOM_STS_PINCH;

    m = (s_win.mode == WIN_POS) ? WINCOM_MODE_POS :
        (s_win.mode == WIN_OPEN) ? WINCOM_MODE_TEST : WINCOM_MODE_OFF;   /* 내부 enum → 인터페이스 값 (D-114) */
    wincom_build_sts(d, m, s_win.pos_pm, fl, req, alive++);
    if (can_drv_send(WINCOM_STS_ID, d, WINCOM_STS_DLC) != 0)
        s_wc_tx_fail++;
}

static volatile int32_t s_mot_dcnt;             /* 최근 5 ms 제어 주기의 엔코더 변화량 (D-125) */

/* 0x31 RID 0x0201 원점 설정 (diagTask에서 호출). 정지 상태일 때만 요청을 남긴다 */
static int diag_zero_pos(void)
{
    int ok;

    taskENTER_CRITICAL();                       /* 확인과 요청 사이에 motorTask가 끼지 못하게 (D-134) */
    ok = (s_win.mode == WIN_OFF && !s_req.pending &&   /* 적용 전 명령이 있으면 거절 */
          motor_duty() == 0 && s_mot_dcnt == 0);
    if (ok)
        s_cnt_reset_req = 1u;                   /* 실제 0점 이동은 motorTask가 함 (엔코더 단일 작성자) */
    taskEXIT_CRITICAL();
    return ok ? 0 : 1;                          /* 1 → 0x22 */
}

/* Freeze Frame 데이터 (faultTask에서 dtcMutex 안에서 호출, D-130)
   DID 0x0120: 위치 ‰ 2B, 듀티 ‰ 2B, 5 ms 엔코더 변화 2B, 상태 1B, 가동 시각 ms 4B (빅 엔디언) */
static void dtc_snap_fill(uint8_t out[DTC_SNAP_LEN])
{
    int32_t  dc   = s_mot_dcnt;
    int16_t  pos  = s_win.pos_pm;
    int16_t  duty = motor_duty();
    uint32_t t    = HAL_GetTick();
    uint8_t  fl   = 0u;

    if (dc > 32767)  dc = 32767;
    if (dc < -32768) dc = -32768;
    if (s_win.mode == WIN_POS)  fl |= 0x01u;
    if (s_win.mode == WIN_OPEN) fl |= 0x02u;
    if (motor_braking())        fl |= 0x04u;
    if (s_wc.lost)              fl |= 0x08u;
    if (s_win.limit)            fl |= 0x10u;

    out[0]  = (uint8_t)((uint16_t)pos >> 8);  out[1] = (uint8_t)pos;
    out[2]  = (uint8_t)((uint16_t)duty >> 8); out[3] = (uint8_t)duty;
    out[4]  = (uint8_t)((uint16_t)(int16_t)dc >> 8); out[5] = (uint8_t)dc;
    out[6]  = fl;
    out[7]  = (uint8_t)(t >> 24); out[8] = (uint8_t)(t >> 16);
    out[9]  = (uint8_t)(t >> 8);  out[10] = (uint8_t)t;
}

#if MOTOR_TEST_KEYS
/* 시험 명령 → 요청만 남긴다. PWM은 motorTask만 쓴다. 처리했으면 1 */
static int motor_test_key(uint8_t ch)
{
    static const char    keys[] = "qwert";
    static const int16_t tgt[5] = { 0, 250, 500, 750, 1000 };
    static int16_t       open_duty;                 /* faultTask 전용: '+'/'-' 기준 */
    const char          *p;

    switch (ch) {
    case '1': open_duty = 300;  break;
    case '2': open_duty = 500;  break;
    case '3': open_duty = 800;  break;
    case '4': open_duty = -500; break;
    case '+': open_duty = motor_clamp((int16_t)(open_duty + 50)); break;
    case '-': open_duty = motor_clamp((int16_t)(open_duty - 50)); break;
    case 'x': open_duty = 0; mot_post(WIN_OFF, 0, 0, 0u); return 1;
    case 'd': motor_set_decay(!motor_decay());            return 1;
    case 'c': s_cnt_reset_req = 1u;                       return 1;
    case 'g': s_kp_idx = (uint8_t)((s_kp_idx + 1u) % 3u); return 1;
    case 'n': s_ki_on = (uint8_t)!s_ki_on;                return 1;
    case 'v': s_dump_req = 1u;                            return 1;
    case 'k': s_pinch_on = (uint8_t)!s_pinch_on;          return 1;   /* 끼임 판정 켬/끔 (시험용, D-144) */
    default:
        p = (ch != 0u) ? strchr(keys, ch) : NULL;
        if (p == NULL)
            return 0;
        mot_post(WIN_POS, 0, tgt[p - keys], 1u);          /* 목표 변경 = 스텝 기록 시작 */
        return 1;
    }
    mot_post(WIN_OPEN, open_duty, 0, 0u);
    return 1;
}
#endif

/* 명령 적용 + 판정 1회. 반환: 판정했으면 1, HAL 틱 기준 예정 시각 전이면 0 */
static int fault_step(void)
{
    uint32_t now  = HAL_GetTick();
    uint8_t  regs = 0u, ch;
    int      judged;

    if (!dtc_lock())
        return 1;                                 /* 이번 주기는 건너뜀 (mtxfail로 셈) */

    /* UART 명령은 판정과 같은 태스크에서 적용: 사이클 전환이 판정 도중에 끼어들지 않음 */
    while (osMessageQueueGet(cmdQueueHandle, &ch, NULL, 0u) == osOK) {
    #if WDG_TEST_KEYS
        if (ch == 'H' || ch == 'J') {           /* 시험 명령은 fault_command로 넘기지 않음 */
            s_hang_req = (ch == 'H') ? 1u : 2u;
            continue;
        }
        if (ch == 'S') {
            s_stack_eat_req = 1u;               /* 뮤텍스를 놓은 뒤 FaultTask에서 실행 */
            continue;
        }
    #endif
    #if MOTOR_TEST_KEYS
        if (motor_test_key(ch))
            continue;
    #endif
        uint8_t before = dtc_get(DTC_POS_RANGE)->status;
        fault_command((char)ch, now);
        if (ch == 'y')
            log_post(LOG_EVT_CYCLE, 0u, now, before, dtc_get(DTC_POS_RANGE)->status);
    }

    {
        int8_t r;

        taskENTER_CRITICAL();
        r = wincom_dtc_result(&s_wc);
        taskEXIT_CRITICAL();
        fault_set_monitor(DTC_BCM_LOST, r);        /* U0140-87 실제 감시 (D-110) */
    }

    judged = fault_poll(now, &regs);
    if (judged) {
        for (int i = 0; i < DTC_COUNT; i++) {
            if (regs & (1u << i)) {
                const fault_info_t *fi = fault_info((dtc_id_t)i);
                log_post(LOG_EVT_REG, (uint8_t)i, now, fi->latency_ms,
                         (uint16_t)((fi->regs > 0xFFFFu) ? 0xFFFFu : fi->regs));
            }
        }
        if (fault_fdc_log())
            post_fdc_if_changed(now);
    }
    dtc_unlock();                                 /* log_post는 기다리지 않으므로 뮤텍스 안에서 호출해도 됨 */
    return judged;
}

#if WDG_TEST_KEYS
/* 시험: 현재 위치에서 스택 끝(가장 낮은 주소)보다 128 B 아래까지 덮는다 (D-86 보완)
   최소 여유(high-water mark) 기준으로 정하면 현재 위치가 더 위에 있을 때 끝까지 닿지 않는다(실험 ⑥ 1차) */
static void __attribute__((noinline)) stack_eat(void)
{
    TaskStatus_t     ts;
    volatile uint8_t probe = 0u;
    uint32_t         n;

    vTaskGetInfo(NULL, &ts, pdFALSE, eRunning);            /* NULL: 호출한 태스크 자신 */
    n = (uint32_t)((uintptr_t)&probe - (uintptr_t)ts.pxStackBase) + 128u;
    {
        volatile uint8_t buf[n];

        for (uint32_t i = 0u; i < n; i++)
            buf[i] = 0x5Au;
        (void)buf[0];
    }
    (void)probe;
}
#endif

void FaultTask(void *argument)
{
    TickType_t wake;

    (void)argument;
    fault_init(HAL_GetTick());   /* 판정 기준 시각을 태스크 시작에 맞춤 (main.c에서 옮김) */
    wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(DTC_JUDGE_PERIOD_MS));
        if (!fault_step()) {
            /* HAL 틱(TIM6)이 FreeRTOS 틱(SysTick)보다 늦은 위상: 1 ms 뒤 판정하고,
               이후 기상 시각도 1 ms 늦춰 매번 재시도하지 않게 한다 */
            osDelay(1u);
            (void)fault_step();
            wake += 1u;
            s_fault_retry++;
        }
#if WDG_TEST_KEYS
        if (s_stack_eat_req) {
            s_stack_eat_req = 0u;
            stack_eat();          /* 다음 vTaskDelayUntil의 문맥 전환에서 훅이 검출 */
        }
#endif
        s_alive_fault++;
    }
}

/* ---------- logTask: USART1의 유일한 사용자 ---------- */

static void uart_out(const char *s, int n, int cap)
{
    if (n <= 0)
        return;
    if (n >= cap)
        n = cap - 1;                              /* snprintf가 잘랐을 때 */
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)n, 100u);
}

static void print_evt(const log_evt_t *e)
{
    char s[96];
    int  k = 0;

    switch (e->type) {
    case LOG_EVT_REG:   /* DTC 코드는 초기화 후 바뀌지 않으므로 뮤텍스 없이 읽음 */
        k = snprintf(s, sizeof s, "evt reg dtc=%06lX t=%lu lat=%lu regs=%u\r\n",
                     (unsigned long)dtc_get(e->id)->code, (unsigned long)e->t,
                     (unsigned long)e->v1, (unsigned)e->v2);
        break;
    case LOG_EVT_CYCLE:
        k = snprintf(s, sizeof s, "evt cycle t=%lu st=%02X->%02X\r\n",
                     (unsigned long)e->t, (unsigned)e->v1, (unsigned)e->v2);
        break;
    case LOG_EVT_FDC:
        k = snprintf(s, sizeof s, "fdc t=%lu %d %d %d\r\n", (unsigned long)e->t,
                     (int8_t)(e->v1 & 0xFFu), (int8_t)((e->v1 >> 8) & 0xFFu),
                     (int8_t)((e->v1 >> 16) & 0xFFu));
        break;
    default:
        break;
    }
    uart_out(s, k, (int)sizeof s);
}

/* USART1 수신 폴링: 받은 글자를 faultTask에 넘긴다 */
static void poll_rx(void)
{
    uint32_t sr = huart1.Instance->SR;

    if (sr & (USART_SR_RXNE | USART_SR_ORE)) {
        uint8_t ch = (uint8_t)(huart1.Instance->DR & 0xFFu);   /* SR 다음 DR 읽기: RXNE, ORE 함께 지움 */
        if (sr & USART_SR_ORE)
            s_uart_ore++;
        if ((sr & USART_SR_RXNE) && osMessageQueuePut(cmdQueueHandle, &ch, 0u, 0u) != osOK)
            s_cmd_drop++;
    }
}

/* 자원 여유량 DID 갱신 (1초마다, 하트비트 설정과 무관하게) (D-87) */
static void update_resource_did(void)
{
    uint16_t v[5];

    v[0] = (uint16_t)(uxTaskGetStackHighWaterMark((TaskHandle_t)diagTaskHandle)  * 4u);
    v[1] = (uint16_t)(uxTaskGetStackHighWaterMark((TaskHandle_t)faultTaskHandle) * 4u);
    v[2] = (uint16_t)(uxTaskGetStackHighWaterMark((TaskHandle_t)logTaskHandle)   * 4u);
    v[3] = (uint16_t)(uxTaskGetStackHighWaterMark((TaskHandle_t)superTaskHandle) * 4u);
    v[4] = (uint16_t)xPortGetMinimumEverFreeHeapSize();
    if (dtc_lock()) {             /* diagTask의 읽기와 겹치지 않게 (10 B 복사) */
        did_set_resources(v);
        dtc_unlock();
    }
}

/* 스텝 기록 출력: 한 번에 8줄씩 나눠 logTask가 오래 멈추지 않게 함 (LOG_ALIVE_MS) */
static void rec_dump_step(void)
{
    static uint16_t i;
    char            s[64];
    int             k;

    if (s_dump_req) {
        s_dump_req = 0u;
        if (s_rec_state != REC_DONE) {
            k = snprintf(s, sizeof s, "stp none state=%u n=%u\r\n",
                         (unsigned)s_rec_state, (unsigned)s_rec_n);
            uart_out(s, k, (int)sizeof s);
            return;
        }
        s_rec_state = REC_DUMP;
        i = 0u;
        k = snprintf(s, sizeof s, "stp begin kp100=%d ki=%d tgt=%d from=%d dec=%c n=%u\r\n",
                     k_kp_x100[s_rec_kp], s_rec_ki ? (int)KI_ON : 0, s_rec_tgt, s_rec_from,
                     s_rec_dec ? 'S' : 'F', (unsigned)REC_N);
        uart_out(s, k, (int)sizeof s);
        return;
    }
    if (s_rec_state != REC_DUMP)
        return;
    for (int j = 0; j < 8 && i < REC_N; j++, i++) {
        k = snprintf(s, sizeof s, "stp %u %d %d\r\n", (unsigned)i, s_rec_pos[i], s_rec_out[i]);
        uart_out(s, k, (int)sizeof s);
    }
    if (i >= REC_N) {
        k = snprintf(s, sizeof s, "stp end\r\n");
        uart_out(s, k, (int)sizeof s);
        s_rec_state = REC_DONE;
    }
}

static void heartbeat(void)
{
    char                s[160];
    int                 k;
    const diag_stats_t *ds = diag_stats();   /* 32비트 횟수: 하나씩 읽어도 중간 상태 없음 */
    uint8_t             st[DTC_COUNT];
    int8_t              fdc[DTC_COUNT];
    uint32_t            regs[DTC_COUNT], gap;

    k = snprintf(s, sizeof s,
        "diag phys=%lu func=%lu sent=%lu busy=%lu err=%lu fbad=%lu drop0=%lu drop1=%lu\r\n",
        (unsigned long)ds->req_phys, (unsigned long)ds->req_func,
        (unsigned long)ds->rsp_sent, (unsigned long)ds->rsp_busy,
        (unsigned long)ds->rsp_err,  (unsigned long)ds->func_bad,
        (unsigned long)can_drv_dropped(0), (unsigned long)can_drv_dropped(1));
    uart_out(s, k, (int)sizeof s);

    if (dtc_lock()) {                         /* 복사만 하고 바로 놓는다. 출력은 놓은 뒤 */
        for (int i = 0; i < DTC_COUNT; i++) {
            st[i]   = dtc_get((uint8_t)i)->status;
            fdc[i]  = dtc_fdc((dtc_id_t)i);
            regs[i] = fault_info((dtc_id_t)i)->regs;
        }
        gap = fault_max_gap_ms();
        dtc_unlock();
        k = snprintf(s, sizeof s,
            "dtc st=%02X/%02X/%02X fdc=%d/%d/%d regs=%lu/%lu/%lu gapmax=%lu ore=%lu rst=%02X\r\n",
            st[0], st[1], st[2], fdc[0], fdc[1], fdc[2],
            (unsigned long)regs[0], (unsigned long)regs[1], (unsigned long)regs[2],
            (unsigned long)gap, (unsigned long)s_uart_ore, st[DTC_WDG_RESET]);
        uart_out(s, k, (int)sizeof s);
    }

    k = snprintf(s, sizeof s,
        "rtos logdrop=%lu cmddrop=%lu qmax=%lu mtxfail=%lu fretry=%lu heap=%lu"
        " stk=%lu/%lu/%lu/%lu tick=%lu/%lu wdg=%lu ref=%lu-%lu\r\n",
        (unsigned long)s_log_drop, (unsigned long)s_cmd_drop, (unsigned long)s_log_qmax,
        (unsigned long)s_mtx_fail, (unsigned long)s_fault_retry,
        (unsigned long)xPortGetMinimumEverFreeHeapSize(),
        (unsigned long)uxTaskGetStackHighWaterMark((TaskHandle_t)diagTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark((TaskHandle_t)faultTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark((TaskHandle_t)logTaskHandle),
        (unsigned long)uxTaskGetStackHighWaterMark((TaskHandle_t)superTaskHandle),
        (unsigned long)HAL_GetTick(), (unsigned long)xTaskGetTickCount(),
        (unsigned long)s_wdg_ref, (unsigned long)s_ref_min, (unsigned long)s_ref_max);
    uart_out(s, k, (int)sizeof s);
    {
        static int32_t  prev_cnt;
        static uint32_t prev_t;
        int32_t  cnt = motor_count();
        uint32_t now = HAL_GetTick();

        k = snprintf(s, sizeof s,
            "mot m=%c duty=%d dec=%c brk=%d tgt=%d pos=%d lim=%u cnt=%ld d=%ld dt=%lu kp100=%d ki=%d gap=%lu-%lu\r\n",
            "OAP"[s_win.mode], motor_duty(), motor_decay() ? 'S' : 'F', motor_braking(),
            s_win.target_pm, s_win.pos_pm, (unsigned)s_win.limit,
            (long)cnt, (long)(cnt - prev_cnt), (unsigned long)(now - prev_t),
            k_kp_x100[s_kp_idx], s_ki_on ? (int)KI_ON : 0,
            (unsigned long)s_mot_gap_min, (unsigned long)s_mot_gap_max);
        prev_cnt = cnt;
        prev_t   = now;
        uart_out(s, k, (int)sizeof s);
    }

    k = snprintf(s, sizeof s, "pin on=%u n=%lu fl=%u cnt=%ld d=%ld t=%lu\r\n",
                 (unsigned)s_pinch_on, (unsigned long)s_pinch.events, (unsigned)s_pinch_flag,
                 (long)s_pinch_cnt, (long)s_pinch_dcnt, (unsigned long)s_pinch_ms);
    uart_out(s, k, (int)sizeof s);

    {
        uint32_t esr = CAN1->ESR;
        uint8_t  arm, lost, wait, req;
        uint32_t ok, bad, stale, ln, lt;

        taskENTER_CRITICAL();
        arm = s_wc.armed;  lost = s_wc.lost;  wait = s_wc.wait_new;  req = s_wc.req_id;
        ok  = s_wc.rx_ok;  bad = s_wc.rx_bad; stale = s_wc.rx_stale; ln = s_wc.lost_n;
        lt  = s_wc.lost_ms;
        taskEXIT_CRITICAL();
        k = snprintf(s, sizeof s,
            "wc arm=%u lost=%u wait=%u req=%u ok=%lu bad=%lu stale=%lu lostn=%lu lt=%lu stop=%lu c0=%ld txf=%lu"
            " tec=%lu rec=%lu ep=%lu bo=%lu\r\n",
            arm, lost, wait, req, (unsigned long)ok, (unsigned long)bad, (unsigned long)stale,
            (unsigned long)ln, (unsigned long)lt, (unsigned long)s_wc_stop_dt, (long)s_wc_stop_cnt,
            (unsigned long)s_wc_tx_fail,
            (unsigned long)((esr & CAN_ESR_TEC) >> CAN_ESR_TEC_Pos),
            (unsigned long)((esr & CAN_ESR_REC) >> CAN_ESR_REC_Pos),
            (unsigned long)((esr & CAN_ESR_EPVF) != 0u), (unsigned long)((esr & CAN_ESR_BOFF) != 0u));
        uart_out(s, k, (int)sizeof s);
    }
    {
        rng_hw_stats_t st;
        uint32_t       pllq = (RCC->PLLCFGR & RCC_PLLCFGR_PLLQ) >> RCC_PLLCFGR_PLLQ_Pos;

        rng_hw_get_stats(&st);                       /* diagTask가 쓰는 값. 출력용이라 동시 갱신은 허용 */
        k = snprintf(s, sizeof s,
            "rng ok=%lu seed=%lu clk=%lu rep=%lu to=%lu sr=%02lX pllq=%lu\r\n",
            (unsigned long)st.ok, (unsigned long)st.seed_err, (unsigned long)st.clk_err,
            (unsigned long)st.repeat, (unsigned long)st.timeout,
            (unsigned long)(RNG->SR & 0x67u), (unsigned long)pllq);
        uart_out(s, k, (int)sizeof s);
    }
}

void LogTask(void *argument)
{
    uint32_t  last_hb = HAL_GetTick();
    log_evt_t e;

    (void)argument;
    update_resource_did();
    for (;;) {
        /* 사건이 오면 바로, 없으면 10 ms마다 깨어나 수신 확인과 하트비트 */
        if (osMessageQueueGet(logQueueHandle, &e, NULL, pdMS_TO_TICKS(LOG_PERIOD_MS)) == osOK)
            print_evt(&e);
        poll_rx();
        rec_dump_step();
        if (HAL_GetTick() - last_hb >= 1000u && s_rec_state != REC_DUMP) {
            last_hb = HAL_GetTick();
            update_resource_did();
#if DIAG_HEARTBEAT
            heartbeat();
#endif
            HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_10);
        }
        s_alive_log++;
    }
}

/* ---------- superTask: WWDG 단계 전까지 자리만 차지 ---------- */

void SuperTask(void *argument)
{
    TickType_t wake;
    uint32_t   prev_d = 0u, prev_f = 0u, prev_l = 0u, prev_m = 0u, miss = 0u;
    uint32_t   t_ref, t_log;

    (void)argument;
    __HAL_DBGMCU_FREEZE_WWDG();             /* 디버거 정지 중에는 WWDG도 정지 */
    MX_WWDG_Init();                         /* 감독자가 준비된 뒤 WWDG 시작 (D-80) */
    t_ref = t_log = HAL_GetTick();
    wake  = xTaskGetTickCount();

    for (;;) {
        uint32_t now, d, f, l, m;

        vTaskDelayUntil(&wake, pdMS_TO_TICKS(SUP_PERIOD_MS));
        now = HAL_GetTick();
        d = s_alive_diag;
        f = s_alive_fault;
        l = s_alive_log;
        m = s_alive_motor;
        if (l != prev_l)
            t_log = now;

        if (miss == 0u) {
            if (d == prev_d)                miss |= WDG_MISS_DIAG;    /* 1 ms마다 깨어나므로 20 ms면 여러 번 */
            if (f == prev_f)                miss |= WDG_MISS_FAULT;   /* 10 ms 주기: 20 ms에 1~3번 */
            if (now - t_log > LOG_ALIVE_MS) miss |= WDG_MISS_LOG;     /* 송신 중 멈춤을 고려해 100 ms */
            if (m == prev_m)                miss |= WDG_MISS_MOTOR;   /* 5 ms 주기: 20 ms에 약 4번 */

            if (miss == 0u) {
                uint32_t gap = now - t_ref;
                (void)HAL_WWDG_Refresh(&hwwdg);
                if (gap < s_ref_min) s_ref_min = gap;
                if (gap > s_ref_max) s_ref_max = gap;
                s_wdg_ref++;
                t_ref = now;
            } else {
                volatile wdg_rec_t *w = wdg_rec();     /* 발견 기록: 재부팅 후 출력 */
                w->miss       = miss;
                w->t_detect   = now;
                w->t_last_ref = t_ref;
                w->magic      = WDG_REC_MAGIC;
                /* 이후로는 갱신하지 않는다: 마지막 갱신 후 약 49.9 ms에 WWDG 리셋 */
            }
        }
        prev_d = d;
        prev_f = f;
        prev_l = l;
        prev_m = m;
    }
}

/* ---------- 0x11 응답 후 리셋 직전 (diag.c가 호출, main.c에서 옮김) ---------- */

/* HAL을 거치지 않고 USART 레지스터에 직접 쓴다: logTask가 송신 중이면 HAL은 HAL_BUSY를 돌려준다 */
static void uart_direct(const char *s, int n)
{
    USART_TypeDef *u = huart1.Instance;

    for (int i = 0; i < n; i++) {
        while ((u->SR & USART_SR_TXE) == 0u) { }
        u->DR = (uint8_t)s[i];
    }
    while ((u->SR & USART_SR_TC) == 0u) { }   /* 마지막 글자까지 다 나간 뒤 */
}

void diag_reset_hook(uint8_t type, uint8_t tx_done, uint32_t waited_ms)
{
    char s[80];
    int  k;

    vTaskSuspendAll();   /* 다른 태스크(logTask)가 다시 실행되지 않게 */
    k = snprintf(s, sizeof s, "evt reset type=%02X tx_done=%u waited=%lu t=%lu\r\n",
                 type, tx_done, (unsigned long)waited_ms, (unsigned long)HAL_GetTick());
    if (k >= (int)sizeof s)
        k = (int)sizeof s - 1;
    uart_direct(s, k);
    NVIC_SystemReset();
}

/* ---------- 고장 처리 (D-86): 기록 후 멈춤 → WWDG 리셋 ---------- */

static void rec_fault(uint32_t cause, const char *name)
{
    volatile wdg_rec_t *w = wdg_rec();
    int i = 0;

    w->fault   = cause;
    w->t_fault = HAL_GetTick();
    if (name != NULL)
        for (; i < (int)sizeof w->task - 1 && name[i] != '\0'; i++)
            w->task[i] = name[i];
    w->task[i] = '\0';
    w->magic   = WDG_REC_MAGIC;
}

/* freertos.c의 vApplicationStackOverflowHook에서 호출. 문맥 전환 중(PendSV, 주 스택)에 실행됨 */
void app_stack_overflow(const char *name)
{
    static const char pre[] = "evt stkovf task=";

    taskDISABLE_INTERRUPTS();     /* 우선순위 5~15 차단: SysTick·PendSV도 막혀 태스크가 다시 돌지 않음 */
    rec_fault(WDG_FAULT_STKOVF, name);
    uart_direct(pre, (int)sizeof pre - 1);           /* snprintf 없이: 태스크의 newlib 상태를 믿지 않음 */
    for (int i = 0; name[i] != '\0' && i < 16; i++)
        uart_direct(&name[i], 1);
    uart_direct("\r\n", 2);
    for (;;) { }                  /* superTask가 갱신하지 못함 → WWDG 리셋 (EWI 우선순위 4는 계속 동작) */
}

/* stm32f4xx_it.c의 HardFault_Handler에서 호출. 기록만 하고 돌아간다 */
void app_hard_fault(void)
{
    rec_fault(WDG_FAULT_HARD, NULL);
}

/* WWDG 조기 경고 (카운터 0x40, 리셋 약 0.78 ms 전). FreeRTOS 함수 호출 금지 (우선순위 4) */
void HAL_WWDG_EarlyWakeupCallback(WWDG_HandleTypeDef *hwwdg)
{
    volatile wdg_rec_t *w = wdg_rec();

    (void)hwwdg;
    w->t_ewi = HAL_GetTick();
    w->magic = WDG_REC_MAGIC;     /* superTask 자신이 멈춘 경우에도 흔적을 남김 */
}

/* ---------- motorTask: 5 ms 고정 주기 위치 제어 (D-98) ---------- */

void MotorTask(void *argument)
{
    TickType_t wake = xTaskGetTickCount();
    uint32_t   t_prev = DWT->CYCCNT;
    uint8_t    kp_applied = 0xFFu, ki_applied = 0xFFu, first = 1u, brake = 0u;
    int32_t    cnt_prev = 0;

    (void)argument;
    win_init(&s_win, k_kp_x100[s_kp_idx] / 100.0f, 0.0f, (float)MOTOR_DUTY_MAX_PM);
    for (;;) {
        int32_t  cnt;
        uint32_t t_now, gap_us;

        vTaskDelayUntil(&wake, pdMS_TO_TICKS(MOT_PERIOD_MS));
        t_now  = DWT->CYCCNT;
        gap_us = (t_now - t_prev) / (SystemCoreClock / 1000000u);
        t_prev = t_now;
        if (!first) {
            if (gap_us < s_mot_gap_min) s_mot_gap_min = gap_us;
            if (gap_us > s_mot_gap_max) s_mot_gap_max = gap_us;
        }
        first = 0u;

        if (s_kp_idx != kp_applied || s_ki_on != ki_applied) {      /* 이득 변경 반영 */
            kp_applied = s_kp_idx;
            ki_applied = s_ki_on;
            s_win.pid.kp = k_kp_x100[kp_applied] / 100.0f;
            s_win.pid.ki = ki_applied ? KI_ON : 0.0f;
            pid_reset(&s_win.pid);
        }

        if (s_cnt_reset_req) {                                       /* D-134: 새 명령보다 먼저 */
            s_cnt_reset_req = 0u;
            if (s_win.mode == WIN_OFF) {                             /* 제어 중 0점 이동 금지 */
                motor_count_reset();
                cnt_prev = motor_count();                            /* 다음 5 ms 변화량이 튀지 않게 */
            }
        }

        if (s_req.pending) {                                         /* faultTask 요청 반영 */
            uint8_t mode, rec;
            int16_t duty, target;

            taskENTER_CRITICAL();
            mode = s_req.mode;  rec = s_req.rec;
            duty = s_req.duty;  target = s_req.target;
            s_req.pending = 0u;
            taskEXIT_CRITICAL();

            win_set_mode(&s_win, (win_mode_t)mode);
            s_win.duty_cmd  = duty;
            s_win.target_pm = target;
            pinch_reset(&s_pinch);                           /* 새 명령: 출발 판정 제외부터 다시 (D-142) */
            s_pinch_flag = 0u;                               /* D-144: 새 명령에서만 해제 */
            if (rec && s_rec_state != REC_DUMP) {
                s_rec_tgt  = target;
                s_rec_from = s_win.pos_pm;
                s_rec_kp   = kp_applied;
                s_rec_ki   = ki_applied;
                s_rec_dec  = (uint8_t)motor_decay();
                s_rec_n    = 0u;
                s_rec_state = REC_RUN;
            }
        }

        {
            int      lost;
            uint32_t now_ms = HAL_GetTick(), last;

            taskENTER_CRITICAL();
            lost = wincom_poll(&s_wc, now_ms);
            last = s_wc.last_rx_ms;
            taskEXIT_CRITICAL();
            if (lost) {                                              /* REQ-SAFE-002: 이번 주기에 바로 출력 0 */
                win_set_mode(&s_win, WIN_OFF);
                brake = 1u;                                          /* D-117: 출력 0(관성) 대신 브레이크 */
                s_wc_stop_dt  = now_ms - last;
                s_wc_stop_cnt = motor_count();
            }
        }

        cnt = motor_count();
        s_mot_dcnt = cnt - cnt_prev;                                 /* D-125: 원점 설정의 정지 판정 */
        cnt_prev   = cnt;

        {
            int16_t out = win_step(&s_win, cnt, MOT_PERIOD_MS / 1000.0f);   /* 위치는 계속 갱신 */

            if (s_pinch_on && s_win.mode == WIN_POS &&
                pinch_step(&s_pinch, out, s_mot_dcnt, cnt, WIN_TRAVEL_CNT)) {
                s_win.target_pm = pinch_reverse_target(s_win.pos_pm);   /* D-141: 250‰ 연다 */
                pid_reset(&s_win.pid);
                out = win_step(&s_win, cnt, MOT_PERIOD_MS / 1000.0f);   /* 같은 주기에 역회전 */
                s_pinch_flag = 1u;
                s_pinch_cnt  = cnt;
                s_pinch_dcnt = s_mot_dcnt;
                s_pinch_ms   = HAL_GetTick();
            }

            if (brake && s_win.mode == WIN_OFF) {
                motor_brake();                                       /* 새 명령이 올 때까지 브레이크 유지 */
            } else {
                brake = 0u;                                          /* 새 명령(모드 변경)이면 해제 */
                motor_set(out);
            }
        }

        if (s_rec_state == REC_RUN) {
            s_rec_pos[s_rec_n] = s_win.pos_pm;
            s_rec_out[s_rec_n] = motor_duty();
            if (++s_rec_n >= REC_N)
                s_rec_state = REC_DONE;
        }
        s_alive_motor++;
    }
}