# 코드 출처 기록

> 코드마다 **어디서 출발했고, 무엇을 왜 바꿨으며, 무엇을 직접 확인했는지**를 기록한다. 블로그의 "참고한 코드와 검증" 단락은 이 문서에서 옮겨 쓴다.
>
> 기록 형식: 코드 / 기준 자료 / 기준과 같은 점 / 바꾼 점과 이유 / 직접 확인한 것 / 아직 확인하지 않은 것

---

## CAN 수신 필터와 수신 콜백 (`can_drv.c`, Day 1, 2026-12-19)

### 기준 자료

| 자료 | 위치 | 버전 |
|---|---|---|
| ST HAL CAN 드라이버 소스 | [stm32f4xx_hal_driver / Src/stm32f4xx_hal_can.c](https://github.com/STMicroelectronics/stm32f4xx_hal_driver/blob/master/Src/stm32f4xx_hal_can.c) | 드라이버 V1.8.6, 커밋 `fc6e7d8` (2026-12-16) |
| ST 공식 CAN 예제 | [STM32CubeF4 / Projects/STM324xG_EVAL/Examples/CAN/CAN_Networking/Src/main.c](https://github.com/STMicroelectronics/STM32CubeF4/blob/master/Projects/STM324xG_EVAL/Examples/CAN/CAN_Networking/Src/main.c) | 커밋 `fedbbfd` (2026-12-18) |
| ST 참조 매뉴얼 | [RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf), bxCAN 장 | 원문 대조 예정 |

### 기준과 같은 점: API와 호출 순서

**API와 호출 순서는 ST 공식 예제의 형태를 그대로 따른다.** HAL 소스 맨 위 주석인 "How to use this driver"에서 안내하는 순서와도 같다.

| 순서 | ST 예제 `CAN_Config()` | 내 코드 `can_drv_init()` |
|---|---|---|
| 1. 필터 설정 | `HAL_CAN_ConfigFilter()` | 같음 |
| 2. CAN 시작 | `HAL_CAN_Start()` | 같음 |
| 3. 수신 알림 켜기 | `HAL_CAN_ActivateNotification(..., CAN_IT_RX_FIFO0_MSG_PENDING)` | FIFO0 + FIFO1 |
| 4. 콜백에서 꺼내기 | `HAL_CAN_RxFifo0MsgPendingCallback()` 안에서 `HAL_CAN_GetRxMessage()` | 같음, FIFO1 콜백 추가 |
| 필터 기본값 | `FilterBank = 0`, `FilterScale = CAN_FILTERSCALE_32BIT`, `SlaveStartFilterBank = 14` | 같음 |

### 바꾼 점과 이유: 설계 결정 D4

**필터 방식, FIFO 분리, 콜백 처리 방식은 프로젝트의 설계 결정 D4(하드웨어 필터 + FIFO 분리 + ISR은 기록만)에 맞춰 변경했다.**

| ST 예제 | 내 코드 | 이유 |
|---|---|---|
| `CAN_FILTERMODE_IDMASK` + ID·마스크 모두 0 → 모든 ID 통과 | `CAN_FILTERMODE_IDLIST` + `0x7E0`, `0x7DF`만 | 진단 ID가 아니면 인터럽트 자체가 발생하지 않도록 |
| 필터 1개, FIFO0만 사용 | 뱅크 0 → FIFO0(`0x7E0`), 뱅크 1 → FIFO1(`0x7DF`) | 수신을 분리하고 FIFO마다 다른 인터럽트 우선순위를 설정하기 위해 (2주차 창문 명령 대비) |
| 콜백 안에서 바로 처리 (LED 표시) | 기록하고 링 버퍼에 넣은 뒤 바로 반환 | ISR을 짧게 유지하고 처리는 메인 루프에서 수행 |
| `HAL_CAN_GetRxMessage()` 실패 시 `Error_Handler()`로 멈춤 | 실패하면 반환만 함 | 수신 하나의 실패로 ECU 전체가 멈추지 않도록. 한계: 실패 횟수는 집계하지 않음 |
| Filter Match Index를 사용하지 않음 | `FilterMatchIndex`를 프레임과 함께 저장 | 어느 필터에 걸렸는지 실험으로 확인하기 위해 |
| (없음) | 프레임마다 ISR 수신 순번 `n` 기록 | 손실 시험에서 메인 루프가 카운터를 초기화해도 ISR 수신 수를 정확히 계산하기 위해 |

### 직접 확인한 것 (HAL 소스 기준)

1. **`id << 5`의 앞 절반:** `HAL_CAN_ConfigFilter()`는 32비트 스케일일 때 `FR1 = (FilterIdHigh << 16) | FilterIdLow`로 기록한다. 즉, `FilterIdHigh`가 필터 레지스터의 위쪽 16비트(bit 31:16)가 된다.
2. **콜백 이름:** 실제 함수 이름은 `HAL_CAN_RxFifo0MsgPendingCallback`이다. HAL 주석에는 `RxFIFO0`로 표기되어 있지만 함수 이름과는 다르다.
3. **IRQ 처리:** `HAL_CAN_IRQHandler()`는 FIFO에 메시지가 남아 있으면(`RF0R`의 `FMP0 != 0`) 콜백을 한 번 호출하고 반환한다. 한 번에 하나씩 꺼내는 구조다.
4. **수신 방식의 다른 선택지:** HAL 주석은 "콜백에서 바로 꺼내기" 외에도 "알림을 끄고 나중에 꺼낸 뒤 다시 켜기"를 안내한다. 2주차 RTOS 이전 시 검토할 수 있다.

### 실험으로 확인한 것 (2026-12-19, Pi `cansend`/`cangen` + miniterm)

| 항목 | 실험 | 결과 |
|---|---|---|
| `0x7E0` → FIFO0, `0x7DF` → FIFO1 | `cansend can0 7E0#...`, `cansend can0 7DF#...` | `FIFO0 cnt=1 id=0x7E0 fmi=0`, `FIFO1 cnt=1 id=0x7DF fmi=0` |
| FMI는 FIFO마다 따로 번호를 매긴다 | 위 두 프레임의 FMI 비교 | 뱅크 0(FIFO0)과 뱅크 1(FIFO1) 모두 FMI 0 → FIFO별 번호 매기기와 일치 |
| 진단 ID가 아닌 프레임은 하드웨어에서 버린다 | `cangen can0 -I 123 -L 8 -n 1000 -g 1` | 수신 카운터 변화 없음 (콜백 0회) |
| `FilterIdLow = 0`이면 RTR 프레임이 걸러진다 | `cansend can0 7E0#R` | 수신 카운터 변화 없음 |
| 필터와 상관없이 STM32가 ACK를 보낸다 | 위 실험 후 Pi `ip -details -statistics link show can0` | TX 1,003개, TX errors 0, bus-errors 0, ERROR-ACTIVE 유지 |
| 버스 사용률 약 90%에서도 수신 FIFO가 넘치지 않는다 | 1,000개 × 간격 0 ms (버스 기록 0.248 s) | `isr` 1,000, `fovr` 0 |

### 아직 확인하지 않은 것

| 항목 | 확인 방법 |
|---|---|
| `id << 5`의 뒤 절반: 표준 ID(STID[10:0])가 필터 레지스터 bit 31:21에 위치 | RM0090 bxCAN 장, 필터 뱅크 레지스터 구성 그림 (실험상으로는 이 배치로 필터가 정확히 동작함) |
| FMI 번호 규칙의 문서 근거 | RM0090 "Filter match index" 절 |
| FIFO에 메시지가 남아 있으면 인터럽트가 다시 들어오는지 | RM0090 "Receive FIFO" 절 |

### 블로그에 옮길 문장 (초안)

> CAN 수신 코드에서 API와 호출 순서는 ST 공식 예제(`CAN_Networking`)의 형태를 그대로 따랐고, 필터 방식(모든 ID 통과 → 진단 ID만 리스트로), FIFO 분리(FIFO0 하나 → 물리 요청은 FIFO0, 기능 요청은 FIFO1), 콜백 처리 방식(콜백에서 처리 → 기록만 하고 반환)은 설계 결정 D4에 맞춰 변경했다. 코드는 ST HAL 소스와 공식 예제로 대조했고, 필터 레지스터 배치와 FMI 번호 규칙은 RM0090과 실제 버스 실험으로 확인했다.

(마지막 문장은 RM0090 대조를 마친 뒤 결과에 맞게 수정한다.)

---

## candump 로그 파서 (`analysis/parse_log.py`, Day 1, 2026-12-19)

### 기준 자료

| 자료 | 위치 | 버전 |
|---|---|---|
| python-can `CanutilsLogReader` 소스 | [python-can / can/io/canutils.py](https://github.com/hardbyte/python-can/blob/main/can/io/canutils.py) | python-can 4.6.1 |
| candump `-L` 로그 형식 | [can-utils / candump.c](https://github.com/linux-can/can-utils/blob/master/candump.c) | 대조 예정 |

### 기준과 같은 점

- 로그 한 줄을 직접 자르지 않고 `can.CanutilsLogReader(path)`로 `can.Message`를 하나씩 읽는다. 시각(`timestamp`), ID(`arbitration_id`), `dlc`, `data`, `is_remote_frame`, `is_error_frame`은 python-can이 해석한 값을 그대로 사용한다.

### 바꾼 점과 이유

| 기준 | 내 코드 | 이유 |
|---|---|---|
| `can.Message` 객체의 나열 | pandas DataFrame으로 변환 (`t`, `id`, `dlc`, `data`, `rtr`, `err`, `t_rel`) | 응답 시간·간격·손실률을 표 계산(groupby, diff)으로 구하기 위해 |
| 절대 시각 | 첫 프레임 기준 상대 시각 `t_rel` 추가 | 그래프 가로축을 0초부터 표시하기 위해 |

### 직접 확인한 것

1. `CanutilsLogReader`는 `(시각) 채널 ID#데이터` 형식을 읽고, `#R`은 원격 프레임(RTR), ID가 3자리를 넘으면 확장 ID로 처리한다 (소스의 `__iter__`).
2. 샘플 로그(Day 1 ISO-TP 시험 프레임 + `7E0#R`)로 실행해 ID별 개수(0x123 1, 0x321 3, 0x7E0 1)가 맞게 나옴.
3. Pi에서 기록한 실제 로그로 확인 (2026-12-19):
   - `day1_isotp.log`: 프레임 3개, 기간 11.467 s, 0x7DF 1 / 0x7E0 2 (RTR 포함)
   - 고부하 시험 로그 9개: 프레임 수가 모두 송신 수와 같음 (1,000개 × 6개, 96개 × 2개, 1,001개 × 1개)

### 아직 확인하지 않은 것

| 항목 | 확인 방법 |
|---|---|
| 에러 프레임이 로그에 어떻게 기록되고 `err`가 True가 되는지 | Day 2 이후 버스 오류 시험 |

---

## 수신 손실 시험: 순번 확인 소비자와 순번 송신기 (Day 1, 2026-12-19)

### 기준 자료

| 자료 | 위치 | 버전 |
|---|---|---|
| python-can `SocketcanBus.send()` | [python-can / can/interfaces/socketcan/socketcan.py](https://github.com/hardbyte/python-can/blob/main/can/interfaces/socketcan/socketcan.py) | python-can 4.6.1 |
| Cortex-M4 DWT 사이클 카운터 정의 (`DWT->CYCCNT`, `CoreDebug->DEMCR`) | 프로젝트 안의 `Drivers/CMSIS/Include/core_cm4.h` | CubeMX가 넣은 CMSIS |
| bxCAN 수신 FIFO 오버런 플래그 (`CAN_RF0R_FOVR0`) | 프로젝트 안의 `stm32f407xx.h`, RM0090 bxCAN "Receive FIFO" 절 | 대조 예정 |

### 기준과 같은 점

- 송신은 `can.Bus(interface="socketcan", channel="can0")`와 `bus.send(msg, timeout=...)`를 그대로 사용한다.
- 소스에서 확인한 동작: `timeout`을 주면 송신 큐에 자리가 날 때까지 해당 시간만큼 기다리고, 끝내 자리가 없으면 `can.CanOperationError("Transmit buffer full")`을 발생시킨다. `timeout`이 없으면 바로 실패할 수 있다.

### 바꾼 점과 이유

| 항목 | 내 코드 | 이유 |
|---|---|---|
| 송신 데이터 | 앞 4바이트에 순번(리틀 엔디언 uint32) | 수신 측에서 순번의 빈틈으로 손실 프레임 수를 직접 계산할 수 있도록 |
| 받는 쪽 처리 시간 | `WORK_US`만큼 바쁜 대기 | 이후 ISO-TP·UDS 처리 시간을 모사해 처리 지연 상황을 재현하기 위해 |
| 카운터 | ISR 수신 수, 메인 루프 처리 수, 순번 빈틈 수, 링 버퍼 버림 수·최대 사용량, FIFO 오버런 횟수 | 손실이 하드웨어(FIFO)에서 발생했는지 소프트웨어에서 발생했는지 구분하기 위해 |
| ISR 수신 수 계산 | 순번 0 처리 시 프레임의 ISR 수신 순번 `n`으로 기준값(`isr_base`) 설정 | 초기에는 메인 루프에서 카운터를 0으로 초기화해 ISR이 이미 센 첫 프레임이 누락됐음. 수정 후 `isr` = 송신 수 |
| 비교 방법 | `USE_RING` 값 하나로 링 버퍼 사용 여부 전환 | 나머지 코드를 동일하게 유지하고 조건 하나만 변경하기 위해 |

### 실험으로 확인한 것 (2026-12-19)

| 항목 | 결과 |
|---|---|
| 손실 위치 구분 | 모든 조건에서 `isr` = 송신 수, `fovr` = 0 → 손실은 모두 소프트웨어 |
| 바쁜 대기 1 ms가 실제로 약 1 ms인지 (간접) | 링 버퍼 미적용 0 ms: 버스 0.248 s 동안 `proc` 246. 링 버퍼 적용: 248 + 64 = 312와 측정값 312 일치 |
| 순번 빈틈(`lost`)의 한계 | 마지막 프레임 손실은 셀 수 없음. 링 버퍼 적용 0 ms에서 `lost` 685 < `drop` 688, 순번 1000 프레임을 추가로 보내자 `lost` 688 |
| 같은 조건에서 결과가 같은지 | 링 버퍼 적용 0 ms 2회 모두 `proc` 312 / `drop` 688 / `last` 996 |
| 메인 루프에서 FOVR0을 폴링하면 오버런을 잡는가 | 잡지 못함. ISR 지연 시험에서 ISR 안 `RF0R` 누적값 0x1B(FOVR0 켜짐), 메인 루프 `RF0R` 0x00. 확인을 ISR(FIFO 꺼내기 전)로 옮기자 96회 검출 |

### 아직 확인하지 않은 것

| 항목 | 확인 방법 |
|---|---|
| ST-LINK 없이도 DWT 사이클 카운터가 정확히 동작하는지 (직접 측정) | 바쁜 대기 전후 `HAL_GetTick()` 차이를 1,000회 누적해 비교 |
| `RF0R`에 1을 써서 FOVR0만 지울 때 다른 비트에 영향이 없는지 | RM0090 CAN_RF0R 레지스터 설명 |
| 32개 몰림 3회의 회차별 값 | 1초 요약 출력에 회차 번호 추가 |
| FIFO 해제 시 하드웨어에서 FOVR0이 자동으로 해제되는지 | `HAL_CAN_GetRxMessage()` 직후 ISR에서 `RF0R`을 읽어 상태 확인. RM0090의 Receive FIFO 절 및 STM32F40x 에라타 대조 |

---

## 수신 링 버퍼 (`ringbuf.c`, Day 1, 2026-12-19)

### 기준 자료

| 자료 | 위치 | 버전 |
|---|---|---|
| Linux 커널 문서 "Circular Buffers" | [kernel.org / core-api / circular-buffers](https://www.kernel.org/doc/html/latest/core-api/circular-buffers.html) | latest (2026-12-18 기준 사본) |
| `__DMB()` 정의 | 프로젝트 안의 `Drivers/CMSIS/Include/cmsis_gcc.h` | CubeMX가 넣은 CMSIS |

### 기준과 같은 점

- 생산자(ISR)만 head를, 소비자(메인 루프)만 tail을 움직인다. 생산자와 소비자가 하나씩이면 양쪽을 하나의 잠금으로 묶지 않아도 된다.
- 크기를 2의 거듭제곱으로 설정해 나머지 연산 대신 비트 AND(`& (SIZE-1)`)로 위치를 계산한다.
- 순서 보장: 생산자는 데이터를 쓴 **뒤** head를 갱신하고, 소비자는 head를 읽은 **뒤** 데이터를 읽고, 다 읽은 **뒤** tail을 갱신한다. 커널 문서의 release/acquire 순서와 같은 위치에 `__DMB()`를 둔다.

### 바꾼 점과 이유

| 커널 문서 | 내 코드 | 이유 |
|---|---|---|
| head·tail을 매번 `& (size-1)`로 감아 저장, 한 칸을 항상 비워 가득 참과 빔을 구분 | head·tail을 감지 않고 계속 증가(uint32), 위치만 `& (SIZE-1)`로 계산. `head - tail`이 개수 | 64칸을 모두 사용할 수 있고, 개수 계산이 뺄셈 하나로 끝남. uint32 넘침은 뺄셈에서 자연히 맞음 (2의 거듭제곱 크기 전제) |
| `smp_store_release()`, `smp_load_acquire()` (다중 CPU용) | Cortex-M `__DMB()` | 단일 코어에서 ISR과 메인 루프 사이의 순서 보장. 컴파일러가 순서를 바꾸지 못하게 하는 역할이 큼 (추정) |
| 생산자·소비자 각각 spinlock으로 감싼 예제 | 잠금 없음 | 생산자 1개(ISR), 소비자 1개(메인 루프) |
| 가득 찼을 때의 정책은 사용자 몫 | **새 프레임을 버리고 `dropped`를 집계** | 이미 쌓인 프레임의 순서를 지켜 ISO-TP 재조립이 덜 깨지도록. 버린 개수는 숫자로 기록 |
| (없음) | 최대 사용량 `hwm` 기록 | 링 버퍼 크기를 측정값으로 정하기 위해 |

### 실험으로 확인한 것 (2026-12-19, `USE_RING 1`)

| 항목 | 결과 |
|---|---|
| 가득 차면 새 프레임을 버리고 센다 | 1,000개 × 0 ms: `proc` 312 + `drop` 688 = `isr` 1,000 |
| `hwm`이 64를 넘지 않는다 | 최대 64 |
| 순간 몰림을 흡수한다 | 32개 × 0 ms: 손실 0, `hwm` 24 (계산값 32 − 약 8 = 24와 일치) |
| 송신 간격의 불균일을 흡수한다 | 1,000개 × 1 ms: 링 버퍼 미적용 시 3개 손실 → 적용 시 0, `hwm` 5 |
| 지속적인 과부하는 막지 못한다 | 1,000개 × 0 ms: 손실률 75.4% → 68.8% |
| 통계 초기화와 ISR의 순서 | `USE_RING 0` 펌웨어(꺼내는 쪽 없음) 3회차 `drop` 31: 순번 0이 버려진 뒤 메인 루프가 통계를 초기화함 |
| 메모리 비용 | bss +3,128 B = 링 버퍼 2개 3,104 B (`s_rb` `0xc20`) + 손실 시험 변수 24 B. 프레임 구조체 24 B는 `g_last_rx` `0x30`(2개)으로 확인 |

### 아직 확인하지 않은 것

| 항목 | 확인 방법 |
|---|---|
| `__DMB()`가 컴파일러 장벽 역할도 하는지 (`memory` clobber) | `cmsis_gcc.h`의 `__DMB` 정의 확인 |
| `__DMB()`를 빼면 실제로 문제가 생기는지 | 단일 코어 Cortex-M4에서는 재현이 어려울 수 있음 (추정). 역어셈블로 명령 순서 비교 |
| 메인 루프가 꺼내는 도중 ISR이 들어오는 경우 | 꺼내기 중간에 일부러 지연을 넣은 시험 |
| 가득 참 정책(새 프레임 버리기)이 ISO-TP에 더 나은지 | Day 2 멀티 프레임 폭주 시험 |

---

## 손실률 그래프 (`analysis/plot_loss.py`, Day 1, 2026-12-19)

### 기준 자료

| 자료 | 위치 | 버전 |
|---|---|---|
| matplotlib 공식 갤러리 "Grouped bar chart with labels" | [matplotlib.org / gallery / barchart](https://matplotlib.org/stable/gallery/lines_bars_and_markers/barchart.html) | 페이지 표기 3.11.2 (Pi 설치 버전과 같음) |

### 기준과 같은 점

- `plt.subplots(layout="constrained")` → `ax.grouped_bar(dict, tick_labels=..., group_spacing=1)` → `bar_containers`마다 `ax.bar_label(padding=3)` 순서.

### 바꾼 점과 이유

| 기준 | 내 코드 | 이유 |
|---|---|---|
| `plt.show()` | `matplotlib.use("Agg")` + `fig.savefig()` | 화면 없는 Pi에서 파일로 저장 |
| 기본 색 | `colors=` 지정, 위·오른쪽 테두리 제거, 옅은 가로 격자 | 두 조건을 색으로 구분하고 막대 값에 눈이 가도록 |
| 값 그대로 표시 | `fmt="%.1f%%"` | 손실률(%)로 표시 |
| (해당 없음) | 링 버퍼 쪽 값은 `lost`가 아니라 `drop` | 순번 빈틈으로는 마지막 프레임 손실을 셀 수 없음 (순번 1000 표시 프레임 시험으로 확인) |
| (해당 없음) | 라벨은 영어 | Pi 기본 글꼴에 한글이 없어 깨질 수 있음 (추정) |

### 직접 확인한 것

- matplotlib 3.11.0에서 실행해 그림이 저장되고 막대 값(75.4 / 68.8 / 0.3 / 0 / 0 / 0 / 71.9 / 0 %)이 `day-1.md` ③ 결과 표와 같음을 확인.

### 아직 확인하지 않은 것

| 항목 | 확인 방법 |
|---|---|
| `grouped_bar`가 어느 버전에 추가됐는지 | matplotlib 변경 기록(What's new). 이전 버전에서는 동작하지 않을 수 있음 (추정) |

---

## ISO-TP (`isotp.c`, Day 2, 2026-12-20)

### 기준 자료

| 자료 | 위치 | 버전 |
|---|---|---|
| Linux 커널 ISO-TP 소스 | [net/can/isotp.c](https://github.com/torvalds/linux/blob/master/net/can/isotp.c) | master, 커밋 `1e61db4` (2026-12-20) |
| Linux 커널 ISO-TP 헤더 | [include/uapi/linux/can/isotp.h](https://github.com/torvalds/linux/blob/master/include/uapi/linux/can/isotp.h) | 동일 커밋 기준 |
| Linux 커널 ISO-TP 문서 | [iso15765-2.rst](https://docs.kernel.org/networking/iso15765-2.html) | 열람일: 2026-12-20 |
| ISO 15765-2 요약 자료 | [Wikipedia](https://en.wikipedia.org/wiki/ISO_15765-2) | 표준 원문 미확인 |

### 기준 구현과 동일한 사항

- PCI 첫 번째 바이트의 상위 4비트를 기반으로 프레임 유형 판별(SF: `0x0`, FF: `0x1`, CF: `0x2`, FC: `0x3`)
- Classical CAN 및 Normal Addressing 기준으로 SF_DL이 0이거나 실제 가용 데이터 길이를 초과하는 경우 해당 프레임 폐기(`isotp_rcv_sf`)
- SF 수신 시 진행 중인 멀티 프레임 수신 중단 및 수신 상태 초기화(`isotp_rcv_sf`의 상태 초기화 로직)
- 기본 패딩 값 `0xCC` 및 FC 수신 대기 타임아웃 1초 적용(`isotp.h`, `ISOTP_FC_TIMEOUT`)

### 기준 구현과의 차이 및 설계 근거

| Linux 커널 구현 | 프로젝트 구현 | 설계 근거 |
|---|---|---|
| Socket, `hrtimer`, `skb` 사용 | CAN 송신 기능은 함수 포인터로 주입하고, 현재 시각은 함수 인자(`now_ms`)로 전달받으며, `isotp_poll()`에서 타임아웃 만료 시점 확인 | HAL 의존성 제거(D5) 및 호스트 기반 단위시험 지원(D20) |
| 필요한 경우 수신 버퍼 동적 확장 | 구조체 내부에 256 B 크기의 고정 버퍼 할당, 수신 용량 초과 시 FC(OVFLW) 전송 | 동적 메모리 할당 배제 및 메모리 사용량 고정(D15) |
| CAN FD, Extended Addressing, 32비트 FF 길이 표현 지원 | Classical CAN(최대 8바이트), Normal Addressing, 12비트 FF 길이 표현만 지원 | 대상 하드웨어(bxCAN) 및 프로젝트의 진단 통신 요구사항에 맞춰 구현 범위 제한 |
| 고해상도 타이머(`hrtimer`)를 활용하여 µs 단위의 STmin 처리 | 1 ms 해상도의 시간 카운터(`HAL_GetTick()`) 사용. STmin `0xF1~0xF9`는 1 ms로 올림하고, 0이 아닌 전송 간격에는 1틱의 보정 시간 추가 | ms 단위 시간 카운터의 양자화 오차로 인해 `now + gap`만으로는 실제 대기 시간이 설정된 간격보다 최대 1 ms 미만으로 짧아질 수 있음. 단위시험 작성 과정에서 해당 문제를 발견하고 보정 로직 적용 후 총 81개 검증 항목 통과 |
| FC(CTS) 수신 후 CAN 프레임의 송신 완료(Echo)를 기반으로 후속 CF 전송 | `isotp_poll()` 호출당 최대 1개의 CF 전송. CAN 송신 요청 실패 시 동일한 CF 재시도 | bxCAN의 송신 메일박스 용량(3개) 고려 및 SN 연속성 유지. SN 불일치 시 수신 측에서 메시지 재조립을 중단하므로 송신 요청 성공 여부에 따라 SN 갱신 |
| 송신 오류 원인을 소켓 오류 코드(`ECOMM`, `EMSGSIZE`, `EBADMSG`)로 전달 | 오류 유형별 카운터(`err_timeout_bs`, `err_fc_ovflw`, `err_fc_bad`)를 통해 구분 | 소켓 인터페이스가 없는 임베디드 환경에서 오류 유형별 발생 횟수를 기록하여 장애 원인 분석 지원 |

### 검증 완료 사항

- **단위시험 (macOS 호스트, 82개 항목 모두 통과)**
  - 수신: SF·FF·CF 수신, FC 송신 및 BS 기반 수신 흐름 제어, SN 불일치 및 순환(15 → 0) 처리, N_Cr 타임아웃
  - 송신: SF·FF·CF 송신, STmin 기반 CF 전송 간격 제어, BS 기반 FC 수신 대기, FC(WT) 처리 및 N_Bs 타임아웃,
    FC(OVFLW) 및 예약된 Flow Status 처리, CAN 송신 요청 실패 시 재시도
  - 시각: Tick Counter 오버플로우(약 49.7일) 경계에서의 마감 시각 판정
- **시험 보완 이력**
  - 80 → 81개: STmin 간격 수정에 맞춰 CF 전송 시점 확인 수정. ms 시계의 내림 때문에 STmin보다 최대 1 ms 일찍 보낼 수 있어,
    0이 아닌 간격에 1틱을 더 기다리도록 변경하고 마감 직전(+20틱)에는 보내지 않는지 확인 추가
  - 81 → 82개: 마감 시각 판정을 단순 크기 비교(`now_ms >= deadline`)로 바꾼 변이 시험(Mutation Testing)이 기존 시험을 모두 통과함을 발견.
    "시각은 넘침 전, 마감은 넘침 후" 구간 확인을 추가해 해당 변이를 검출하도록 보완
- **Linux 커널 구현 대조**
  - FC 송신 시 블록 카운터 초기화 (`isotp_send_fc`)
  - 수신 대기 상태가 아닐 때 CF·FC 폐기 (`isotp_rcv_cf`, `isotp_rcv_fc`)
  - 마지막 CF에 한해 8바이트보다 짧은 프레임 허용 (`isotp_rcv_cf`)
  - 예약된 STmin 값에 127 ms 적용 (`isotp_rcv_fc`)
  - 기본 설정에서 최초 FC 수신 시에만 BS·STmin 설정 (`isotp_rcv_fc`)
- **펌웨어 빌드 및 링크**
  - `isotp.c.obj` 생성 확인 (text 1,988 B)
  - 아직 호출하는 곳이 없어 `--gc-sections`로 최종 ELF에서 제거됨 (`nm` 결과 ISO-TP 심볼 없음)
  - 펌웨어 메모리 사용량은 Day 1과 동일 (text 16,088 / data 92 / bss 5,204)
- **메모리 (ARM 타깃, `arm-none-eabi-gcc -mcpu=cortex-m4`)**
  - `sizeof(isotp_t)` 592 B, `sizeof(isotp_config_t)` 20 B (`nm -S`)
  - `-fno-short-enums` 적용 시 `sizeof(isotp_t)` 600 B
  - 호스트(616 B)와의 차이: 포인터 크기(8 B → 4 B), 정렬 및 패딩, `enum` 크기(1 B / 4 B)
  - 스택(`isotp.c.su`, Debug 빌드): 최장 경로 `isotp_on_can_rx → rx_ff/rx_cf → send_fc → send_frame` 120 B
    (`_Min_Stack_Size` 1 KB의 약 11.7%, `can_tx`(HAL)·라이브러리 함수 제외)

### 미검증 사항 및 검증 계획

| 검증 항목 | 검증 방법 |
|---|---|
| Linux 커널의 1초 타임아웃 설정과 ISO 15765-2의 N_Bs 및 N_Cr 타이밍 요구사항 간의 일치 여부 | ISO 15765-2 표준 원문 또는 신뢰할 수 있는 기술 자료 대조 |
| Raspberry Pi의 `can-isotp`와 구현한 ISO-TP 모듈 간의 상호운용성 | 보드 복구 후 실제 CAN 버스 기반 ISO-TP 에코 시험 수행 |
| ISO-TP 모듈을 메인 루프에 연결한 이후의 실제 Flash·RAM 사용량 증가분 및 함수별 스택 사용량 | 연결 전후 `arm-none-eabi-size` 결과 비교, `arm-none-eabi-nm --size-sort -S`로 함수·변수별 크기 확인, `isotp.c.su`로 함수별 스택 사용량 확인 |

**Day 6 보드 검증 (2026-12-24)**
- 커널 `can-isotp`와의 상호운용성: 7개의 CF로 구성된 응답에 대해 STmin=0xF5, 0x05(TXFP=0) 및 STmin=0x00(TXFP=1) 조건에서 각각 30/30 정상 수신을 확인하였다.
- STmin 준수: TXFP=0 조건에서 측정한 540개의 CF 전송 간격 중 STmin 위반은 0건이었다. STmin이 0이 아닌 조건에서는 1 ms 단위의 시간 처리 및 1틱 추가 대기 보정으로 인해 구현상 적용된 대기 시간보다 평균 약 0.9 ms 긴 전송 간격이 측정되었다.
- 발견 사항: bxCAN의 TXFP=0 설정에서는 동일한 CAN ID를 사용하는 CF 간 송신 메일박스 우선순위에 의해 SN 순서가 역전될 수 있음을 확인하였다(STmin=0, CF 7개). ISO-TP 모듈의 문제를 CAN 드라이버의 송신 우선순위 설정 문제로 좁혔으며, TXFP=1로 변경하여 해결하였다. 참조: RM0090의 bxCAN 송신 우선순위 설정(`CAN_MCR.TXFP`).
- 미검증 항목: 최대 길이 응답(256 B)의 전송 순서 및 수신 성공 여부, N_Bs·N_Cr 타이밍에 대한 표준 원문 대조.

---

## UDS 디스패처 (`uds.c`, Day 3, 2026-12-21)

### 기준 자료

- [AUTOSAR SWS Diagnostic Communication Manager R20-11](https://www.autosar.org/fileadmin/standards/R20-11/CP/AUTOSAR_SWS_DiagnosticCommunicationManager.pdf) 7.5.4절
  - 요청 검증 순서(`SWS_Dcm_01535`) 및 NRC 관련 요구사항
  - 긍정 응답 억제(`SWS_Dcm_00200`~`SWS_Dcm_00204`)
  - 기능 주소 기반 NRC 억제(`SWS_Dcm_00001`)
- [py-uds 시간 파라미터](https://uds.readthedocs.io/en/latest/pages/knowledge_base/time_parameters.html): S3Server 설정값(5,000 ms)
- [py-uds 서비스 형식](https://uds.readthedocs.io/en/latest/pages/knowledge_base/service.html): DiagnosticSessionControl(`0x10`)의 긍정 응답 형식 및 P2Server_max(1 ms 단위), P2*Server_max(10 ms 단위) 인코딩 방식
- ISO 14229-1 원문은 유료 문서로, 직접 확인하지 못했다.

### 기준 자료와의 공통점

- SID 지원 여부(`0x11`) → 현재 세션에서의 서비스 허용 여부(`0x7F`) → 보안 수준 충족 여부(`0x33`, 구현 예정) → 요청 형식 및 서브 기능 검증 순으로 판정하고, 최초로 충족하지 못한 검증 조건에 해당하는 NRC를 반환한다.
- 긍정 응답 억제 비트가 설정된 경우 긍정 응답을 억제하며, 해당 비트를 제외한 값으로 서브 기능을 식별한다.
- 기능 주소 기반 요청의 처리 결과가 NRC `0x11`, `0x12`, `0x31`, `0x7E`, `0x7F` 중 하나에 해당하는 경우 부정 응답을 억제한다.
- DiagnosticSessionControl(`0x10`)의 긍정 응답은 `50 <세션> <P2Server_max 2B, 1 ms 단위> <P2*Server_max 2B, 10 ms 단위>` 형식으로 구성한다.

### 구현 차이점 및 설계 근거

| 항목 | 기준 자료 | 본 프로젝트의 구현 방식 | 설계 근거 |
|---|---|---|---|
| 응답 송신 | AUTOSAR Dcm은 PduR을 통해 응답 송신 | `uds_handle()`은 응답 버퍼에 응답 데이터를 기록하고 송신 여부(1/0)를 반환 | 단위시험에서 응답 바이트를 직접 비교할 수 있도록 구성. 실제 송신은 메인 루프에서 ISO-TP 계층을 통해 수행 |
| 시간 관리 | 내부 타이머 기반 관리 | `now_ms` 인자를 통해 현재 시각을 주입하고, `uds_poll()`에서 S3 타이머 만료 여부 판정 | Day 2와 동일한 시각 주입 방식을 적용하여 실제 대기 시간 없이 S3 타임아웃 및 시간 카운터 오버플로우 검증 |
| S3 타이머 재시작 시점 | ISO 14229-2의 세부 규칙 미확인 | 부정 응답이 발생하는 요청을 포함하여 모든 처리 대상 요청에서 만료 시각 갱신 | 오류가 포함된 요청도 Tester의 통신 지속 여부를 나타내는 신호로 판단 (`decisions.md` 참고) |
| 보안 수준 검사 | `SWS_Dcm_00217` | 현재 구현 범위에서 제외 | SecurityAccess는 Day 16 구현 범위에 해당 |
| 형식 검사 세부 순서 | 참고 사양서에서 명시적인 근거를 확인하지 못함 | 최소 요청 길이 → 서브 기능 지원 여부 → 서브 기능의 세션 허용 여부 → 전체 요청 길이 | 최소 길이 충족 이후 서브 기능 관련 오류를 전체 길이 오류보다 우선하여 반환하는 것이 원인 식별에 유리하다고 판단 (설계 가정) |
| 서비스 정의 테이블 | Dcm 설정 정보를 기반으로 구성 | `static const` 기반 서비스 정의 테이블을 직접 작성 | 현재 구현 대상 서비스가 2개이므로 별도의 설정 생성 도구를 사용하지 않음. 테이블 주석에 요구사항 ID(`REQ-DIAG-xxx`)를 연결하여 추적성 확보 |

### 검증 완료 사항

- 호스트 단위시험(MacBook)의 총 40개 검증 항목 통과 (`tests/test_uds.c`)
  - DiagnosticSessionControl(`0x10`): 진단 세션 전환, 긍정 응답 형식, 긍정 응답 억제 비트 설정 시에도 정상적인 세션 전환 수행
  - S3 타이머: 만료 1 ms 전 세션 유지, 만료 시점의 기본 진단 세션 복귀, TesterPresent 수신에 따른 만료 시각 갱신, 기본 진단 세션에서의 타임아웃 미발생, 시간 카운터 오버플로우 경계 조건 검증(현재 시각은 오버플로우 이전이고 만료 시각은 오버플로우 이후인 구간 포함)
  - NRC 판정: 단일 오류 조건에 대한 NRC 반환, 복합 오류 조건에 대한 판정 우선순위, 기능 주소 기반 NRC 억제
- 변이 시험(Mutation Testing)을 통한 단위시험의 결함 검출 능력 확인
  - `time_reached()`의 판정 로직을 단순 크기 비교 방식으로 변경했을 때 오버플로우 경계 조건 시험이 실패함을 확인
  - S3 타이머 재시작 로직을 제거했을 때 S3 관련 단위시험이 실패함을 확인

### 미검증 사항 및 검증 계획

| 검증 항목 | 검증 방법 |
|---|---|
| 형식 검사 세부 판정 순서 및 부정 응답이 발생하는 요청에 대한 S3 타이머 재시작 정책의 ISO 14229-1/-2 적합성 | 표준 원문 또는 신뢰할 수 있는 기술 자료와 대조 |
| 실제 보드에서의 S3 타임아웃에 따른 기본 진단 세션 복귀 시점 | 보드 복구 이후 `candump` 타임스탬프와 세션별 접근 조건이 설정된 후속 요청의 응답을 비교하여 복귀 시점의 범위 확인 |
| `udsoncan` 클라이언트와의 상호운용성 | Day 4 Tester 구현 이후 `udsoncan`을 통해 동일한 진단 요청을 전송하고 응답 해석 결과를 교차 검증 |

---

## DID 표 (`did.h`, `did.c`)

### 기준 자료

- [AUTOSAR SWS Diagnostic Communication Manager R20-11](https://www.autosar.org/fileadmin/standards/R20-11/CP/AUTOSAR_SWS_DiagnosticCommunicationManager.pdf): DID 설정(`DcmDspDid`, `DcmDspData`) 및 읽기 콜백(`ReadData`) 구조
- [driftregion/iso14229](https://github.com/driftregion/iso14229): C 언어로 작성된 오픈소스 UDS 서버 구현
- [udsoncan ReadDataByIdentifier](https://udsoncan.readthedocs.io/en/latest/udsoncan/services.html#readdatabyidentifier): 진단기 측 ReadDataByIdentifier 처리 방식 교차 확인

### 기준과 같은 점

- DID 번호, 데이터 길이, 읽기 함수를 하나의 항목으로 구성하여 테이블로 관리한다. 이는 AUTOSAR의 `DcmDspDid`, `DcmDspData` 및 `ReadData` 콜백 구조와 유사하다.
- DID별 읽기 허용 세션을 정의한다. 이는 AUTOSAR의 `DcmDspDidRead`에서 세션 접근 조건을 참조하는 구조와 유사하다.

### 바꾼 점과 이유

- AUTOSAR에서는 설정 도구를 통해 DID 테이블을 생성하지만, 이 프로젝트에서는 테이블을 직접 작성하고 `_Static_assert`로 데이터 길이를 검사한다. 별도의 설정 도구 없이 발생할 수 있는 설정 오류를 컴파일 단계에서 방지하기 위해서다.
- 보안 접근 조건(`DcmDspDidReadSecurityLevelRef`)은 구현 범위에서 제외했다. SecurityAccess는 Day 16에 구현할 예정이다.
- 세션 비트 정의를 `uds.c`와 분리하여 `did.h`에 별도로 정의했다. UDS 디스패처를 수정하지 않고 DID별 세션 접근 조건을 관리하기 위한 선택이다. 다만 동일한 개념의 정의가 두 모듈에 존재하므로 향후 통합 관리가 필요할 수 있다.

### 직접 확인한 것

- 호스트 `gcc`(`-std=c11 -Wall -Wextra -Werror`)와 `arm-none-eabi-gcc`(`-Os`)에서 경고 없이 컴파일되는 것을 확인했다. (작업용 환경)
- ARM 대상 컴파일 결과:
  - `sizeof(did_entry_t)`: 8 B
  - `k_dids`: 24 B, `.rodata` (`r`)
  - `s_window_pos`: 1 B, `.bss` (`b`)

### 아직 확인하지 않은 것

- AUTOSAR 사양서의 DID 관련 세부 조항 번호(`SWS_Dcm_xxxxx`).
  - 확인 방법: ReadDataByIdentifier 처리 함수를 구현할 때 관련 원문을 대조하고, `diag-spec.md` 4절의 정의 근거에 조항 번호를 기록한다.
- `driftregion/iso14229`의 실제 DID 처리 코드와의 비교.
  - 확인 방법: ReadDataByIdentifier 처리 함수를 구현하는 단계에서 관련 소스를 분석하고, 공통점과 차이점을 추가로 기록한다.
- Mac 툴체인 및 최종 `firmware.elf`에서의 구조체 크기와 메모리 배치.
  - 확인 방법: 펌웨어 빌드 후 `nm` 결과를 확인하고, `docs/logs/nm_day4_did-table.txt`에 기록한다.

## 0x22 처리 함수 (`uds.c`의 `svc_read_data_by_id`)

### 기준 자료

- [AUTOSAR SWS Dcm R20-11 7.6.2.6절](https://www.autosar.org/fileadmin/standards/R20-11/CP/AUTOSAR_SWS_DiagnosticCommunicationManager.pdf): `SWS_Dcm_01335`, `SWS_Dcm_00438`, `SWS_Dcm_00434`

### 같은 점

- 요청한 DID 개수가 허용 상한을 초과하면 NRC `0x13`을 반환하고, 요청한 DID를 하나도 읽을 수 없으면 NRC `0x31`을 반환한다.

### 바꾼 점과 이유

- 요청 길이 형식(`1 + 2×n`) 검사와 응답 길이 초과에 대한 NRC `0x14` 판정 로직을 추가했다. 해당 절에서 명시적인 근거를 확인하지 못했으므로 프로젝트의 설계 가정으로 정의했다.

### 직접 확인한 것

- 단위시험 7개(23 checks)가 모두 통과했으며, 뮤테이션 시험에서 주입한 결함 5개(DID 개수 상한, 세션 검사, NRC `0x31` 반환, 기능 주소 요청에 대한 NRC 억제, 데이터 범위 제한)를 모두 검출했다.
- 실제 보드에서 `22 F1 90` 요청에 대한 응답이 진단 사양서의 기대값과 일치하는 것을 확인했다. (테스터 PASS)

### 아직 확인하지 않은 것

- NRC `0x14` 반환 경로: 현재 DID 테이블에서는 응답 길이 초과 조건이 발생하지 않는다.
  - 확인 방법: `-DUDS_RSP_MAX=32` 옵션을 적용한 시험용 빌드에서 응답 길이 초과 조건을 검증한다.
- 동일한 DID를 여러 번 요청하는 경우의 표준 처리 방식.
  - 확인 방법: `udsoncan`의 클라이언트 구현 및 `driftregion/iso14229`의 서버 구현과 비교한다.

## 진단 연결 모듈 (`diag.c`)과 CAN 송신 (`can_drv_send`)

### 기준 자료

- [Linux 커널 ISO-TP 문서](https://www.kernel.org/doc/html/latest/networking/iso15765-2.html): ISO 15765-2 기반 기능 주소 요청의 SF 전송 방식
- [STM32F4 HAL UM1725](https://www.st.com/resource/en/user_manual/um1725-description-of-stm32f4-hal-and-lowlayer-drivers-stmicroelectronics.pdf): `HAL_CAN_AddTxMessage()`, `HAL_CAN_GetTxMailboxesFreeLevel()`
- [RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf): bxCAN 송신 우선순위 및 `TXFP` 설정

### 같은 점

- AUTOSAR의 계층 구조를 참고하여 CAN 드라이버, 전송 계층(ISO-TP), 진단 서비스 계층(UDS)을 분리하고, 계층 간 연동은 별도의 진단 연결 모듈에서 담당하도록 구성했다.

### 바꾼 점과 이유

- 기능 주소(`0x7DF`) 기반 요청은 별도의 ISO-TP 인스턴스를 생성하지 않고 SF를 직접 해석하도록 구현했다. 현재 프로젝트에서 기능 주소 요청은 SF로 제한하므로 별도의 멀티 프레임 수신 상태 관리가 필요하지 않다.
- CAN 송신 요청은 메인 루프에서만 수행하며, 가용 송신 메일박스가 없으면 대기하지 않고 `-1`을 반환하도록 구현했다. CF 송신 요청에 실패한 경우 ISO-TP 계층에서 다음 `isotp_poll()` 호출 시 재시도한다.

### 직접 확인한 것

- 호스트 환경에서 CAN 송신 함수를 시험용 함수로 대체하여 전체 진단 처리 경로를 검증했다.
  - 멀티 프레임 응답(FF 1개 + CF 2개)
  - 기능 주소 기반 SF 요청에 대한 응답
  - 기능 주소 요청에 대한 NRC `0x31` 응답 억제
- 실제 보드에서 `candump`를 통해 총 5개의 CAN 프레임과 송수신 순서를 확인했다.
- 하트비트에서 `phys=sent`, `busy=err=drop=0`을 확인했다.

### 아직 확인하지 않은 것

- 송신 완료 타임아웃(N_As) 미구현: ACK가 발생하지 않아 송신 메일박스가 지속적으로 점유되면 ISO-TP가 `TX_SENDING` 상태에 머무를 수 있다.
  - 확인 방법: Day 14 버스 복구 작업에서 검토한다.
- ECU의 멀티 프레임 요청 수신 경로.
  - 확인 방법: 9 B 이상의 진단 요청을 전송하여 FC 송신 및 메시지 재조립 동작을 검증한다.
- 실제 보드에서의 기능 주소 기반 진단 요청 처리.
  - 확인 방법: 테스터에 기능 주소 기반 시험 시나리오를 추가한다.

## 테스터 v0.1 (`tester/uds_tester.py`)

### 기준 자료

- [Python socket 문서](https://docs.python.org/3/library/socket.html): `CAN_ISOTP` 소켓 인터페이스
- [Linux 커널 ISO-TP 문서](https://www.kernel.org/doc/html/latest/networking/iso15765-2.html): `CAN_ISOTP_OPTS`, `CAN_ISOTP_TX_PADDING`

### 같은 점

- `isotpsend`, `isotprecv`와 동일한 Linux 커널 ISO-TP 소켓 인터페이스를 사용하며, 송신 프레임의 패딩 값은 `0xCC`로 설정한다.

### 바꾼 점과 이유

- 단일 ISO-TP 소켓에서 진단 요청 송신과 응답 수신을 모두 처리하도록 구현했다. 동일한 통신 경로에 복수의 수신 소켓이 존재할 경우 발생할 수 있는 중복 FC 송신을 방지하기 위해서다.

### 직접 확인한 것

- 실제 응답과 기대값이 일치하는 경우 PASS 판정 및 종료 코드 `0`을 확인했다.
- 기대값을 의도적으로 변경하여 실제 응답과 불일치하는 경우 FAIL 판정, 종료 코드 `1`, 기대값과 실제값의 출력 여부를 확인했다.

### 아직 확인하지 않은 것

- P2 응답 시간 판정: 현재는 응답 데이터의 일치 여부만 검증한다.
  - 확인 방법: 요청 전송 완료 시점부터 첫 번째 응답 프레임까지의 시간을 측정하고, P2 응답 시간 요구사항 충족 여부를 판정 기준에 추가한다.
- 소켓 옵션 구조체의 크기 및 메모리 정렬: 현재 구현은 Linux 커널 헤더의 구조체 정의와 일치하는 것으로 판단하지만, 다른 아키텍처에서의 호환성은 아직 검증하지 않았다.

## Day 5: DTC 관리 (`dtc.h`, `dtc.c`)

### 기준 자료
- [AUTOSAR SWS Diagnostic Event Manager R20-11](https://www.autosar.org/fileadmin/standards/R20-11/CP/AUTOSAR_SWS_DiagnosticEventManager.pdf): 7.7.1 상태 비트(p.77~), 7.7.3 디바운스(p.98~), 7.7.3.4 초기화와 초기화 조건(p.107)
- [py-uds 지식 베이스: DTC](https://uds.readthedocs.io/en/stable/pages/knowledge_base/dtc.html): DTC 3바이트 표현, 상태 비트 정의
- [SAE J2012 (DTC 정의)](https://saemobilus.sae.org/content/J2012_201612): 형식 식별자 0x00·0x04, FTB. 유료 문서로 원문 미열람

### 같은 점
- 이벤트별로 내부 디바운스 카운터를 관리한다 (SWS_Dem_00414).
- 실패 판정 시 카운터를 증가시키고, 통과 판정 시 감소시킨다. 이 프로젝트에서는 단계 크기를 1로 설정했다 (SWS_Dem_00418, 00419).
- 실패 문턱(+5)과 통과 문턱(−5)에 도달하면 상태를 변경한다 (SWS_Dem_00416, 00417).
- jump up: 통과 방향(음수)으로 진행 중 실패 판정이 발생하면 카운터를 먼저 0(JumpUpValue)으로 이동시킨다. 원문에서도 카운터의 진행 방향이 바뀌는 경우에만 적용한다 (SWS_Dem_00424, 00425). jump down은 적용하지 않는다 (SWS_Dem_00422, 00423).
- FDC는 내부 디바운스 카운터를 기준으로 선형 환산한 −128~+127 범위의 값이다 (SWS_Dem_00415).
- DTC 삭제(0x14) 후 상태를 0x50으로 초기화하고(SWS_Dem_00385), 디바운스 카운터도 초기화한다 (SWS_Dem_00343).
- 운전 사이클을 다시 시작할 때 TFTOC = 0, TNCTOC = 0이면 pending을 해제한다 (Figure 7.18).
- confirmed는 실패 판정 사이클 수가 확정 문턱에 도달하면 1로 설정된다 (SWS_Dem_00391, 00528). 이 프로젝트에서는 확정 문턱을 1로 설정했다.
- bit 7(warningIndicatorRequested)은 경고등 설정에 따라 결정되는 비트다 (SWS_Dem_00395). 경고등 기능이 없어 지원하지 않으며, 가용 마스크는 0x7F로 설정했다.
-  새로운 운전 사이클이 시작되면 디바운스 카운터를 0으로 초기화한다 (SWS_Dem_00344). Day 5에는 기존 카운터를 유지했으나, Day 6에 AUTOSAR 사양과 일치하도록 변경했다. 기존 상태 비트(testFailed, confirmedDTC)는 유지한다.

### 바꾼 점과 이유

- 카운터의 범위를 −5~+5로 제한(clamp)한다. 원문 7.7.3절에는 clamping에 대한 요구사항이 없으며, 내부 카운터 자료형으로 sint16을 사용할 수 있다고만 명시되어 있다 (SWS_Dem_00414).
- FDC는 양수에 `counter × 127 / 5`, 음수에 `counter × 128 / 5`를 적용해 환산한다. 원문에서는 선형 환산만 명시하고 있으며(SWS_Dem_00415), 문턱을 각각 +127과 −128에 대응시키는 근거는 그림(7.30, 7.31)에만 제시되어 있다.
- 감시 기능에서 FAILED/PASSED를 직접 보고하는 경로(카운터를 문턱값으로 즉시 설정, SWS_Dem_00420, 00421)는 구현하지 않았다. 모든 판정은 PREFAILED/PREPASSED에 해당한다.
- aging, Freeze Frame, 비휘발성 저장(SWS_Dem_00674의 DemDebounceCounterStorage 포함)은 구현 범위에서 제외했다(D6).
- 디바운스 문턱을 `#ifndef`로 정의하여 동일한 코드에서 문턱 1을 적용한 디바운스 미적용 빌드를 생성할 수 있도록 했다(D-44).
- 측정 목적으로 DTC 삭제 횟수(`dtc_clear_count`)를 외부에 제공한다. `dtc.c`가 고장 주입 모듈을 직접 호출하지 않도록 삭제 횟수만 제공하는 방식으로 구성했다(D-55).

### 직접 확인한 것
- 호스트 단위시험 `test_dtc` 34개 통과.
- 뮤테이션 테스트 6개(jump up 제거, 문턱 비교, pending 해제 누락, 초기 상태 0x00, FDC 환산, 검사 완료 조건)를 모두 검출했다.
- ARM(-Os) 빌드 크기: text 256 B, bss 24 B.
- 보드 실험:
  - 순간 고장 20회 등록: 문턱 1 → 20회, 문턱 5 → 0회
  - 지속 고장 등록 시간: 3~8 ms → 44~50 ms
  - 고장 해제 후 FDC 127 → −128까지 판정 10회
  - 운전 사이클에 따른 상태 변화: 2E → 2C → 28
  - DTC 삭제 직후 상태 0x50, FDC 0부터 재시작
  - 로그: `logs/day5_*.txt`
- 2026-12-23 AUTOSAR Dem R20-11 원문에서 위 '같은 점'에 기재한 조항 번호를 확인했다.
- 2026-12-25 AUTOSAR Dem R20-11 원문과 추가 대조하였다. DTC 삭제 시 디바운스 카운터 초기화(SWS_Dem_00343), jump up 적용 후 동일한 고장 보고에서 카운터 증가(SWS_Dem_00425), 운전 사이클 재시작 시 TFTOC 해제·TNCTOC 설정·pendingDTC 해제 조건(SWS_Dem_00389/00394/00390)이 현재 구현과 일치함을 확인하였다.
- 지속 고장이 활성화된 상태에서 운전 사이클을 전환하는 호스트 단위시험(`test_cycle_fault_persists`)이 초기화 로직을 제거한 코드에서 실패하는 것을 확인했다. 보드에서는 `y` 명령 입력 이후 FDC가 0으로 초기화된 후 다시 증가하여 판정 5회(첫 판정부터 40 ms) 만에 127에 도달하는 것을 확인했다. 상태 바이트는 0x2F → 0x6D → 0x2F로 전이된 것으로 판단했다(중간 상태 0x6D는 로그 기반 추정). 실험 로그: `docs/logs/day6_dtc-cycle-reset.txt`.


### 아직 확인하지 않은 것
- FDC 중간값(1 → 25, −2 → −51)이 원문 그림 7.30, 7.31의 환산 결과와 일치하는지 확인하지 못했다. 그림의 수치를 텍스트로 확인할 수 없었다. → PDF를 직접 열어 그림 확인.
- 운전 사이클 시작 시 TFTOC = 0, TNCTOC = 1로 변경되는 전이. 원문 그림 7.17, 7.22에 해당 내용이 있으나 화살표 방향을 텍스트로 확인하지 못했다. → PDF 그림 확인.
- 확정 문턱(DemEventConfirmationThreshold)의 기본값. 이번에 확인한 구간에는 해당 내용이 없었다.
- J2012의 FTB 값(1C, 19, 87)과 U0140의 정의. 유료 문서로 원문을 확인하지 못했다. → 공개 정비 자료 또는 J2012-DA 요약 자료로 교차 확인.

## Day 5: 0x19 ReadDTCInformation, 0x14 ClearDiagnosticInformation (`uds.c`)

### 기준 자료
- [AUTOSAR SWS Diagnostic Communication Manager R20-11](https://www.autosar.org/fileadmin/standards/R20-11/CP/AUTOSAR_SWS_DiagnosticCommunicationManager.pdf): 7.5.4.2 억제 비트(p.93~94), 0x14(p.115~116), 0x19 01(p.117), 0x19 02(p.118~120)
- [AUTOSAR SWS Diagnostic Event Manager R20-11](https://www.autosar.org/fileadmin/standards/R20-11/CP/AUTOSAR_SWS_DiagnosticEventManager.pdf): 8.3.4.1.6 Dem_SetDTCFilter(p.243)
- [udsoncan: ReadDTCInformation, ClearDiagnosticInformation](https://udsoncan.readthedocs.io/en/latest/udsoncan/services.html): 교차 확인용

### 같은 점
- 0x19 01 응답은 가용 마스크, 형식 식별자, DTC 개수로 구성된다 (SWS_Dcm_00376).
- 0x19 02 응답은 가용 마스크 뒤에 DTC와 상태 정보를 이어서 구성한다 (SWS_Dcm_00377, 00378).
- DTC는 요청 상태 마스크와 현재 상태 바이트의 비트 AND 결과가 0이 아닌 경우 선택하며, 지원하는 상태 비트만 처리한다 (SWS_Dem_00208).
- 요청 마스크와 가용 마스크의 AND 결과가 0이면 DTC 개수가 0인 긍정 응답을 반환한다 (SWS_Dcm_00008). `19 02 80` → `59 02 7F`.
- 0x14 요청의 DTC 그룹이 유효하지 않으면 NRC 0x31을 반환한다 (SWS_Dcm_01265, 00708).
- 억제 비트는 서브 기능이 있는 서비스에 적용되며, 설정된 경우 긍정 응답을 전송하지 않는다 (SWS_Dcm_00200, 00204). 0x19도 서브 기능을 사용하므로 Day 3 디스패처의 일괄 처리 방식과 동일하다.
- 기능 주소 요청에서는 NRC 0x31 등의 부정 응답을 전송하지 않는다 (SWS_Dcm_00001, Day 3).

### 바꾼 점과 이유
- 0x19는 서브 기능 01, 02만 지원하고, 0x14는 그룹 FFFFFF만 지원한다. 그 외 요청은 각각 NRC 0x12와 0x31로 거절한다 (D-47).
- 0x19의 두 서브 기능을 하나의 함수에서 처리하여 DTC 개수와 목록이 동일한 조건으로 필터링되도록 했다 (D-46).
- 상태 마스크에서 지원하지 않는 비트를 제거하는 코드를 추가했다가 삭제했다. 상태 바이트 bit 7은 어떤 경로에서도 1이 되지 않으므로 결과에 차이가 없었다 (D-48). 원문(SWS_Dcm_00700 주석)에서도 마스킹은 Dem 내부에서 처리한다고 설명한다.
- AUTOSAR에서는 Dcm이 Dem API(Dem_SetDTCFilter, Dem_GetNextFilteredDTC, Dem_SelectDTC)를 통해 DTC를 처리한다. 이 프로젝트에서는 구현 규모를 고려해 별도의 중간 API 없이 `uds.c`에서 `dtc.c`의 DTC 테이블을 직접 참조하도록 구성했다.

### 직접 확인한 것
- 호스트 단위시험 `test_uds` 80개 통과(0x19·0x14 관련 시험 5개 추가).
- 뮤테이션 테스트 5개 중 4개 검출. 나머지 1개는 동작에 영향을 주지 않는 코드로 확인되어 삭제했다.
- 보드 실험:
  - `19 02 09` → `59 02 7F 96 01 1C 2F`(고장 발생 중), `…2E`(고장 해제 후)
  - `14 FF FF FF` → `54`
  - 삭제 직후 `19 02 FF` → 세 DTC 모두 상태 0x50으로 응답
  - 운전 사이클 진행 후 `19 02 FF` → `…28`
- 2026-12-23 AUTOSAR Dcm, Dem R20-11 원문에서 위 '같은 점'에 기재한 조항 번호를 확인했다. Day 4에 추정으로 남겨 두었던 0x19의 억제 비트 일괄 적용이 SWS_Dcm_00204와 일치함을 확인했다.

### 아직 확인하지 않은 것
- 상태 마스크 0x00의 처리. Dem은 0x00을 '필터 비활성화, 모든 DTC 보고'로 정의하고(SWS_Dem_00208), Dcm은 0x19 02에서 마스크가 0x00이면 필터를 호출하지 않고 긍정 응답을 반환한다(SWS_Dcm_00700). 이 프로젝트에서는 0x00 요청에 DTC 0개로 응답한다. Dcm 처리 규칙과 일치한다고 판단했으나(추정), 응답에 포함되는 DTC 개수는 원문에서 명확하게 확인하지 못했다. → 0x19 02 절 원문 재확인 및 단위시험 추가.
- Dem 필터가 설정된 모든 DTC를 대상으로 하는지, 메모리에 저장된 DTC만 대상으로 하는지 확인하지 못했다. 해당 원문 구간에 명시적인 설명이 없었다.
- 원문에서 0x14의 DTC 그룹 FFFFFF(모든 DTC)를 정의하는 문장을 확인하지 못했다.
- udsoncan으로 응답을 해석했을 때 형식 0x04의 DTC가 `B1601-1C` 형태로 표시되는지 확인하지 못했다. → Pi에서 교차 확인.
- 기능 주소(0x7DF)로 전송한 0x19·0x14 요청의 보드 동작은 아직 확인하지 않았다. 호스트 시험만 수행했다.

## Day 5: 고장 주입과 판정 주기 (`fault.h`, `fault.c`, `main.c` 일부)

### 기준 자료
- [RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf): USART SR 다음 DR 읽기를 통한 RXNE·ORE 플래그 해제
- Day 2 `isotp.c`의 마감 시각 판정(`time_reached`)

### 같은 점
- 판정 시각 비교에는 Day 2, 3과 동일한 `time_reached`를 사용한다.
- AUTOSAR와 같이 고장을 판정하는 모듈(`fault.c`, 감시 기능)과 판정 결과를 받아 상태를 관리하는 모듈(`dtc.c`, Dem 역할)을 분리했다. 감시 기능이 판정 결과를 PREFAILED/PREPASSED로 전달하는 구조와 동일하다 (SWS_Dem_00418, 00419).

### 바꾼 점과 이유
- 순간 고장을 시간 기반이 아닌 '다음 판정 1회 실패' 플래그로 정의했다 (D-50).
- DTC 등록 횟수와 등록 시간을 펌웨어에서 직접 측정하도록 했다 (D-51).
- 다음 판정 시각을 '이전 예정 시각 + 10 ms'로 설정하여 평균 판정 주기를 유지하고, 한 주기 이상 지연된 경우 누락된 판정을 연속 실행하며 따라잡지 않도록 했다.
- USART 명령은 폴링 방식으로 수신하며, 한 글자 단위로 처리한다. 수신 데이터 손실은 ORE 발생 횟수로 측정한다.

### 직접 확인한 것
- 호스트 단위시험 `test_fault` 17개 통과(판정 주기, 순간 고장 1회 처리, 지속 고장 등록 지연 47 ms, 삭제 후 재등록 40 ms, 루프 지연 18 ms).
- 보드 실험 전체에서 ORE 0회, 판정 간격 최댓값 16 ms를 확인했다. 하트비트 두 줄 출력으로 약 6 ms 지연이 발생했다.
- 초기 설계에서 삭제 후 재등록 시간이 12,253 ms로 측정되는 오류를 발견하고 측정 로직을 수정했다 (D-55, `logs/day5_dtc-clear-reoccur.txt`).

### 아직 확인하지 않은 것
- 스크립트로 USART 명령을 빠르게 연속 전송할 때 ORE가 발생하는지 확인하지 않았다. → Day 8 RTOS 전환 시 인터럽트와 링 버퍼 적용 검토.
- 연속 k회 실패하는 순간 고장 주입. 문턱 5의 선정 근거를 보완하기 위한 실험이다. → 관련 명령 추가 후 측정.
- 하트비트 출력과 고장 판정이 겹칠 때 등록 시간이 50 ms를 초과하는 경우가 있는지 확인하지 않았다. → 20회 이상 반복 측정.
- (Day 7 일부 확인) 하트비트 활성화 조건에서 DTC 판정 주기의 최대 측정 간격이 14 ms로 증가함을 확인하였다(`gapmax=14`, 설계 주기 10 ms). 다만, 이러한 판정 주기 지연으로 인해 DTC 등록 시간이 50 ms를 초과하는지는 반복 측정을 통해 검증하지 않았다.

## Day 6: 0x11 ECUReset (uds.c svc_ecu_reset, diag.c 리셋 대기, main.c diag_reset_hook, can_drv.c can_drv_tx_idle)

**기준 자료**
- AUTOSAR SWS Diagnostic Communication Manager R20-11, §7.6.2.3 Service 0x11 (SWS_Dcm_00260, 00373, 00594, 00834, 00818, 00589): https://www.autosar.org/fileadmin/standards/R20-11/CP/AUTOSAR_SWS_DiagnosticCommunicationManager.pdf
- NI Automotive Diagnostic Command Set, ndUDSECUReset (서브 기능 0x01~0x05, 응답 시점은 제조사 결정): https://www.ni.com/docs/en-US/bundle/automotive-diagnostic-command-set-toolkit-c-api-ref/page/ndudsecureset.html
- RM0090 (RCC_CSR 리셋 원인 플래그, bxCAN 송신 메일박스, USART TC), STM32F4 HAL CAN 드라이버(`HAL_CAN_GetTxMailboxesFreeLevel()`), CMSIS `core_cm4.h`(`NVIC_SystemReset()`)

**같은 점**
- 응답 생성 단계에서는 리셋 수락 상태만 설정하고(SWS_Dcm_00373), 긍정 응답의 송신 완료 이후 리셋을 수행한다(SWS_Dcm_00594).
- 리셋 대기 중 수신한 새로운 진단 요청은 처리하지 않는다(SWS_Dcm_00834).
- 구현 대상인 hardReset(0x01)의 긍정 응답에는 `powerDownTime`을 포함하지 않는다. 해당 필드는 enableRapidPowerShutDown(0x04)의 긍정 응답에만 포함된다(SWS_Dcm_00589).

**바꾼 점과 이유**
- AUTOSAR에서는 리셋 모드를 BswM에 전달하고 BswM을 통해 리셋을 수행한다. 본 구현에서는 BswM과 같은 모드 관리 계층을 구성하지 않았으므로 `diag.c`에서 `main.c`의 리셋 콜백 함수를 직접 호출한다.
- 송신 완료 확인(TxConfirmation)은 ISO-TP 송신 상태가 `IDLE`이고 CAN 송신 메일박스 3개가 모두 비어 있는 조건으로 대체했다. 해당 조건을 충족하지 못하면 최대 100 ms 대기 후 리셋을 수행한다. 대기 시간 상한은 프로젝트의 설계 판단에 따라 설정했다.
- 지원 서브 기능을 hardReset(0x01)으로 제한했다. 단일 `NVIC_SystemReset()` 호출로 keyOffOnReset(0x02)과 softReset(0x03)의 동작 차이를 구현하기 어렵기 때문이다.
- `11 81` 요청의 리셋 수행 시점에 관한 명시적인 요구사항을 Dcm의 0x11 서비스 절에서 확인하지 못했다(일반 응답 억제 규칙은 §7.5.4.2 참조). 따라서 전송할 긍정 응답이 없는 경우 즉시 리셋을 수행하도록 결정했다.

**직접 확인한 것**
- 호스트 단위시험 `test_uds`의 총 97개 검증 항목이 통과했다(0x11 관련 17개 추가). 변이 시험에서는 4가지 결함(리셋 대기 중 요청 무시 로직 제거, 요청 길이 검사 전 리셋 수락, 0x03 지원, 리셋 수락 상태 설정 제거)을 모두 신규 시험에서 검출했다.
- 보드 실험에서 candump의 긍정 응답(`51 01`) 프레임과 USART 부트 메시지를 통해 응답 전송 및 ECU 재시작을 확인했다. 송신 완료 확인 소요 시간은 총 6회 중 0 ms 5회, 1 ms 1회로 기록되었다(1 ms 틱 기준).
- 리셋 원인 플래그는 NRST를 통한 외부 리셋에서 `PIN`, 0x11 요청을 통한 소프트웨어 리셋에서 `PIN SFT`로 확인되었다.
- 리셋 이후 기본 세션으로의 초기화와 DTC 조회 결과 0건을 확인했다. 대조 실험을 통해 세션 초기화가 S3 타임아웃이 아닌 ECU 리셋에 의한 것임을 확인했다.

**아직 확인하지 않은 것**
- RM0090, STM32F4 HAL 및 CMSIS 원문의 관련 내용을 구현 코드와 직접 대조하지 않았다. 실제 동작은 보드 실험을 통해 확인했다.
- ACK 미수신 시 최대 대기 시간(100 ms)에 도달하여 리셋을 수행하는 경로(`tx_done=0`)는 보드에서 검증하지 않았다.
- 리셋 수행 이후 진단 요청을 다시 처리할 수 있는 상태에 도달하기까지의 소요 시간.
- 전원 재인가 시 설정되는 리셋 원인 플래그(POR, BOR).
- §7.5.4.2의 일반 응답 억제 규칙이 0x11 서비스의 리셋 수행 시점에 적용되는 방식.

## Day 6: Tester 시나리오 v0.2 (tester/uds_tester.py)

**기준 자료**
- Linux kernel ISO-TP 문서: https://docs.kernel.org/networking/iso15765-2.html
- Python socket 문서(CAN_ISOTP): https://docs.python.org/3/library/socket.html
- 시험 기대값 정의: `docs/diag-spec.md` 4절 (REQ-DIAG-002~018)

**같은 점**
- 커널 ISO-TP 소켓에 인터페이스, 수신 CAN ID, 송신 CAN ID를 바인딩하고 패딩 옵션을 활성화하는 방식은 Day 4 v0.1과 동일하다.

**바꾼 점과 이유**
- 기존 단일 시험을 20개 시나리오로 확장하고, 각 시나리오에 대응하는 요구사항 ID를 명시했다. Day 20 요구사항 추적표에서 요구사항별 보드 시험 결과를 추적하기 위함이다.
- 각 요청마다 새로운 소켓을 생성한다. 물리 주소 소켓과 기능 주소 소켓이 동일한 응답 ID(0x7E8)를 사용하므로, 이전 응답이 소켓의 수신 버퍼에 남아 후속 시험에서 잘못된 판정이 발생할 가능성을 방지하기 위함이다.
- 무응답을 기대하는 시나리오는 0.2 s(P2Server_max의 4배) 이내에 응답이 수신되지 않으면 PASS로 판정하도록 구현했다.

**직접 확인한 것**
- 실제 보드에서 20개 시나리오가 모두 통과했으며(20/20 PASS), candump 로그를 통해 각 요청에 대한 응답 프레임 및 응답 억제 여부가 기대값과 일치함을 확인했다.
- VIN 조회 시 커널 ISO-TP 소켓이 FC(Flow Control) 프레임(`30 00 00`)을 전송하고, 다중 프레임 응답을 정상적으로 수신하는 것을 확인했다.

**아직 확인하지 않은 것**
- 소켓 재사용 시 이전 응답이 수신 버퍼에 남아 후속 시험의 판정에 영향을 미치는지 여부 (설계 단계에서 잠재적인 문제를 사전에 회피).
- ECU 리셋 이후 정상적인 진단 요청 처리를 위해 필요한 최소 대기 시간 (현재 설정값: 0.5 s).
- 커널 ISO-TP 소켓의 기본 타이밍 파라미터(N_Bs 등)와 보드의 ISO-TP 타이밍 설정 간 호환성.

## Day 7: Tester v0.3 반복 실행 및 CSV 저장 (tester/uds_tester.py, D-69)

**기준 자료**
- Python argparse 문서: https://docs.python.org/3/library/argparse.html
- Python csv 문서(DictWriter): https://docs.python.org/3/library/csv.html
- Python time.monotonic 문서: https://docs.python.org/3/library/time.html#time.monotonic
- 시험 기대값 정의: `docs/diag-spec.md` 4절 (REQ-DIAG-008 다중 DID 조회)

**같은 점**
- 시나리오 정의 방식, 요청별 소켓 생성 방식, 무응답 판정 대기 시간(0.2 s), ECU 리셋 후 대기 시간(0.5 s)은 v0.2와 동일하다.

**바꾼 점과 이유**
- `--repeat`, `--csv`, `--gap` 인자를 추가하였다. 반복 실행의 재현성과 서비스별 응답 시간 분포를 분석할 수 있도록 측정 결과를 일관된 형식으로 저장하기 위함이다.
- 반복 실행 중에는 FAIL 결과만 출력하고, 실행 완료 후 전체 검증 소요 시간의 평균·최소·최대값을 한 줄로 요약하도록 구성하였다. 30회 × 21개 시나리오의 개별 결과를 모두 확인하지 않고도 전체 시험 결과를 파악할 수 있도록 하였다.
- `rdbi_multi_cf` 시나리오(`22 F1 90 F1 95 F1 90`, 응답 49 B, CF 7개)를 추가하였다. Day 6에서 발견한 TXFP=0 조건의 CF 순서 역전 문제를 재현할 수 있는 다중 프레임 응답을 구성하여, 동일한 결함의 재발을 회귀 시험에서 검출하기 위함이다.

**직접 확인한 것**
- 단일 실행에서 21/21 PASS, 30회 반복 실행에서 모두 21/21 PASS(630/630)를 기록하였다. 전체 검증 소요 시간은 평균 2.60 s(2.56~2.65 s)였으며, 총 630건의 시험 결과가 CSV 파일에 저장되었다(`docs/logs/day7_tester_x30.csv`).
- `rdbi_multi_cf` 시나리오는 총 31/31 PASS를 기록하였으며, 반복 시험에서 측정한 응답 시간 중앙값은 2.702 ms였다. `candump` 로그를 통해 FF 1개와 CF 7개가 정상적인 순서로 전송되었음을 확인하였다.

**아직 확인하지 않은 것**
- TXFP=0 빌드에서 `rdbi_multi_cf` 시나리오가 실제로 FAIL하는지 확인하지 않았다(회귀 검출 능력 검증). → Day 7 선택 항목, 미수행 시 후속 작업으로 이월.
- 반복 실행 시 회차 간 대기 시간(`--gap 1.0`)을 단축했을 때 시험 결과 및 응답 시간 분포가 달라지는지 확인하지 않았다.

## Day 7: 무작위 요청 간격에 따른 응답 시간 측정 (tester/latency_probe.py, D-70)

**기준 자료**
- Python random 문서(seed, uniform): https://docs.python.org/3/library/random.html
- Linux kernel ISO-TP 문서: https://docs.kernel.org/networking/iso15765-2.html
- ISO 14229-1 TesterPresent(0x3E): 현재 진단 세션을 유지하기 위한 서비스

**같은 점**
- ISO-TP 소켓 생성 함수(`open_isotp`), CAN ID 및 패딩 설정은 `uds_tester.py`의 구현을 그대로 재사용하였다.

**바꾼 점과 이유**
- 요청 사이에 0.05~0.3 s 범위의 균등 분포를 따르는 무작위 대기 시간을 적용하였다. 기존 반복 시험에서는 ECU 리셋으로 인해 하트비트 출력 시점과 시나리오 실행 순서 사이에 일정한 시간적 관계가 형성되어 중첩 조건이 재현되지 않았다. 이를 개선하기 위해 요청 시점과 ECU 내부 주기 간의 고정된 시간적 관계를 완화하였다.
- 진단 요청은 `3E 00`으로 한정하였다. 해당 서비스는 현재 세션을 전환하거나 DTC 상태를 직접 변경하지 않으므로, 반복 요청에 따른 ECU 상태 변화를 최소화할 수 있다. 또한 단일 프레임 응답으로 구성되어 다중 프레임 전송에 따른 영향을 배제할 수 있다.
- v0.2/v0.3과 달리 하나의 ISO-TP 소켓을 지속적으로 재사용하도록 구성하였다. 동일한 물리 주소에 동일한 요청만 순차적으로 전송하는 시험이므로, 요청마다 소켓을 생성할 필요가 없으며 소켓 생성에 따른 시간적 영향을 줄일 수 있다.
- 지연 응답 판정 기준을 1.5 ms로 설정하였다. 이는 반복 시험에서 측정한 단일 프레임 응답 시간 최대값(0.738 ms)의 약 2배에 해당한다. 하트비트 출력과 요청 처리 시점의 중첩에 따른 응답 시간은 출력 종료까지의 잔여 대기 시간에 따라 달라지므로, 기존 5 ms 기준에서는 일부 지연 응답을 검출하지 못할 수 있다.
- 난수 시드를 실행 인자로 전달받도록 구성하였다(`--seed`). 하트비트 활성화·비활성화 빌드에 동일한 무작위 대기 시간 시퀀스를 적용하여 요청 간격 설정에 따른 영향을 최소화하기 위함이다.

**직접 확인한 것**
- 하트비트 활성화 빌드에서 500/500건의 정상 응답과 1.5 ms 초과 응답 6건을 확인하였다. 비활성화 빌드에서는 500/500건의 정상 응답을 확인하였으며, 1.5 ms 초과 응답은 발생하지 않았다. 두 시험의 Tester 출력, CSV 기록 및 보드 카운터(`phys=500 sent=500`)가 일치하였다.
- 하트비트 활성화 조건에서 `candump` 기준 응답 시간 중앙값은 0.496 ms, Tester 기준 중앙값은 0.662 ms로, 약 0.17 ms의 차이가 나타났다. Tester 기준 응답 시간에는 Linux 소켓 처리 및 스케줄링 지연 등이 포함되며, 개별 지연 요인은 분리하여 측정하지 않았다.

**아직 확인하지 않은 것**
- 설정된 무작위 대기 시간과 실제 요청 간격의 분포가 일치하는지 확인하지 않았다. 실제 요청 시각을 기준으로 한 분포 분석은 수행하지 않았다.
- 요청 간격을 0.05 s 미만으로 단축했을 때 ECU의 응답 송신 중 추가 요청이 처리되어 `busy` 카운터가 증가하는지 확인하지 않았다.

## Day 7: 하트비트 출력 활성화·비활성화 설정 (main.c DIAG_HEARTBEAT, D-71)

**기준 자료**
- STM32F4 HAL 설명서 UM1725, UART 블로킹 전송(`HAL_UART_Transmit`): https://www.st.com/resource/en/user_manual/um1725-description-of-stm32f4-hal-and-lowlayer-drivers-stmicroelectronics.pdf
- RM0090 USART 프레임 형식(8N1, 1바이트 전송 시 10비트): https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf

**같은 점**
- 하트비트 블록의 실행 주기(1000 ms), `snprintf`를 사용한 출력 문자열 생성 방식 및 GPIO 토글 코드는 변경하지 않았다.

**바꾼 점과 이유**
- 두 개의 `HAL_UART_Transmit` 호출에만 `#if DIAG_HEARTBEAT` 조건부 컴파일을 적용하였다. 문자열 생성 및 GPIO 토글 코드는 유지하고 UART 전송만 제외하여, 블로킹 방식의 UART 전송이 응답 시간에 미치는 영향을 분리하여 확인하기 위함이다.
- 런타임 명령이 아닌 컴파일 시간 설정으로 구현하였다. 추가적인 명령 처리 로직이 시험 결과에 영향을 미치는 것을 방지하기 위함이며, 대조 시험 완료 후 설정값을 1로 복원하였다.

**직접 확인한 것**
- `DIAG_HEARTBEAT 0` 빌드(`built=Dec 25 2026 15:50:44`)에서 초기 부팅 메시지 세 줄 이후 하트비트 출력이 발생하지 않았으며, 500/500건의 정상 진단 응답을 확인하였다. 설정 복원 빌드(`15:58:29`)에서는 하트비트 출력이 재개되었음을 확인하였다.
- 하트비트 활성화 빌드에서 진단 요청이 없는 상태에서도 DTC 판정 주기의 최대 측정 간격이 14 ms로 기록되었다(`gapmax=14`, 설계 주기 10 ms).

**아직 확인하지 않은 것**
- 하트비트 블록의 `HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_10)`과 관련하여, 해당 보드에서 PE10이 사용자 LED에 연결되어 있는지 회로도를 통해 확인하지 않았다(Day 1부터 LED 점멸이 관찰되지 않음).
- 하트비트 비활성화 빌드에서 `gapmax`가 10 ms 수준으로 감소하는지 확인하지 않았다. 해당 빌드에서는 `gapmax`가 출력되지 않아 비교 측정이 불가능하였다.
- 조건부 컴파일 적용 후 컴파일러 최적화에 의해 문자열 생성 코드 등 다른 실행 경로에 차이가 발생하는지 확인하지 않았다.
- RM0090 및 UM1725 원문에 기술된 UART 블로킹 전송 동작을 실제 구현 코드와 직접 대조하지 않았다. 블로킹 출력이 응답 시간에 미치는 영향은 대조 시험을 통해 확인하였다.

## Day 7: 응답 시간 비교 시각화 (analysis/plot_latency.py, D-72)

**기준 자료**
- matplotlib 문서(scatter, log scale): https://matplotlib.org/stable/api/_as_gen/matplotlib.axes.Axes.scatter.html
- can-utils candump 시각 형식(`-ta`, 절대 시각): https://github.com/linux-can/can-utils

**같은 점**
- 한국어 글꼴 자동 선택 방식은 Day 6의 `plot_stmin.py`와 동일하다.

**바꾼 점과 이유**
- Tester CSV가 아닌 `candump` 로그의 타임스탬프를 기준으로 응답 시간을 계산하도록 구성하였다. Tester 애플리케이션 수준의 소켓 처리 및 스케줄링에 따른 영향을 줄이고, 위상 그래프 작성에 필요한 요청의 절대 시각을 확보하기 위함이다.
- 각 요청 이후 두 프레임 이내에 수신된 첫 번째 `0x7E8` 프레임을 해당 요청의 응답으로 매칭하였다. 이번 시험은 단일 프레임 요청·응답으로 구성되며, 별도의 CAN 트래픽이 없는 환경에서 수행되므로 단순한 매칭 규칙을 적용하였다.
- 응답 시간 분포는 상자 그림(Box Plot)이 아닌 로그 축 기반의 산점도(Scatter Plot)로 시각화하였다. 전체 500건 중 6건에서 발생한 저빈도 응답 지연이 요약 통계에 가려지지 않도록 개별 측정값을 표현하기 위함이다.
- 지연된 요청의 도착 시각을 1초 주기 내 상대 시각으로 변환한 위상 그래프를 추가하였다. 요청 도착 시점과 응답 시간 사이에 기울기 −1에 가까운 선형 관계가 나타나는지 확인하여, 일정한 시점에 종료되는 주기적 작업으로 인한 응답 지연이라는 가설을 검증하기 위함이다.

**직접 확인한 것**
- 하트비트 활성화·비활성화 조건에서 각각 500건의 요청·응답 매칭에 성공하였다.
- 지연 응답의 전송 시점은 1초 주기 내 평균 610.6 ms에 집중되었다.
- 그래프에 표시된 지연 응답 횟수 및 최대 응답 시간(활성화: 6건, 11.02 ms / 비활성화: 0건, 0.58 ms)이 측정 데이터 분석 결과와 일치하였다(`docs/img/day7_latency_hb.png`).

**아직 확인하지 않은 것**
- Raspberry Pi와 ECU 간 클럭 주기 차이로 인한 시간 드리프트(Clock Drift)를 정량적으로 측정하지 않았다. 지연 요청의 도착 위상이 599~608 ms 범위에 집중된 것을 확인하였으나, 장시간 시험에서 위상이 이동하는지는 확인하지 않았다.
- `candump` 타임스탬프의 생성 시점 및 CAN 어댑터의 수신 처리 지연이 측정 결과에 미치는 영향을 별도로 분석하지 않았다.
- 다중 프레임 응답이 포함된 로그에서는 현재 매칭 규칙으로 인해 FC 또는 CF를 잘못 매칭할 가능성이 있다. 해당 규칙은 단일 프레임 요청·응답 시험에 한정하여 사용하며, 다중 프레임 환경에서의 유효성은 검증하지 않았다.

## Day 7: Tester 수신 오류 처리 (tester/uds_tester.py request(), D-73)

**기준 자료**
- Python errno 문서: https://docs.python.org/3/library/errno.html
- Python socket 문서(`socket.timeout`은 `OSError`의 하위 클래스): https://docs.python.org/3/library/socket.html#socket.timeout
- Linux kernel ISO-TP 문서: https://docs.kernel.org/networking/iso15765-2.html
- Linux kernel ISO-TP 소스 코드(`net/can/isotp.c`): https://github.com/torvalds/linux/blob/master/net/can/isotp.c

**같은 점**
- 요청마다 새로운 소켓을 생성하는 방식과 시간 초과를 "응답 없음"으로 처리하는 방식은 기존 v0.3 구현과 동일하다.

**바꾼 점과 이유**
- `recv()`에서 발생하는 `socket.timeout` 이외의 `OSError` 예외를 처리하고, 해당 오류 이름(`EILSEQ` 등)을 반환하도록 변경하였다. 예외를 처리하지 않으면 단일 시나리오의 수신 실패로 인해 Tester가 종료되어 후속 시나리오 실행 및 CSV 결과 저장이 중단되기 때문이다.
- `OSError` 예외 처리 구문을 `socket.timeout` 예외 처리 구문 이후에 배치하였다. `socket.timeout`은 `OSError`의 하위 클래스이므로, 처리 순서가 바뀌면 시간 초과도 일반 소켓 오류로 처리된다.
- 수신 오류가 발생한 경우 기대 응답과 관계없이 FAIL로 판정하도록 변경하였다(`ok = err is None and ...`). 무응답을 기대하는 시나리오에서 수신 오류로 반환된 `None`이 정상적인 무응답으로 해석되어 PASS로 판정되는 것을 방지하기 위함이다.
- CSV에 `err` 열을 추가하고 FAIL 출력에 오류 이름을 표시하도록 변경하였다. 정상적인 응답 대기 시간 초과와 수신 과정에서 발생한 오류를 구분하여 실패 원인을 추적하기 위함이다.

**직접 확인한 것**
- TXFP=0 빌드에서 `rdbi_multi_cf` 시나리오가 5회 모두 `수신 오류 EILSEQ`로 FAIL 판정되었으며, 나머지 20개 시나리오의 반복 실행 및 CSV 결과 저장(105개 시험 결과)이 정상적으로 완료됨을 확인하였다.

**아직 확인하지 않은 것**
- `EILSEQ` 이외의 커널 ISO-TP 오류(예: FC 대기 시간 초과 시 반환되는 오류)에 대한 예외 처리 동작은 검증하지 않았다.
- 커널의 `EILSEQ` 반환 동작은 실제 시험을 통해 확인하였으나, 구체적인 반환 조건은 `isotp.c` 소스 코드와 직접 대조하지 않았다.
- `latency_probe.py`도 기존 Tester와 동일한 예외 처리 구조를 사용하므로 수신 오류 발생 시 프로그램이 종료될 수 있다. 현재 단일 프레임 응답만을 대상으로 측정하므로 CF 순번 오류의 영향은 없으나, 기타 소켓 오류에 대한 처리 동작은 검증하지 않았다.

## Day 8: FreeRTOS 도입 설정 (`firmware.ioc`, CubeMX 생성 코드, D-74)

### 기준 자료

- [FreeRTOS: Cortex-M 인터럽트 우선순위와 `configMAX_SYSCALL_INTERRUPT_PRIORITY`](https://www.freertos.org/RTOS-Cortex-M3-M4.html)
- [FreeRTOS: 스택 오버플로 검사 방법 1·2](https://www.freertos.org/Stacks-and-stack-overflow-checking.html)
- [FreeRTOS: 힙 관리 방식(heap_4)](https://www.freertos.org/a00111.html)
- [ST UM1722: STM32Cube에서 RTOS를 사용한 애플리케이션 개발](https://www.st.com/resource/en/user_manual/um1722-developing-applications-on-stm32cube-with-rtos-stmicroelectronics.pdf)
- [RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf): 기본 타이머(TIM6, TIM7)의 구조 및 동작 방식

### 같은 점

- CubeMX의 FREERTOS 미들웨어(CMSIS-RTOS v2 인터페이스, heap_4)를 기본 구성으로 사용하였다.
- 태스크, 큐 및 뮤텍스는 CubeMX 설정 화면에서 구성하고, 자동 생성 코드의 `osThreadNew()`, `osMessageQueueNew()`, `osMutexNew()` 호출을 그대로 사용한다.

### 바꾼 점과 이유

- **HAL 시간 기준을 SysTick에서 TIM6으로 변경:** SysTick을 FreeRTOS 시스템 틱 전용으로 사용한다. HAL과 FreeRTOS 커널 간의 타이머 설정 충돌을 방지하고, HAL의 시간 기준(`HAL_GetTick()`)을 커널의 시간 관리 방식(tickless idle 등)과 분리한다. TIM6은 외부 핀 및 캡처·비교 채널이 없는 기본 타이머이므로, Day 9에서 사용할 엔코더 및 PWM용 타이머의 선택 범위를 제한하지 않는다.
- **`configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY` = 5:** 기존 CAN 인터럽트의 NVIC 우선순위(RX1=5, RX0=6, SCE=7)를 변경하지 않고 `FromISR` 계열 API를 호출할 수 있도록 설정하였다. 우선순위 0~4는 FreeRTOS 커널의 BASEPRI 기반 인터럽트 마스킹 범위에 포함되지 않는 인터럽트에 할당할 수 있도록 유지한다(WWDG 조기 경고 인터럽트 적용 예정).
- **NVIC "Uses FreeRTOS functions" 활성화(CAN RX0, RX1, SCE):** CubeMX에서 해당 인터럽트의 NVIC 우선순위가 FreeRTOS API 호출 허용 범위(5 이상)에 포함되는지 검사하도록 설정하였다. Day 8부터 CAN 수신 ISR에서 `vTaskNotifyGiveFromISR()`를 호출하기 때문이다.
- **`USE_MUTEXES` 활성화:** DTC 표 보호에 사용하는 `dtcMutex`에 우선순위 상속(priority inheritance)을 적용하여 우선순위 역전으로 인한 추가 지연을 완화한다.
- **`CHECK_FOR_STACK_OVERFLOW` = 2:** 방법 1(문맥 전환 시 스택 포인터 검사)에 더해, 스택 경계 영역에 기록된 표식의 손상 여부를 검사한다. 스택 포인터가 일시적으로 허용 범위를 벗어난 이후 정상 범위로 복귀하더라도 경계 영역의 표식이 손상된 경우 오버플로를 검출할 수 있다. 다만 모든 스택 오버플로의 검출을 보장하지는 않는다.
- **`INCLUDE_uxTaskGetStackHighWaterMark` 활성화:** 태스크별 실행 이력에서 관측된 최소 잔여 스택 크기를 측정하고, 해당 측정값을 기반으로 스택 할당 크기의 적절성을 검토한다.
- **`INCLUDE_vTaskDelayUntil` 활성화:** faultTask의 10 ms 실행 주기를 이전 실행 예정 시각을 기준으로 관리하여 상대적 대기에 따른 누적 주기 오차를 방지한다.
- **`USE_NEWLIB_REENTRANT` 활성화:** newlib 함수가 태스크별 재진입 구조체(reentrancy structure)를 사용하도록 설정한다. 문자열 생성은 logTask에서 전담하도록 설계하였으나, `diag_reset_hook()` 등 다른 태스크의 실행 문맥에서도 newlib 함수를 호출하는 경로가 남아 있기 때문이다.
- **힙 크기 15,360 B:** 전체 태스크의 스택 할당량과 커널 객체의 메모리 사용량을 고려하여 설정하였다(추정). 태스크별 스택 할당량의 합계는 diag 512 + fault 256 + log 512 + super 256(예정) + idle 128 + 타이머 태스크 256 word = 1,920 word(7,680 B)로 계산하였다. 이외에도 TCB, 큐, 뮤텍스 및 newlib 재진입 구조체 등에 필요한 메모리를 고려해야 한다. 실제 힙 여유는 RTOS 전환 이후 측정한다. 코드 생성 후 확인한 TCB 크기(608 B)를 반영하여 산정한 결과, 태스크 4개와 큐·뮤텍스의 예상 힙 사용량은 약 9.0 KB이다(추정값, `day-8.md` 실험 2 참조).
- **태스크 함수를 weak 심볼로 생성:** 자동 생성 파일에는 기본 weak 함수 정의를 유지하고, 실제 태스크 구현은 `Core/Src/app/tasks.c`에 작성한다. 이를 통해 CubeMX 코드 재생성 시 직접 작성한 태스크 구현이 덮어써지는 것을 방지한다.
- **태스크 우선순위 설정:** diagTask(AboveNormal) > faultTask(Normal) > logTask(Low) 순으로 설정하였다. 우선순위 설정에 대한 설계 근거는 `decisions.md`의 2026-12-26 항목에 정리하였다.
- **CubeMX 기본 `defaultTask`를 superTask로 전환 (D-74 보완):** CubeMX에서는 최초 생성된 기본 태스크의 삭제를 허용하지 않는다(ST 커뮤니티 답변 참고). 기존 태스크를 유지하면 별도의 기능 없이 faultTask와 동일한 Normal 우선순위로 1 ms마다 실행되며, 힙 메모리 1,120 B를 점유한다. 따라서 WWDG 적용 단계에서 필요한 감독 태스크(superTask)로 전환하였다(우선순위 High, 스택 256 word, 진입 함수 `SuperTask`, weak 심볼).
- **CubeMX에서 큐 생성 (D-75):** `logQueue`(8개 슬롯, 항목 타입 `log_evt_t`, 12 B)와 `cmdQueue`(4개 슬롯, 항목 타입 `uint8_t`)를 생성하였다. CubeMX 자동 생성 코드에서 `sizeof(log_evt_t)`를 사용할 수 있도록 `freertos.c`의 `USER CODE BEGIN Includes` 영역에 `app/log_evt.h`를 포함하였다. 초기에는 항목 타입을 임시로 `uint32_t`로 설정할 계획이었으나, 큐의 항목 크기가 실제 구조체 크기보다 작으면 데이터 복사 과정에서 일부 데이터가 유실되므로 이벤트 구조체를 먼저 정의하였다.
- **이번 단계에서는 코드 생성 및 빌드만 수행하고 보드에 다운로드하지 않음:** RTOS 설정 변경과 태스크 구현 변경을 단계적으로 분리하여, 이후 회귀 시험에서 문제가 발생할 경우 변경 범위별로 원인을 추적할 수 있도록 한다.

### 직접 확인한 것

- 변경 전 메모리 사용량: Flash 24,548 B(text 24,456 + data 92), RAM 6,544 B(data 92 + bss 6,452) (`arm-none-eabi-size`, 2026-12-26, 브랜치 `day8-rtos`).
- 변경 전 `.ioc` 파일에서 활성화된 타이머가 없음을 확인하였다(사용 IP: CAN1, NVIC, RCC, SYS, USART1). 따라서 TIM6을 HAL 시간 기준으로 사용하더라도 기존 타이머 설정과 충돌하지 않는다.

- 생성 코드에서 HAL 시간 기준이 TIM6(우선순위 15, 프리스케일러 83, 자동 재장전 값 999 → 1 kHz)으로 설정되었으며, SysTick 우선순위는 15, CAN 인터럽트 우선순위는 5·6·7, FreeRTOS 포트는 `GCC/ARM_CM4F`임을 확인하였다. 또한 `main.c`의 `USER CODE 2` 영역 이후 `osKernelInitialize()` → `MX_FREERTOS_Init()` → `osKernelStart()` 순으로 호출되는 것을 확인하였다.
- 생성 코드의 실행 흐름을 확인한 결과, `osKernelStart()`가 정상적으로 스케줄러를 시작하면 `USER CODE BEGIN 3` 영역의 기존 메인 루프는 실행되지 않는다. 따라서 기존 메인 루프의 처리 로직을 태스크로 이전한 후 보드에 다운로드한다.
- 메모리 사용량은 Flash 24,548 B → 38,972 B(+14,424 B), RAM 6,544 B → 26,448 B(+19,904 B)로 증가하였다. `firmware.map`의 오브젝트 파일별 크기를 합산한 결과, D-74 증가분의 대부분(Flash 13,899 B, RAM 19,893 B)이 FreeRTOS 및 TIM HAL 관련 코드와 데이터에서 발생한 것으로 확인하였다.
- `firmware.map`을 통해 TCB 하나의 크기가 608 B(`0x260`)이며, `configMAX_PRIORITIES` 56에 따른 우선순위별 준비 목록의 크기가 1,120 B임을 확인하였다.
- CubeMX에서 기본 `defaultTask`의 삭제 버튼이 동작하지 않음을 확인하였으며, 기존 태스크를 superTask로 전환하는 방식으로 대체하였다.

- 보드 실행 결과, 힙의 최소 잔여 공간은 5,320 B이며 최대 사용량은 10,040 B이다. superTask의 실제 스택 할당량(512 word)을 반영한 추정값과 유사한 수준임을 확인하였다.

### 아직 확인하지 않은 것

- FreeRTOS 힙의 최소 잔여 공간. → 보드 실행 후 `xPortGetMinimumEverFreeHeapSize()`의 반환값을 하트비트에 출력하여 측정한다.
- 태스크별 최소 잔여 스택 크기. → `uxTaskGetStackHighWaterMark()`의 반환값을 하트비트에 출력하여 확인한다.
- `configUSE_NEWLIB_REENTRANT` 비활성화에 따른 TCB 크기 변화 및 비활성화 상태에서 여러 태스크의 `snprintf()` 호출에 대한 스레드 안전성.
- HAL 틱과 FreeRTOS 틱 간의 차이가 시간 경과에 따라 일정하게 유지되는지 여부. → 하트비트에 두 틱 값을 함께 출력하여 확인한다.

## Day 8: 태스크 본문과 슈퍼루프 이전 (`tasks.c`, `log_evt.h`, `can_drv.c`, `diag.c`, `main.c`, D-75~D-79)

### 기준 자료
- [FreeRTOS: 태스크 알림 `vTaskNotifyGiveFromISR` / `ulTaskNotifyTake`](https://www.freertos.org/vTaskNotifyGiveFromISR.html)
- [FreeRTOS: `vTaskDelayUntil`](https://www.freertos.org/vtaskdelayuntil.html)
- [FreeRTOS: 뮤텍스와 우선순위 상속](https://www.freertos.org/Real-time-embedded-RTOS-mutexes.html)
- [FreeRTOS 공식 도서 *Mastering the FreeRTOS Real Time Kernel*: 자원 관리(Gatekeeper Task)](https://www.freertos.org/Documentation/02-Kernel/07-Books-and-manual/01-RTOS_book)
- [CMSIS-RTOS v2: Message Queue, Mutex](https://arm-software.github.io/CMSIS_5/RTOS2/html/group__CMSIS__RTOS__Message.html)
- Day 1~7의 슈퍼루프 처리 순서(`main.c` USER CODE 3) 및 로그 출력 형식

### 같은 점
- 진단, 고장 판정 및 DTC 관련 모듈(`diag.c`, `isotp.c`, `uds.c`, `dtc.c`, `fault.c`)의 기존 핵심 처리 로직을 유지하였다. PC 단위시험 대상 파일은 수정하지 않았다.
- 하트비트의 `diag`, `dtc` 로그와 `evt reg`, `evt cycle`, `fdc`, `evt reset` 이벤트 로그의 출력 형식은 Day 7과 동일하게 유지하였다.
- 수신 프레임은 Day 2에서 구현한 링 버퍼를 통해 전달된다.

### 바꾼 점과 이유
- **수신 알림 훅 (D-76):** `can_drv.c`는 수신 인터럽트 처리 마지막 단계에서 weak 함수인 `can_drv_rx_isr_hook()`을 호출하며, `tasks.c`에서 해당 함수를 재정의하여 diagTask에 수신 알림을 전달한다. CAN 드라이버의 FreeRTOS 의존성을 제거하기 위한 구조이다. 스케줄러 시작 전에는 태스크 알림을 전달하지 않는다.
- **CF 연속 송신 (D-77, D-78):** `isotp_poll()`은 호출당 CF 하나를 송신하므로, diagTask가 1 ms 주기로만 처리하면 STmin이 0인 경우에도 CF 송신 간격이 약 1 ms로 증가한다. 이를 방지하기 위해 `diag_cf_due()`로 송신 가능한 CF가 남아 있는지 확인하고, 송신 메일박스가 확보될 때마다 후속 CF를 송신하도록 구현하였다. ACK 미수신 등으로 송신 메일박스가 장시간 점유되는 상황을 고려하여 메일박스 대기 시간을 최대 2 ms로 제한하였다.
- **diagTask (D-78):** 수신 알림 또는 1 ms의 대기 시간 만료에 따라 활성화된다. FC 수신 이후의 CF 송신, N_Bs/N_Cr 타임아웃, S3 타임아웃 및 리셋 대기 처리는 추가 프레임 수신 없이도 시간 경과에 따라 수행되어야 하기 때문이다.
- **dtcMutex 보호 범위 (D-78):** 초기 설계에서는 `0x19`, `0x14` 서비스 처리 구간만 보호할 계획이었으나, 실제 구현에서는 수신 프레임 처리부터 응답 생성까지의 구간을 보호한다. 기능 주소 요청은 `diag_on_frame()` 내부에서 직접 처리되므로, 외부에서 요청 종류를 구분하려면 `diag.c`의 추가 수정이 필요하기 때문이다. 뮤텍스 획득에 실패하면 NRC `0x21`을 반환하는 대신 다음 1 ms 처리 시점으로 요청 처리를 연기한다.
- **faultTask (D-78):** `vTaskDelayUntil()`을 사용하여 10 ms의 고장 판정 주기를 유지하며, UART 명령 적용과 고장 판정을 동일한 태스크에서 수행한다. `fault_init()`의 호출 위치를 태스크 시작 시점으로 변경하여 부팅 출력 시간이 최초 판정 간격(`gapmax`)에 포함되지 않도록 하였다. HAL 틱이 예정된 판정 시각에 도달하지 않은 경우에는 1 ms 후 판정을 수행하고, 이후 태스크의 기상 기준 시각도 1 ms 늦추도록 구현하였다.
- **FDC 이벤트 (D-75 보완):** FDC 로그의 타임스탬프가 실제 판정 시점을 나타내도록 faultTask에서 세 DTC의 FDC 값을 하나의 이벤트(`LOG_EVT_FDC`)로 전달한다. 초기 설계에서는 logTask가 FDC 값을 직접 조회하도록 계획하였으나, 이 경우 로그에 기록되는 시각이 실제 판정 시점보다 최대 10 ms 늦어질 수 있다고 판단하여 변경하였다.
- **logTask (D-78):** USART1의 송신 및 수신 처리를 전담한다. 하트비트에 큐 유실 건수, 큐 최대 대기 항목 수, 뮤텍스 획득 실패 건수, 틱 위상 보정 횟수, 힙 및 스택의 최소 잔여 공간, HAL 틱과 FreeRTOS 틱을 기록하는 `rtos` 로그를 추가하였다.
- **리셋 직전 출력 (D-78):** `diag_reset_hook()`을 `tasks.c`로 이전하고, `vTaskSuspendAll()` 호출 이후 USART 레지스터에 직접 접근하여 로그를 출력하도록 구현하였다. logTask가 HAL 송신을 수행 중인 경우 추가 HAL 송신 요청에 대해 `HAL_BUSY`가 반환될 수 있기 때문이다.
- **`main.c` 정리 (D-79):** 진단 모드의 기존 메인 루프 처리 로직과 출력 함수를 제거하였다. `APP_MODE_RX_TEST`(Day 1 수신 시험)는 메인 루프 기반으로 구현되어 있으므로, RTOS 스케줄러가 정상적으로 시작된 이후에는 실행되지 않는다.

### 직접 확인한 것
- 빌드 결과: Flash 43,496 B, RAM 26,464 B.
- 회귀 시험 결과: 21/21 PASS. `rdbi_multi_cf`의 응답 시간은 2.7 ms로 Day 7과 동일한 수준이다 (`logs/day8_regression.txt`).
- 응답 시간 측정 결과(500회): 중앙값 0.509 ms, 최댓값 0.565 ms, 1.5 ms 초과 응답 0건 (`logs/day8_latency*`).
- 리셋 시나리오 3건 모두 `evt reset` 로그가 정상적으로 출력된 이후 재부팅되었으며, 소프트웨어 리셋 플래그(`SFT`)가 확인되었다.
- 약 250초간의 보드 실행 및 500회의 응답 시간 측정에서 `gapmax=10`, `mtxfail=0`, `logdrop=0`, `fretry=0`이 유지되었다.
- 지속 고장에 대한 DTC 등록 시간은 40 ms(`lat=40`)로 측정되었다. 측정 시작점이 명령 적용 시점으로 변경되었으므로 Day 5~7의 측정 결과(44~50 ms)와 직접 비교할 수 없다.
- FreeRTOS 힙의 최소 잔여 공간은 5,320 B이다. 태스크별 최소 잔여 스택 크기(word)는 diagTask 418, faultTask 186, logTask 309, superTask 480으로 측정되었다.

### 아직 확인하지 않은 것
- 응답 시간 중앙값 증가분(13 µs)에 대한 구간별 실행 시간. → DWT 사이클 카운터를 활용하여 수신 인터럽트 발생 시점과 `diag_step()` 진입 시점을 기록한다.
- 뮤텍스 획득 실패 시 처리 연기 경로(다음 1 ms 처리 시점) 및 CF 송신 메일박스 대기 시간 제한(2 ms)의 실제 동작. → 고장 주입 시험을 통해 검증한다.
- UART 명령을 짧은 간격으로 연속 입력할 때의 수신 오버런 발생 여부(logTask의 10 ms 폴링 방식에 따른 한계).
- 다중 프레임 응답의 시간 분포.
- superTask의 스택 크기가 설계값(256 word)과 달리 512 word로 생성되었다. → WWDG 적용 단계에서 수정한다.

## Day 8: 생존 감시와 WWDG (`firmware.ioc`, `wdg.c/h`, `tasks.c` SuperTask, `main.c` 부팅 기록, D-80~D-82)

### 기준 자료
- [RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf): WWDG 동작 원리(카운터, 갱신 허용 구간, EWI, 타임아웃 계산식), 백업 SRAM 및 백업 도메인 쓰기 접근 허용(PWR_CR.DBP)
- [UM1725](https://www.st.com/resource/en/user_manual/um1725-description-of-stm32f4-hal-and-lowlayer-drivers-stmicroelectronics.pdf): `HAL_WWDG_Init`, `HAL_WWDG_Refresh`, `HAL_WWDG_EarlyWakeupCallback`, `HAL_PWR_EnableBkUpAccess`
- AUTOSAR WdgM의 Alive Supervision 개념 (세부 사양 대조 필요)

### 같은 점
- CubeMX에서 생성한 `MX_WWDG_Init()`과 HAL WWDG API를 별도의 수정 없이 사용한다.
- 단일 감독 태스크가 WWDG 갱신을 전담하고, 개별 태스크는 생존 보고만 수행하는 구조는 일반적인 생존 감시 방식과 동일하다.

### 바꾼 점과 이유
- **WWDG 초기화를 superTask 시작으로 이동 (D-80):** 부팅 로그 출력 및 시스템 초기화 시간이 WWDG 타임아웃(약 49.9 ms)을 초과하면 최초 갱신 전에 리셋이 발생하여 반복적인 리셋으로 이어질 수 있다. 이를 방지하기 위해 CubeMX의 자동 초기화 함수 호출을 비활성화하고, superTask 시작 시 `MX_WWDG_Init()`을 직접 호출하도록 변경하였다.
- **창 0x6F, 분주 8 (D-80):** 20 ms의 갱신 주기가 갱신 허용 구간(약 12.5~49.9 ms)의 전반부에 위치하도록 설정하였다. 가장 높은 태스크 우선순위를 갖는 superTask의 주기적 실행 특성을 고려하여, 조기 갱신보다 실행 지연에 대한 시간적 여유를 더 크게 확보하기 위함이다.
- **태스크별 판정 기준 (D-82):** diagTask와 faultTask는 20 ms 이내에 1회 이상 생존 보고를 수행해야 하며, logTask는 블로킹 UART 출력에 따른 실행 지연을 고려하여 100 ms 이내에 1회 이상 보고하도록 설정하였다. 생존 보고 누락을 감지하면 고장 상태를 유지하고 WWDG 갱신을 중단한다.
- **리셋 기록을 백업 SRAM에 저장 (D-81):** CubeMX의 코드 재생성 과정에서 링커 스크립트가 갱신되어 수동으로 정의한 `.noinit` 영역이 유실될 수 있으므로, 리셋 이후에도 감시 기록을 유지하기 위해 백업 SRAM을 사용한다.
- **시험 명령 `H`, `J` (D-82):** CPU를 지속적으로 점유하는 무한 루프 고장과 태스크가 실행되지 않는 영구 대기 고장을 재현하도록 구현하였다. `WDG_TEST_KEYS`를 통해 시험 명령을 빌드에서 제외할 수 있다.
- **하트비트에 갱신 횟수와 간격 최솟값·최댓값 추가 (D-82):** 실제 WWDG 갱신 간격을 측정하고, 갱신 허용 구간의 상한 및 하한에 대한 시간적 여유를 확인하기 위함이다.

### 직접 확인한 것
- 생성 코드: WWDG 분주 8, 창 값 111(`0x6F`), 초기 카운터 값 127(`0x7F`), EWI 활성화, 인터럽트 우선순위 4, `main.c`에서 `MX_WWDG_Init()` 자동 호출 제거, superTask 스택 크기 256 word.
- 메모리 사용량: Flash 44,936 B, RAM 26,516 B. FreeRTOS 힙의 최소 잔여 공간은 6,344 B이며, superTask의 최소 잔여 스택 크기는 210/256 word이다.
- 실험 ④: `H`와 `J` 명령에 대해 각각 4회씩 총 8회 시험을 수행하였으며, 모든 시험에서 WWDG 리셋이 발생하였다. 보고 누락 감지 시간은 29 ms 또는 39 ms, 리셋 시간은 57.8~68.8 ms(추정값), 마지막 WWDG 갱신부터 조기 경고 인터럽트 발생까지의 시간은 48~49 ms이다.
- 정상 동작 관측 구간에서 오검출에 의한 리셋은 발생하지 않았으며, WWDG 갱신 간격은 20 ms로 유지되었다. 소프트웨어 리셋 시나리오 3건 모두 리셋 원인이 `SFT`로 기록되었으며, 조기 경고 인터럽트 발생 기록은 확인되지 않았다.

### 아직 확인하지 않은 것
- 임의의 고장 발생 시점에 따른 감지 시간 범위 전체 및 최솟값·최댓값. → 고장 주입 지연 시간을 무작위로 설정하는 시험 명령을 추가한다.
- logTask 단독 정지 및 superTask 자체의 정지에 대한 WWDG 동작.
- 갱신 허용 구간 이전의 조기 갱신에 따른 WWDG 리셋 동작.
- 주 전원 차단 이후 백업 SRAM의 데이터 유지 여부(VBAT 공급 및 백업 레귤레이터 설정에 따라 달라짐).
- 리셋 원인 DTC 기록 및 진단기를 통한 조회(H3b).

## Day 8: 리셋 원인 DTC (`dtc.c/h`, `fault.c`, `main.c`, `tasks.c` 하트비트, 단위시험, D-83~D-85)

### 기준 자료
- `decisions.md` 2026-12-26 "리셋 원인 DTC 코드" (코드 선정 근거: SAE J2012 공식 문서 소개 및 실제 차량 정비 자료의 사용 사례)
- [RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf): RCC_CSR의 리셋 원인 플래그(`WWDGRSTF`, `SFTRSTF`, `PINRSTF`) 및 `RMVF`를 통한 플래그 초기화
- Day 5 `dtc.c`의 `on_failed()`/`on_passed()` 기반 상태 비트 갱신 규칙

### 같은 점
- DTC 상태 비트 갱신에는 기존 DTC와 동일한 `on_failed()`/`on_passed()` 함수를 사용한다.
- 저장 방식(RAM), `14 FF FF FF`를 통한 DTC 삭제 및 운전 사이클 전환 처리는 기존 DTC와 동일하게 유지한다.

### 바꾼 점과 이유
- **최종 결과 보고 함수 `dtc_report_final()` (D-83):** 부팅 시 1회만 검사하는 이벤트는 기존 디바운스 문턱값(5회)에 도달할 수 없으므로, 디바운스를 적용하지 않고 최종 고장 또는 통과 판정 결과를 직접 기록하도록 구현하였다. 디바운스 카운터를 양수 또는 음수 문턱값으로 설정하여 FDC가 각각 127 또는 −128이 되도록 하였다.
- **판정 대상 분리 `DTC_MON_COUNT` (D-84):** `fault.c`의 10 ms 주기 판정 루프에서 리셋 원인 DTC의 상태가 반복적으로 통과 판정으로 갱신되는 것을 방지하기 위해 주기 고장 판정 대상을 기존 3개 DTC로 제한하였다.
- **정상 부팅도 통과로 기록 (D-84):** 정상 부팅 시 판정 결과를 기록하지 않으면 리셋 원인 DTC만 미시험 상태(`0x50`)로 유지된다. 이 경우 `19 01 FF` 응답의 DTC 개수가 1건이 되어 기존 회귀 시험의 기대값과 일치하지 않으므로, 정상 부팅 시에도 통과(PASSED) 판정을 명시적으로 기록하도록 구현하였다.
- **리셋 플래그 초기화 이전에 원인 정보 확보 (D-84):** 기존 부팅 코드는 리셋 원인을 출력한 직후 플래그를 초기화하므로, 초기화 이전의 RCC_CSR 값을 `boot_csr`에 저장한다. 리셋 원인 DTC는 `diag_init()` 내부의 `dtc_init()`을 통해 DTC 테이블을 초기화한 이후 기록한다.
- **하트비트 `rst=` 추가 (D-85):** Day 5~8의 기존 로그와 비교할 수 있도록 `dtc` 로그의 출력 형식을 유지하고, 마지막에 리셋 원인 DTC 상태(`rst=`)를 추가하였다. FDC 이벤트(`LOG_EVT_FDC`)에는 주기 고장 판정 대상인 기존 3개 DTC의 FDC 값만 포함한다.

### 직접 확인한 것
- 빌드 결과: Flash 45,060 B(+124 B), RAM 26,540 B(+24 B). RAM 증가분은 DTC 테이블과 고장 정보 테이블에 각각 항목 1개가 추가된 데 따른 것이다.
- 단위시험: `test_dtc` 50 checks(+9: `test_init_status` 2, `test_report_final` 7), `test_fault` 17 checks, `test_uds` 97 checks로, 총 164개 검증 항목을 모두 통과하였다(0 failed). `test_uds`는 리셋 원인 DTC 추가에 따라 `19 01 FF`의 기대 DTC 개수만 3건에서 4건으로 수정하였다. `test_fault`는 기존 시험 코드의 수정 없이 통과하였으며, 이를 통해 판정 대상 분리(`DTC_MON_COUNT`)가 기존 고장 판정 동작에 영향을 미치지 않았음을 확인하였다.
- 보드 실험 ⑤: WWDG 리셋 이후 `0x2F` 3/3, 정상 부팅 이후 `0x00` 3/3(핀 리셋 2회, `11 01`에 의한 소프트웨어 리셋 1회), DTC 삭제 이후 `0x50` 2/2를 확인하였다. 하트비트에 기록된 상태 바이트와 진단기 조회 결과가 일치하였으며, 기존 회귀 시험의 21개 시나리오를 모두 통과하였다(21/21 PASS).

### 아직 확인하지 않은 것
- 전원 인가(POR)에 따른 부팅 시 리셋 원인 DTC 기록 동작.
- IWDG, BOR 등 WWDG 이외의 리셋 원인에 대한 처리 동작(현재 설계에서는 통과로 기록).
- WWDG 리셋에 대한 자동 시험(UART 시험 명령과 Tester 간 연계 방식).

## Day 8: 스택 오버플로 훅과 HardFault 기록 (`freertos.c` 훅, `stm32f4xx_it.c`, `tasks.c`, `wdg.h`, `main.c`, D-86)

### 기준 자료
- [FreeRTOS: 스택 오버플로 검사 방법 1·2, `vApplicationStackOverflowHook`](https://www.freertos.org/Stacks-and-stack-overflow-checking.html)
- [FreeRTOS: `vTaskGetInfo`, `TaskStatus_t`](https://www.freertos.org/vTaskGetInfo.html)
- `decisions.md` 2026-12-26 "스택 오버플로·HardFault 처리"

### 같은 점
- 스택 오버플로 검출에는 FreeRTOS의 검사 방법 2(스택 경계의 16 B 검사 패턴 확인)를 그대로 사용한다.
- 리셋 이후 고장 정보를 확인할 수 있도록 D-81에서 구현한 백업 SRAM 기록 구조에 필드를 추가한다.

### 바꾼 점과 이유
- **훅에서 즉시 리셋하지 않고 실행 중단 (D-86):** `NVIC_SystemReset()`을 호출하면 리셋 원인이 `SFT`로 기록되어 기존 정상 소프트웨어 리셋과 구분하기 어렵다. 훅에서 실행을 중단하면 WWDG 갱신이 중단되어 리셋이 발생하며, 재부팅 이후 리셋 원인 DTC를 등록할 수 있다.
- **훅에서 `snprintf` 미사용:** 스택 오버플로로 인해 인접 TCB의 newlib 재진입 구조체가 손상되었을 가능성을 고려하여 UART 레지스터에 직접 접근하는 방식으로 출력한다.
- **HardFault 처리기에 고장 기록 기능만 추가:** CubeMX에서 생성한 기존 무한 루프 구조를 유지하고, 무한 루프 진입 이전에 고장 원인을 기록한다.
- **시험 명령 `S`의 배열 크기 산정 방식 수정 (D-86 보완):** 초기에는 최소 잔여 스택 크기에 128 B를 더하여 배열 크기를 결정하였으나, 호출 시점의 스택 위치가 과거 최저점보다 높은 주소에 있어 스택 경계까지 덮어쓰지 못하였다(실험 ⑥ 1차). 이에 따라 `vTaskGetInfo()`에서 얻은 `pxStackBase`와 현재 스택 위치 간의 주소 차이를 기준으로 배열 크기를 산정하도록 수정하였다.

### 직접 확인한 것
- 실험 ⑥ 2차: 스택 오버플로 훅 검출(3/3) → `PIN WWDG` 리셋 → `fault rec cause=STKOVF task=faultTask` 기록 및 리셋 원인 DTC 상태 `0x2F` 확인.
- 1차 시험에서는 `S` 명령 실행 이후에도 faultTask의 최소 잔여 스택 크기가 8 words로 유지되었으며, 하트비트 출력을 통해 의도한 스택 오버플로가 발생하지 않았음을 확인하였다.
- 회귀 시험 21/21 PASS. 메모리 사용량은 Flash 46,432 B, RAM 26,548 B로 측정되었다.

### 아직 확인하지 않은 것
- 훅 진입부터 리셋까지의 시간(HAL 틱 갱신 중단으로 측정 불가). → 훅 진입 및 EWI 발생 시점의 DWT 사이클 카운터 값을 기록하여 리셋 시간 추정.
- HardFault 처리 경로의 실제 동작(실험 중 HardFault 미발생). → 접근이 허용되지 않는 메모리 주소에 접근하는 고장 주입 시험을 통해 검증.
- faultTask 이외의 태스크에서 스택 오버플로 발생 시 검출 및 처리 동작.

## Day 8: 자원 여유량 DID `0x0102` (`did.c/h`, `tasks.c` `update_resource_did`, `test_uds.c`, D-87)

### 기준 자료
- Day 4 `did.c`의 DID 테이블 구조 및 `did_set_window_pos()` 설정 함수 방식
- [FreeRTOS: `uxTaskGetStackHighWaterMark`, `xPortGetMinimumEverFreeHeapSize`](https://www.freertos.org/uxTaskGetStackHighWaterMark.html)
- `decisions.md` 2026-12-26 "자원 여유량 DID"

### 같은 점
- 기존 DID 테이블에 항목을 추가하는 방식을 유지하며, `0x0101`과 동일하게 제조사 정의 DID 범위에 할당하고 확장 세션에서만 조회할 수 있도록 제한한다.
- `did.c`는 FreeRTOS에 직접 의존하지 않고 설정 함수를 통해 자원 여유량을 전달받는 구조로 구현하여 기존 PC 단위시험 환경을 유지한다.

### 바꾼 점과 이유
- **logTask에서 1초마다 갱신:** 진단 요청마다 스택 영역을 검사하면 응답 시간이 증가할 수 있으므로 주기적으로 측정한 값을 저장한다. 최소 잔여 메모리 크기는 동일 실행 구간에서 증가하지 않는 누적 최솟값이므로, 최대 약 1초의 갱신 지연을 허용하는 방식으로 설계하였다.
- **`dtcMutex`를 통한 갱신·조회 보호:** 10 B의 자원 여유량 데이터를 갱신하는 도중 조회가 발생하여 서로 다른 시점의 측정값이 혼재하는 것을 방지한다. `dtcMutex`는 DTC 테이블과 자원 여유량 DID 데이터를 함께 보호한다.
- **단위를 바이트(B)로 통일:** 하트비트의 스택 출력 단위(word)와 달리 DID 응답에서는 바이트 단위로 통일하여 진단기에서 별도의 단위 변환 없이 해석할 수 있도록 한다.

### 직접 확인한 것
- 단위시험 `test_rdbi_resources`: 기본 세션에서 NRC `0x31` 반환, 확장 세션에서 전체 응답 메시지 13 B 반환 확인.
- 실험 ③: 응답 데이터 길이 10 B 및 다섯 자원 여유량 값과 하트비트 출력값의 일치 여부 확인(3/3). 기본 세션에서는 `7F 22 31` 응답 확인.
- 단위시험: `test_uds` 99 checks(+2: `test_rdbi_resources`에서 기본 세션 NRC `0x31` 반환 및 확장 세션 13 B 응답 검증), `test_dtc` 50 checks, `test_fault` 17 checks로, 전체 166개 검증 항목을 통과(0 failed). 기존 DID 시험도 수정 없이 모두 통과.

### 아직 확인하지 않은 것
- 1초 갱신 주기 사이에 자원 여유량이 감소하는 경우의 DID 반영 지연(측정 구간에서 값의 변화가 발생하지 않음).

## D-88~90 시작 시 자가 점검 (RAM March C-, Flash CRC, DID `0x0103`)

**기준 자료**
- March C- 알고리즘: van de Goor, "Testing Semiconductor Memories" (1991)의 원소 순서(↑w0, ↑r0w1, ↑r1w0, ↓r0w1, ↓r1w0, ↑r0)
- STM32F4 CRC 장치: RM0090의 "CRC calculation unit" 장(다항식 `0x04C11DB7`, 초기값 `0xFFFFFFFF`, 32비트 word 입력)
- FreeRTOS `configAPPLICATION_ALLOCATED_HEAP`: FreeRTOS 메모리 관리 문서
- DWT 사이클 카운터: ARMv7-M Architecture Reference Manual

**같은 점**
- March C- 알고리즘의 6개 March Element 실행 순서 및 메모리 접근 방향을 유지한다.
- 하드웨어 CRC 장치의 사용 방식을 따른다(`CR` 레지스터에 RESET 비트를 설정한 뒤, `DR` 레지스터에 word 단위로 데이터를 순차적으로 기록하고 최종 CRC 값을 읽음).

**바꾼 점과 이유**
- RAM 검사 범위를 FreeRTOS 힙 배열 `ucHeap`으로 제한하였다. 스케줄러 시작 전에는 힙 영역을 사용하지 않으므로 기존 데이터를 보존할 필요가 없다. 반면 스택, `.data`, `.bss` 영역까지 검사하려면 데이터 초기화 및 스택 사용을 고려한 별도의 시작 코드가 필요하다.
- 배경 패턴은 `0x00000000`과 `0x55555555` 두 종류를 사용한다. 기존 March C-의 비트 단위 0/1 검사를 word 단위로 구현하므로, 인접 비트가 서로 다른 값을 갖는 배경 패턴을 추가하였다.
- 검사 완료 이후 힙 영역을 0으로 초기화한다. `heap_4`는 초기화 과정에서 기존 메모리 내용에 의존하지 않지만, 검사에 사용한 데이터 패턴이 남지 않도록 한다.
- Flash CRC 계산 범위의 끝을 `_sidata + (_edata − _sdata)`로 정의하였다. 기존 링커 심볼을 활용하므로 링커 스크립트(`.ld`)를 별도로 수정할 필요가 없다.
- RAM 검사 실패 시에만 부팅을 중단한다. Flash CRC는 비교할 기준값이 아직 정의되지 않았으므로 산출 및 기록만 수행한다.
- PC 검증용 `flash_crc.py`는 STM32 하드웨어 CRC 장치와 동일한 계산 결과를 얻기 위해 입력 및 출력 비트 반전 없이, little-endian 방식으로 해석한 32비트 word 단위의 데이터를 처리하도록 직접 구현하였다.

**직접 확인한 것**
- 단위시험: `test_uds` 101 checks 통과(DID `0x0103` 전체 응답 20 B, DID `0x0102` 전체 응답 13 B).
- 보드에서 산출한 CRC와 PC 계산값 `08D561AF` 및 계산 범위 48,004 B가 모두 일치하였다(7/7).
- RAM 검사 7/7 PASS. RAM 검사 시간은 PIN 리셋에서 11,080 µs, SFT 리셋에서 11,052 µs로 측정되었으며, Flash CRC 계산 시간은 2,451 µs로 측정되었다.
- DID `0x0103`: 기본 세션에서 `7F 22 31` 반환, 확장 세션에서 응답 데이터의 다섯 항목이 부팅 메시지의 출력값과 모두 일치함을 확인하였다.
- 회귀 시험 21/21 PASS.
- 메모리 사용량: text 47,896 B / data 100 B / bss 26,472 B (직전 빌드 대비 Flash +1,564 B, RAM +24 B).

**아직 확인하지 않은 것**
- RAM 검사 실패(FAIL)에 따른 부팅 중단 경로의 실제 보드 동작(고장 주입 시험 미수행).
- March C-의 고장 검출 능력에 대한 실제 보드 검증(stuck-at fault, coupling fault 등 미재현).
- PIN/SFT 리셋 간 RAM 검사 시간 차이(28 µs)의 발생 원인.
- `-O2` 빌드 환경에서의 검사 소요 시간 및 `-O0` 빌드 대비 성능 차이.

## D-91 TIM1 PWM, TIM5 엔코더 설정 (CubeMX)

**기준 자료**
- RRC Lite 회로도(판매사 제공) 2쪽: 드라이버 U2/U5/U9/U10, 엔코더 커넥터 M1~M4
- STM32F407 데이터시트 Table 9 (Alternate Function Mapping)
- RM0090: TIM1(고급 타이머), TIM2~TIM5(엔코더 인터페이스 모드)

**같은 점**
- CubeMX의 PWM Mode 1 및 Encoder Mode TI1 and TI2 설정 절차를 적용하였다.

**바꾼 점과 이유**
- ARR을 8399로 설정하여 PWM 주파수를 20 kHz로 구성하였다(SA8870C PWM 상한보다 낮은 값).
- Pulse를 0으로 설정하여 초기 출력이 발생하지 않도록 하였다.
- 엔코더 입력 필터를 5로 설정하고 풀업을 적용하였다(홀 센서 출력 형태 미확인).

**직접 확인한 것**
- 생성된 `tim.c`의 설정값
- `HAL_TIM_MspPostInit`의 PE13/PE14 AF1 설정
- 빌드 크기 증가: Flash 3,704 B, RAM 144 B

**아직 확인하지 않은 것**
- 엔코더 출력 형태(오픈 컬렉터 여부)
- 입력 필터 설정값의 적정성

## D-92~94 motor.c (듀티 변환, slow/fast decay, 엔코더 부호)

**기준 자료**
- SA8870C 데이터시트: IN1/IN2 동작(정방향, 브레이크, 관성 회전), 내부 풀다운, 슬립 조건, 전류 제한 식
- TI DRV8870 데이터시트: 동일 계열의 PWM 제어 표
- ST HAL `stm32f4xx_hal_tim.c`: `HAL_TIM_PWM_Start()`의 고급 타이머 MOE 활성화 처리 및 `HAL_TIM_Encoder_Start(TIM_CHANNEL_ALL)`

**같은 점**
- 데이터시트의 입력 조합(구동 방향 입력 High, 반대 방향 입력 PWM)을 적용하였다.

**바꾼 점과 이유**
- 듀티 단위를 ‰로 정의하여 ARR 변경과 관계없이 상위 제어 코드를 유지하도록 하였다.
- 듀티 상한 80%를 변환 함수 내부에서 제한하고, 부호 반전 전에 상한을 적용하여 `-32768` 초과에 따른 오버플로를 방지하였다.
- 정지(0)는 두 입력을 모두 Low로 설정하여 리셋 상태와 일치시켰다.
- slow decay에서 두 입력을 항상 High로 유지하기 위해 CCR을 ARR+1로 설정하였다(PWM Mode 1: CNT < CCR).
- 엔코더 부호 반전은 `motor_count()` 한 곳에서 처리하도록 하였다.

**직접 확인한 것**
- `test_motor` 12 checks 통과
- 실험 ①에서 모터 출발 문턱, 속도 및 방향 확인

**아직 확인하지 않은 것**
- 모터 전류
- PWM 파형(오실로스코프 미사용)

## D-95~98 pid.c, win.c, motorTask, 스텝 기록

**기준 자료**
- 이산 PI 제어 및 조건부 적분(Anti-windup)의 일반적인 수식
- FreeRTOS `vTaskDelayUntil`, `taskENTER_CRITICAL` 문서
- ARMv7-M DWT CYCCNT

**같은 점**
- `u = Kp·e + Σ Ki·e·dt` 형태의 이산 PI 제어를 적용하였다.
- 출력 포화 방향과 오차 방향이 같을 때 적분을 제한하였다.

**바꾼 점과 이유**
- 양자화 잡음으로 인해 D항은 적용하지 않았다.
- 오차 단위는 카운트, 목표 위치 단위는 ‰로 정의하였다.
- 끝 위치에서 바깥 방향으로 작용하는 출력만 차단하고, 개방 루프 시험 모드에는 위치 제한을 적용하지 않았다.
- PWM은 `motorTask`에서만 제어하고, 다른 태스크의 요청은 임계 구역을 통해 전달하도록 구성하였다.
- 측정 데이터는 RAM에 2초간 저장하고, `logTask`에서 8줄씩 나누어 출력하도록 하였다.

**직접 확인한 것**
- `test_win` 통과
- 제어 주기: 4,986~5,013 µs
- 힙 최소 여유: 4,696 B
- WWDG 감시 정상 동작(`ref=20-20`)

**아직 확인하지 않은 것**
- `motorTask` 정지에 따른 WWDG 리셋 동작(motorTask 단독 정지 시험 미실시)
- 스택 최소 여유

## D-99 analysis/step_response.py

**기준 자료**
- 상승 시간(10~90%), 오버슈트, 정착 시간(허용 밴드)의 일반적인 정의

**바꾼 점과 이유**
- 정착 밴드는 `REQ-WIN-001`과 동일한 ±10‰로 설정하였다.
- 기록 종료 시점까지 허용 밴드에 진입하지 못한 경우 `NaN`으로 처리하였다(미정착).
- 오버슈트는 스텝 크기 대비 백분율로 계산하였다.

**직접 확인한 것**
- 실험 ②·③의 결과 표와 그래프를 원본 로그의 최대·최소 위치와 대조하였다.

## D-100~101 기본 이득, 정지 밴드, 데드존 보상, 끝 근처 감속

**기준 자료**
- 실험 ①: 출발 문턱 10%
- 실험 ②: Kp 비교
- 실험 ③: 끝 위치 초과 및 미정착

**바꾼 점과 이유**
- 정지 밴드는 ±5‰로 설정하였다(성공 기준의 절반).
- 데드존 보상은 출발 문턱에 해당하는 100‰로 설정하였다.
- 끝 위치까지 700카운트 이내인 구간에서 출력 상한을 600‰에서 100‰까지 낮추도록 설정하였다.

**직접 확인한 것**
- `test_win` 27 checks 통과
- 실험 ③ 재측정 8회 수행

**아직 확인하지 않은 것**
- 다른 부하 조건에서의 감속 상수 적정성
- 끝 위치 초과 문제는 해결되지 않았으며, 속도 기반 제어 적용이 필요하다.

## D-102~112 wincom.c/h, test_wincom.c (협조 제어 메시지, 통신 두절 판정)

**기준 자료**
- ISO 26262-1의 FTTI 개념(감지 시간 + 반응 시간), AUTOSAR E2E의 alive counter 개념(공개 명세 요약)
- Day 2 `isotp.c`의 시각 비교 방식(`(int32_t)(now − deadline)`)

**같은 점**
- 시각을 인자로 전달받는 HAL 비의존 구조와 PC 기반 단위시험 방식은 `isotp.c`, `fault.c`, `win.c`와 동일하다.

**바꾼 점과 이유**
- 명령 실행 조건을 "req_id 변경"으로 정의하였다. 동일 명령의 주기적 송신과 새로운 명령을 구분하여 통신 복구 시 의도하지 않은 재구동을 방지한다.
- 부팅 후 최초 수신 프레임은 기준값으로만 사용한다(REQ-SAFE-001).
- alive counter의 값이 변경되지 않은 횟수(`rx_stale`)만 집계하며, 판정에는 사용하지 않는다. AUTOSAR E2E와 같이 판정 조건에 반영하는 방식은 Day 19의 검토 후보이다.
- 수신 시각이 현재 시각보다 늦은 경우 경과 시간을 음수로 처리하도록 하였다(D-109).

**직접 확인한 것**
- `test_wincom` 32개 검증 항목(최초 수신 프레임 미실행, 반복 명령 무시, 유효하지 않은 프레임, 149/150 ms 경계 조건, 수신 시각 역전, 통신 복구 후 새로운 req_id, tick 오버플로, alive counter 정지, WIN_STS 바이트 구성)
- 보드 시험: `bad=0 stale=0`, 목표 위치 정착 오차 1~4‰, 통신 두절 판정 시간 150~153 ms

**아직 확인하지 않은 것**
- 8비트 req_id 충돌(1/256)이 실제로 발생하는 경우
- CAN 케이블 물리적 분리 시 동작(H4)

## D-110 fault.c 미판정 상태, test_fault.c test_monitor

**기준 자료**
- ISO 14229-1의 DTC 상태 비트(testNotCompleted 비트의 의미)
- Day 5 `fault.c`, `dtc.c`(디바운스, jump up)

**바꾼 점과 이유**
- `fault_info_t`에 `mon`(−1/0/1)을 추가하였다. 기본값을 0으로 설정하여 기존 두 DTC의 동작을 유지한다.
- 미판정 상태에서는 `dtc_report()`를 호출하지 않아 시험 미완료 비트가 유지되도록 하였다.

**직접 확인한 것**
- `test_fault` 24개 검증 항목. 최초 작성한 "통과 판정 5회 후 해제" 검증 항목이 실패하여 실제 판정 규칙(10회)을 확인하였다.
- 보드 시험: 부팅 후 하트비트 78개에서 `0x50` 유지 확인, FDC 기록을 통해 등록 시간 40 ms 및 해제 시간 90 ms 확인

**아직 확인하지 않은 것**
- Pi 없이 수행한 회귀 시험(`dtc_after_reset`)의 결과

## D-107·111 can_drv.c 필터 뱅크 2, tasks.c 수신·송신·판정 연결

**기준 자료**
- RM0090의 bxCAN 필터 뱅크(32비트 ID 리스트 모드), Day 1 `filter_list_std()`
- Day 9 `mot_post()` 요청 전달 경로, Day 8 dtcMutex 구조

**바꾼 점과 이유**
- `0x2A0`을 FIFO0에 할당하였다(FIFO 분리 이전의 기준값 확보).
- 창문 제어 명령을 `mot_post()`를 통해 전달하여 PWM 단일 작성자 원칙을 유지하였다.
- WIN_STS 송신은 diagTask에서만 수행하도록 하였다.
- 하트비트에 `wc` 항목(수신·통신 두절·ESR 오류 카운터)을 추가하였다. 하트비트 출력이 5줄로 증가하였으나, `ref=20-20`이 유지되었으며 WWDG 리셋은 발생하지 않았다.

**직접 확인한 것**
- Flash +1,488 B, RAM +52 B(data 증가량 36 B는 `s_wc`에 해당하며, `nm`을 통해 확인)
- 실험 ①~③

**아직 확인하지 않은 것**
- 진단 트래픽 집중 상황에서의 창문 제어 명령 처리 지연(실험 ④, Day 19)

## D-117 motor.c/h 브레이크, test_motor.c test_brake

**기준 자료**
- SA8870C 데이터시트의 입력 진리표(IN1 = IN2 = 1 → 브레이크), TI SLVA321(감쇠 방식)

**바꾼 점과 이유**
- `motor_brake_ccr()`(두 CCR = ARR + 1, 항상 High)와 `motor_brake()`를 추가하였다. `motor_set()` 호출 시 브레이크 상태를 해제한다.
- 브레이크는 통신 두절에 따른 정지 시에만 적용하며, 리셋 직후의 상태(두 입력 Low)는 기존 방식으로 유지하였다.

**직접 확인한 것**
- `test_motor` 13개 검증 항목
- 보드 시험: 추가 이동량 2,796~2,821 → 307~336카운트로 감소, 하트비트 `brk=1` 유지 및 새로운 명령 수신 시 해제 확인, 수동 회전 시 회전 저항 증가 확인

**아직 확인하지 않은 것**
- 브레이크 전류, 모터 드라이버 온도 및 ITRIP 보호 적용 여부
- 실제 창문 부하 조건에서의 이동량

## D-113·115·116 tools/bcm_sim.py, tools/uds_req.py

**기준 자료**
- Linux SocketCAN raw 소켓, Python `socket`의 AF_CAN
- `tester/uds_tester.py`의 커널 ISO-TP 소켓 설정(패딩 0xCC)

**같은 점**
- `uds_req.py`의 소켓 옵션 및 주소 설정 순서는 `uds_tester.py`와 동일하다.

**바꾼 점과 이유**
- bcm_sim: 표준 라이브러리만 사용, epoch 시각 기준 기록(candump와 동일한 시간 기준), `x` 명령을 통한 예약 송신 중단, mode 이름 표시
- uds_req: 단일 요청을 송신하고, `59 02` 응답을 DTC 이름(U0140-87 형식)과 상태 비트로 해석하여 출력

**직접 확인한 것**
- 문법 검사 및 DTC 이름 변환 검증(`0xC14087` → U0140-87, `0xF00047` → U3000-47, `0x96011C` → B1601-1C)
- Pi 실행 결과: 실험 ①~③ 로그

**아직 확인하지 않은 것**
- 다중 프레임으로 구성된 `59 02` 응답의 해석(DTC 2개 이상)

## D-119~124 security.c/h, test_security.c (0x27 SecurityAccess)

**기준 자료**
- ISO 14229-1 SecurityAccess 요약(Wikipedia, CSS Electronics): `requestSeed`(홀수 서브기능), `sendKey`(짝수 서브기능), 보안 해제 상태의 Seed 0, NRC `0x24`/`0x35`/`0x36`/`0x37`
- 공개 취약점 사례: CVE-2025-61081(시도 횟수 제한 및 지연 부재), Black Hat Asia 2026 발표(구현 결함 및 예측 가능한 Seed 관련 취약점)
- Day 2 `isotp.c`, Day 10 `wincom.c`의 시각 비교 방식(`(int32_t)(now − deadline)`)

**같은 점**
- 시각과 난수 생성 함수를 인자 및 함수 포인터로 전달하는 HAL 비의존 구조는 `isotp.c`, `wincom.c`와 동일하다.

**바꾼 점과 이유**
- 잘못된 Key 수신 후 Seed 무효화, 요청 순서 오류의 시도 횟수 제외, 지연 중 Key 검증 생략, 부팅 지연을 추가했다. 이는 학습 목적의 설계 선택이며, 표준에서 필수로 요구하는 동작인지는 원문을 통해 확인하지 않았다.
- Key 알고리즘은 외부 구현을 참고하지 않고 직접 정의한 학습용 방식으로 구현했다.

**직접 확인한 것**
- `test_security` 39 checks (9,999/10,000 ms 경계값, Tick 오버플로, 난수 0 처리)
- `test_key_vector`의 기대값은 Python을 이용해 독립적으로 계산했다.

**아직 확인하지 않은 것**
- ~~보드 RNG로 생성한 Seed의 중복 여부 및 분포(H5)~~ → Day 12 확인: 100개 모두 고유(2회). 대규모 통계 시험은 미실시
- ISO 14229-1 원문에 따른 세부 동작(지연 종료 후 시도 횟수 처리, 동일 Seed 재사용 규칙)

## D-118·125 uds.c 0x27·0x31 연결, test_uds.c 시험 추가

**기준 자료**
- AUTOSAR SWS Dcm R20-11 7.5.4절(보안 검사 `SWS_Dcm_00217`의 판정 순서상 위치), `diag-spec` 5절
- Day 3 서비스 표 구조, Day 9 `s_cnt_reset_req`(정지 상태에서 0점 이동)

**바꾼 점과 이유**
- 서비스 표에 보안 레벨 항목을 추가하여 NRC 판정 3단계를 구현했다. 기존 서비스는 모두 보안 레벨 0으로 설정하여 기존 판정 결과를 유지했다.
- 원점 설정 기능을 콜백으로 분리하여 `uds.c`가 HAL에 의존하지 않도록 했다. 실제 원점 이동은 `motorTask`에서 수행한다.
- Day 10에서 확인한 관성 회전 문제를 반영하여 정지 판정 조건에 엔코더 변화량을 추가했다.

**직접 확인한 것**
- `test_uds` 101 → 128 checks, 기존 시험 회귀 없음
- 펌웨어 빌드 경고 없음, Flash 사용량 1,220 B 증가

**아직 확인하지 않은 것**
- ~~보드에서의 NRC 응답 및 실제 원점 설정 동작~~ → Day 12 확인: `7F 31 7F`, `7F 31 33`, 정지 시 `71`, 이동 중 `0x22` 확인. 원점 설정 후 카운트가 0이 되는지는 미확인
- 저속 회전 중 정지 판정의 정확성
- 기능 주소로 수신한 `0x27` 요청 처리

## D-127~130 Freeze Frame (`dtc.c` 스냅샷, `uds.c` `19 04`, `tasks.c` `dtc_snap_fill`)

**기준 자료**
- ISO 14229-1 `0x19` 서브 기능 `0x04`(`reportDTCSnapshotRecordByDTCNumber`) 요약(CSS Electronics, Wikipedia): 요청 `<DTC 3B> <기록 번호>`, 응답 `<DTC> <상태> <기록 번호> <식별자 수> <DID> <데이터>`
- Day 5 `dtc.c`의 디바운스 및 상태 비트 갱신(`on_failed()`), Day 10 하트비트 데이터(`pos`, `duty`, `brk`, `lost`)

**같은 점**
- HAL 비의존 구조와 콜백 주입 방식은 Day 11 `security.c`, Day 10 `wincom.c`와 동일하다.

**바꾼 점과 이유**
- 기록 번호 `0x01`·`0x02`의 의미(최초·최근)와 DID `0x0120`의 데이터 구성은 프로젝트 요구사항에 따라 정의했다. 해당 구성은 OEM별로 다를 수 있다.
- 기록이 없는 경우 DTC와 상태만 반환하는 동작은 요약 자료를 참고했으며, ISO 원문과의 대조는 수행하지 않았다.

**직접 확인한 것**
- `test_dtc` 70, `test_uds` 139, `test_fault` 24 checks 통과
- 응답 길이 36 B 및 BSS 증가량 96 B 확인 (설계 계산값과 일치)
- `uds_req.py`의 응답 해석 기능을 모의 응답으로 검증

**아직 확인하지 않은 것**
- ~~보드에서 실제 저장되는 데이터(이동 중 통신 두절 시 위치·속도·상태 플래그)~~ → Day 12 확인: 위치 712‰, 듀티 0, 5 ms 변화량 16카운트, 상태 플래그 `0x0C`. 두절 판정 후 45 ms 시점에 저장
- B1601·B1602의 실제 고장 조건에서 저장되는 스냅샷

## D-131~134 rng_hw.c, security.c 난수 실패 처리, tasks.c 원점 설정 순서

**기준 자료**
- RM0090 24장 RNG: 24.3.1 연속 비교 시험(직전 값과 같으면 실패), 24.3.2 오류 관리(Seed 오류 시 DR 값 사용 금지, SEIS 삭제 후 RNGEN 재설정)
- STM32F407xx CMSIS 헤더(`RNG_SR_DRDY`·`CECS`·`SECS`·`CEIS`·`SEIS`, `RCC_AHB2ENR_RNGEN`, `RCC_PLLCFGR_PLLQ`)
- 이슈 #12(부트로더 작업에서 전달): PLLQ, 난수 실패 처리, 경쟁 상태 의심. 부트로더의 `hw_rng.c`는 참고 대상으로 전달받았으나, 직접 읽지 않고 RM0090을 기준으로 작성함

**같은 점**
- 레지스터를 직접 사용하는 방식은 부트로더 작업과 같다.
- 난수 함수를 `sec_rng_fn`으로 주입하는 구조(D-121)는 그대로 유지했다.

**바꾼 점과 이유**
- HAL RNG 함수 대신 직접 구현하여 연속 비교 시험과 원인별 통계(정상, Seed 오류, 클럭 오류, 반복, 시간 초과)를 추가했다. 상태 출력에 실행 중 PLLQ 레지스터 값을 함께 표시하여 설정 파일이 아닌 실제 레지스터 값을 확인할 수 있게 했다.
- 경쟁 상태에는 처리 순서 변경과 임계 구역을 함께 적용했다. 처리 순서만 변경하면 조건 확인과 요청 사이에 실행이 전환되는 경로가 남는다.

**직접 확인한 것**
- 단위시험 8개 통과(`test_security` 43 checks). PC에서 수정 전 시험 배열로 기존 시험 2개가 실패하는 것을 확인한 뒤 수정
- 보드: PLLQ 7, Seed 100개 고유(2회), Seed 오류 3회와 `0x22` 거절 3회 일치, 이동 중 원점 설정 30/30 거절

**아직 확인하지 않은 것**
- 유휴 상태에서 SEIS가 반복 발생하는 원인 (#R)
- 활성화 직후 첫 값 폐기가 STM32F407에서 필요한지 여부(RM0090 원문 재확인)
- 경쟁 상태의 보드 재현

## D-137~139 tools/degrade_run.py (열화 모사)

**기준 자료**
- Day 10 WIN_CMD 메시지 형식(`diag-spec.md`의 협조 제어 메시지), D-104의 통신 두절 판정 기준(150 ms)
- python-can의 `Bus.send()`, `Bus.recv()` API 문서

**같은 점**
- WIN_CMD의 바이트 구성, 50 ms 송신 주기, `req_id` 및 alive counter 처리 규칙은 `bcm_sim.py`와 동일하다.

**바꾼 점과 이유**
- 시간에 따라 프레임 누락 확률을 선형적으로 증가시키고, 회차별로 고정된 난수 시드를 사용하여 프레임 송신을 생략한다. 동일한 통신 열화 조건을 재현하기 위해서다.
- 프레임 송신을 생략하더라도 alive counter는 증가시킨다. 실제 통신 누락 상황에서도 송신 측의 카운터는 지속적으로 증가하기 때문이다.
- 정답 라벨(`_runs.csv`)과 원시 데이터(`_frames.csv`, `_sts.csv`)를 분리하여 저장함으로써 PC 환경에서 경고 규칙을 재평가할 수 있도록 하였다.

**직접 확인한 것**
- `--dry`(가상 링크) 실행, 실제 보드 사전 점검 2회, 본 실험 16회 수행(송신 오류 0회)

**아직 확인하지 않은 것**
- 높은 버스 부하에서 발생하는 송신 주기 변동이 정답 라벨에 미치는 영향

## D-140~145 pinch.c/h, test_pinch.c, tasks.c 끼임 연결

**기준 자료**
- FMVSS 571.118 S5(동력 창문의 자동 역회전 요구사항)의 기본 개념. 압축력 기준과 시험 방법은 적용하지 않음
- 기존 `win.c`의 종료 지점 감속 관련 상수(`WIN_END_ZONE_CNT`, `WIN_END_CAP_PM`, `WIN_DB_PM`)와 `tasks.c`의 `s_mot_dcnt`(D-125)

**같은 점**
- `pinch.c`는 `win.c` 및 `wincom.c`와 동일하게 HAL·RTOS에 대한 의존성 없이 구현하여 PC 환경에서 단위시험을 수행할 수 있다.
- 재구동 조건은 D-105에서 정의한 새로운 `req_id` 수신 규칙을 그대로 적용한다.

**바꾼 점과 이유**
- 모터 전류 대신 5 ms 동안의 엔코더 변화량을 기반으로 끼임을 판정한다. 현재 보드에는 모터 전류를 측정하는 회로가 없기 때문이다.
- 끼임을 감지한 제어 주기 내에서 `win_step()`을 다시 호출하여 역회전 출력을 생성한다. 다음 제어 주기까지 대기하면 그만큼 추가적인 닫힘 동작이 발생할 수 있기 때문이다.
- `tasks.c`의 끼임 관련 상태 변수는 motorTask 상태 변수 선언부에 배치하였다. `wc_send_sts()`와 heartbeat에서 해당 변수를 참조하므로, 참조 지점보다 앞에 선언하기 위해서다.

**직접 확인한 것**
- `test_pinch` 22 checks: 정상 속도, 연속 4주기 판정, 구동 초기 제외 조건, 3주기 동안의 일시적 감속, 임계값 경계 조건, 열림 방향 및 낮은 출력 제외 조건, 닫힘 종료 구간 제외 조건, 역회전 목표 위치 하한
- 실제 보드: 천을 이용한 끼임 모사 시험 6/6회 감지 성공, 상세 기록을 확보한 회차에서 감지한 제어 주기 내 역회전 시작 확인, 정상 닫힘 시험 1/21회 오감지 발생

**아직 확인하지 않은 것**
- 오감지 1회의 발생 원인
- 점진적으로 부하가 증가하는 끼임 상황(정상 속도의 10~20%)에서의 감지 성능
- 배터리 저전압 상태에서의 정상 회전 속도 및 끼임 판정 여유
- BCM(`bcm_sim.py`) 경로에서 PINCH 플래그 전달 및 동일한 `req_id`의 명령 무시 동작(실제 보드 미시험)

## D-146·147 uds.c `19 14`, test_uds.c `test_rdtc_fdc`

**기준 자료**
- ISO 14229-1:2013 ReadDTCInformation의 reportDTCFaultDetectionCounter(0x14) 정의(공개 견본 범위: prefailed 0x01~0x7E, 0x7F = failed)
- 기존 `dtc_fdc()`의 FDC 환산 방식(±5 → +127/−128, Day 7)

**같은 점**
- 서브 기능 테이블 구성과 요청 길이 검사 방식은 `0x04` Freeze Frame(Day 11)과 동일하다. 각 서브 기능의 처리 함수에서 요청 길이를 검사한다.

**바꾼 점과 이유**
- confirmed 상태에서도 FDC가 지정된 범위에 있으면 보고 대상에 포함한다. 표준에서는 고장 확정 여부와 관계없이 현재 prefailed 상태인 DTC를 보고하도록 정의하기 때문이다.

**직접 확인한 것**
- 단위시험: 빈 목록, FDC 0x32·0x19 보고, 0x7F 제외, confirmed 상태에서 0x65 보고, 음수 및 −128 제외, DTC 삭제 후 0, 요청 길이 오류, 긍정 응답 억제

**아직 확인하지 않은 것**
- 실제 보드에서의 `19 14` 응답
- ISO 14229-1 전문에 명시된 응답 길이 초과 시 처리 방식과 DTCFaultDetectionCounter 초기화 조건에 관한 세부 규정

## D-148~151 failsafe.c/h, test_failsafe.c

**기준 자료**
- ISO 26262의 안전 상태(Safe State) 및 기능 저하(Degradation) 개념(일반적인 개념만 참고, 규격 절차 미적용)
- 기존 D-105(새로운 `req_id` 수신 전까지 재구동 금지), REQ-SAFE-001·002

**같은 점**
- HAL·RTOS에 의존하지 않고 현재 시각을 인자로 전달받는 구조는 `wincom.c`와 동일하다. 경과 시간은 부호 없는 정수의 뺄셈 연산으로 계산하여 틱 카운터 오버플로에 대응한다.

**바꾼 점과 이유**
- 전이표 대신 4개의 래치(경고, 통신 두절, 고장, 기능 저하)와 우선순위 기반 상태 선택 방식을 적용한다. 복수의 고장이 동시에 발생하더라도 가장 제한적인 상태를 선택할 수 있기 때문이다.

**직접 확인한 것**
- 단위시험 35 checks: 초기 상태, 경고 유지 시간의 경계 조건, 통신 두절 이후 새 명령 수신에 따른 복귀 조건, 끼임 감지 시간 창의 경계 조건, 새로운 운전 사이클에 따른 상태 해제, 상태 우선순위, 원인이 해소되지 않은 상태에서의 새 명령 처리, 틱 카운터 오버플로

**아직 확인하지 않은 것**
- MotorTask 연동 및 실제 보드에서의 동작
- 실제 차량에 적용되는 기능 저하 단계와 상태 복귀 조건