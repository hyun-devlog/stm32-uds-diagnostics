# 2주차 계획: 제어 애플리케이션 · 기능 안전 · 진단 연동

- 기간: 2026-12-26(토) ~ 2027-01-01(금), 총 22시간 (주말 6h, 평일 2h, 1/1 공휴일 2h)
- 주제: 1주차에 구현한 UDS 진단 ECU를 **파워 윈도우 ECU(Body & Comfort 액추에이터)** 로 확장하고, RTOS 기반 실행 환경, Safety Mechanism 및 Fail-safe 기능을 구현한다. 또한 Raspberry Pi를 **SOVD 스타일 진단 게이트웨이**로 구성한다.
- 목적: 진단 기능과 제어 애플리케이션, 안전 메커니즘 및 외부 시스템 간의 연계 구조를 이해하고 검증한다.
  - 제어 애플리케이션 연계: 실제 차량 제어 기능을 대상으로 진단 기능을 구현하고, Vehicle HAL 계층을 통해 하드웨어 의존성을 분리한다.
  - 시스템 안전성 확보: RTOS, Watchdog 기반 생존 감시 및 Fail-safe를 구현하여 고장 검출부터 안전 상태 전이까지의 동작을 검증한다.
  - 외부 시스템 연동: ECU 간 협조 제어 및 REST 기반 원격 진단을 구현하여 이종 네트워크 간 연동 구조를 확인한다.
- 후속 일정: 3주차 부트로더 및 원격 업데이트 구현은 `plan-week3.md` 참고

## 1. 세부 일정

| Day | 날짜 | 목표 | 핵심 개념 | 실험 및 검증 | 산출물 |
|---|---|---|---|---|---|
| 8 | 12/26 토 (6h) | FreeRTOS 기반 실행 환경 전환 및 Safety Mechanism 구현 | 태스크 분리, ISR→큐, 뮤텍스, HAL 타임베이스 분리, 스택 크기, FromISR API를 호출하는 인터럽트의 우선순위 제한(`configMAX_SYSCALL_INTERRUPT_PRIORITY`), Window Watchdog 및 태스크 생존 감시(Alive Supervision), 시작 시 자가 점검(Flash CRC, RAM 패턴), 스택 오버플로 검출 | RTOS 전환 전후 UDS 응답 지연 비교 / RTOS 전환 전후 Flash/RAM 사용량 비교 / UDS DID를 통한 스택 여유량 조회 / 특정 태스크의 실행 중단을 유도하여 Watchdog 리셋 발생 여부 및 리셋 원인의 DTC 기록 확인 | RTOS 기반 펌웨어, 태스크 구성도, Safety Mechanism 정의표(대응 고장 유형 및 ISO 26262 용어 기반 정리), `decisions.md`에 RTOS 전환 근거 기록, `day-8.md` |
| 9 | 12/27 일 (6h) | 파워 윈도우 액추에이터 구현: 엔코더 기반 모터 제어 및 Vehicle HAL | 파워 윈도우 기능 요구사항 도출, 타이머 엔코더 모드, PWM, 고정 주기 제어 루프, PID, Anti-windup, 위치 제어(창문 개방률 %), 끝 위치 정지, 경량 Vehicle HAL 계층(`vhal_get/vhal_set` 속성 인터페이스) | 스텝 응답 분석(pandas 기반 상승 시간·오버슈트·정착 시간 계산 및 P·I 설정값별 응답 그래프 비교) / 목표 위치 추종 성능 검증 / 부하 변화에 따른 제어 응답 확인 | `motor.c`, `pid.c`, `vhal.c/h`, `analysis/step_response.py`, 실험 결과 그래프, `day-9.md` |
| 10 | 12/28 월 (2h) | ECU 간 협조 제어, 통신 두절 DTC 및 수신 우선순위 분리 구현 | Raspberry Pi 기반 BCM/게이트웨이 역할 모사 및 파워 윈도우 제어 명령 송신, 상태 메시지 주기 송신, 통신 두절 시 정지, U코드 DTC(네트워크 고장), 파워 윈도우 제어 명령 FIFO1(높은 우선순위) / 진단 메시지 FIFO0(낮은 우선순위) | 파워 윈도우 개폐 명령 검증 / CAN 연결 해제부터 정지까지의 소요 시간 측정 / 통신 두절 발생 시 U코드 DTC 기록 및 `19 02`를 통한 조회 / 진단 요청 고부하 환경에서 파워 윈도우 제어 명령 처리 지연 측정(FIFO 분리 전후 비교, pandas 기반 분석) | FIFO 분리 전후 처리 지연 박스플롯, CAN 메시지 정의표(협조 제어 인터페이스), 진단 사양서에 U코드 DTC 추가, `day-10.md` |
| 11 | 12/29 화 (2h) | 진단 기능 보강: `0x27` SecurityAccess 및 Freeze Frame 구현 | Seed-Key, 보안 레벨별 서비스 접근 제한, 접근 시도 횟수 제한 및 지연 타이머(NRC `0x35`/`0x36`/`0x37`), DTC 스냅샷(`19 04`) 및 스냅샷 DID | 잠금 상태에서 보호 서비스 요청 → NRC `0x33` / 유효하지 않은 키 반복 전송 → NRC `0x36` → 지연 시간 내 요청 시 NRC `0x37` / 고장 발생 시점의 파워 윈도우 위치·속도·전압·카운터 정보를 스냅샷으로 저장하고 `19 04`를 통해 조회 | `security.c/h`, 스냅샷 기능, `diag-spec.md`에 보안 레벨 및 스냅샷 정의표 추가, `decisions.md`에 학습용 Seed-Key 알고리즘의 한계 기록, `day-11.md` |
| 12 | 12/30 수 (2h) | SOVD 스타일 진단 게이트웨이 구현 및 서비스화 | REST(HTTP/JSON) ↔ UDS(CAN) 변환, 이종 네트워크 간 진단 연동, SOVD 기반 진단 인터페이스와 기존 UDS 진단 기능 간의 연계 구조, systemd 서비스(`can0` 준비 후 시작, 비정상 종료 시 재시작, journal 로그) | `GET /ecu/faults` → `19 02` → JSON 응답 / `GET /ecu/data/{did}` → `22` / `DELETE /ecu/faults` → `14` / 게이트웨이 경유 여부에 따른 진단 응답 시간 비교(pandas 기반 분석) / 부팅 후 첫 진단 요청 처리까지 소요 시간 측정 / 게이트웨이 프로세스 강제 종료 후 서비스 복구 시간 측정 | `tester/gateway.py`, `pi/gateway.service`, REST ↔ UDS 매핑 정의표, ISO 17978 준수 구현이 아닌 개념적 구현임을 명시, `decisions.md`에 자동 시작 대상 범위(게이트웨이·로거만 자동 시작, Tester는 수동 실행) 기록, `day-12.md` |
| 13 | 12/31 목 (2h) | 고장 대응 상태 머신(Fail-safe), 끼임 방지 및 조기 경고 구현 | Normal / Warning / Degraded(기능 제한, Limp-home과 유사한 개념) / Fault / 안전 정지, 끼임 감지(속도 급감·정지) 및 역회전(데모 수준의 구현, 안전 인증 범위 제외), `19 14`(reportDTCFaultDetectionCounter) | 시험용 물체를 이용한 끼임 조건 모사 및 역회전 동작 확인 / 통신 불안정 발생 → Degraded 상태 전이 → 이상 상태 악화 시 Fault 전이 → DTC 및 스냅샷 기록 → 복구 / 게이트웨이에서 `19 14`를 주기적으로 요청하여 CSV 데이터 수집 및 경고 임계값별 리드 타임과 오경고율 간의 관계 시각화 | 상태 전이도, `fmea.md`에 단일 FTA 분석 1건 추가(최상위 사건: 제어 명령이 없는 상태에서 파워 윈도우 구동 지속), `day-13.md` |
| 14 | 1/1 금 (2h, 공휴일) | 중간 통합 검증 및 결과 정리 (최종 정리는 3주차 Day 21에 수행) | — | 1·2주차 전체 시험 시나리오 실행 | README 중간본, `docs/next-gen-diag.md`(DoIP·ODX·SOVD·CAN FD·OTA와 본 프로젝트 구현 간의 차이 정리, 개념 검토에 한정), 기술 블로그 2편("파워 윈도우 ECU의 진단 및 Fail-safe 기능 구현"), `day-14.md` |

## 2. 일정 지연 시 범위 조정

- 2주차 전체 작업량은 약 25시간으로 예상되며(추정), 계획된 개발 시간을 초과하는 항목은 **3주차 Day 19(예비 일정)** 로 이관한다.
- 일정 이관 우선순위: IMU 센서 고장 진단 → DTC 단위시험 → Day 13 조기 경고 분석 그래프
- **필수 유지 항목:** Safety Mechanism(Day 8 Watchdog 기반 생존 감시), ECU 간 협조 제어 및 통신 두절 DTC(Day 10), 진단 게이트웨이(Day 12, 3주차 원격 업데이트의 기반 기능)
- Day 14의 CAN 버스 복구 감시 서비스는 통합 검증이 늦어지면 3주차로 미룬다. Bus-Off 재현 방법(비트레이트 불일치)이 예상대로 동작하지 않으면 재현 실험 결과만 기록하고 서비스 구현은 보류한다.
- Day 12의 게이트웨이 서비스화는 게이트웨이 기능 검증을 먼저 끝낸 뒤 진행한다. 시간이 부족하면 수동 실행으로 대체하고 측정 항목만 다음 날로 넘긴다.

## 3. 하드웨어 구성 및 검증 시 유의 사항

- CAN1에서 PA11/PA12(서보 헤더 S3/S4 신호 핀)를 사용하고 있으므로, 모터 및 서보 핀 할당 시 회로도를 기반으로 핀 충돌 여부를 확인한다.
- RRC Lite의 모터·엔코더·IMU 핀 배치는 Hiwonder ROS Robot Control Board 위키를 참고하되, 동일한 핀 구성을 사용하는지는 회로도를 통해 확인한다 (추정).
- 끼임 방지 기능은 **데모 수준의 구현**으로 한정한다. 실제 차량의 파워 윈도우 끼임 방지 기능에 적용되는 법규 및 안전 요구사항을 충족하거나, 양산 기능과 동등한 안전성을 확보했음을 의미하지 않는다.
- Bus-Off 재현은 비트레이트 불일치로만 수행한다. CANH·CANL 단락은 트랜시버 손상 위험이 있어 사용하지 않는다. ACK 누락(STM32 분리)은 Error Passive에서 멈출 것으로 추정되므로 Bus-Off 재현 방법으로 쓰지 않는다.
- 자동 시작 서비스는 버스에 요청을 먼저 보내지 않는 프로그램(게이트웨이, 로거, 복구 감시)으로 한정한다. 측정 실험 중에는 게이트웨이 서비스를 멈춰 측정 트래픽이 섞이지 않게 한다.

## 4. 사전 준비 항목 (12/26 이전)

- [ ] 엔코더 DC 기어 모터 1개 (RRC Lite 포트 및 전압 호환 여부 확인)
- [ ] 모터 전원 (보드의 허용 입력 전압 범위 확인)
- [ ] 멀티미터 (적극 권장)
- [ ] 로직 분석기 (선택)

## 5. 대체 수행 방안

- 모터 확보가 어려운 경우: Day 9에 펌웨어 내부의 가상 모터 모델(1차 지연계)을 활용하여 제어 및 끼임 방지 로직 검증을 수행한다.
- 1주차 일정이 지연된 경우: Day 8의 초기 1~2시간을 1주차 미완료 항목의 구현 및 검증에 할당한다.

## 6. 구현 범위 제외 항목 (2026-12-19)

- **CANopen (기존 Day 12):** 차량 진단 및 원격 업데이트 간의 연계 구조라는 프로젝트의 핵심 주제를 고려하여 구현 범위에서 제외한다. 해당 개발 시간은 SDV 진단 구조를 확인하기 위한 REST 기반 진단 게이트웨이 구현에 할당한다.
- **Virtual ECU (SIL):** 가상 ECU 구현 대신 PC 환경에서 독립적으로 빌드할 수 있는 로직 단위시험을 수행한다 (`plan-week1.md` Day 2, 3주차 Day 19).

## 7. 참고 자료

- Hiwonder RRC Lite — https://www.hiwonder.com/products/rrc-lite
- Hiwonder ROS Robot Control Board Wiki (모터·엔코더·PID·IMU 소스 분석) — https://wiki.hiwonder.com/projects/ROS-Robot-Control-Board/en/latest/
- ASAM SOVD — https://asam.net/standards/detail/sovd/
- AUTOSAR, Explanation of SOVD (R24-11) — https://www.autosar.org/fileadmin/standards/R24-11/AP/AUTOSAR_AP_EXP_SOVD.pdf
- Eclipse OpenSOVD (SOVD-to-UDS 어댑터 개념) — https://projects.eclipse.org/node/33214