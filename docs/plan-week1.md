# 1주차 계획: CAN · ISO-TP · UDS · DTC

- 기간: 2026-12-19(토) ~ 2026-12-25(금), 총 22시간 (주말 6h, 평일 2h)
- 목표: STM32F407(RRC Lite) 기반 UDS 진단 ECU 및 Raspberry Pi 5 기반 진단기(Tester) 구현
- 프로젝트 목적: SDV 제어기의 핵심 기능인 진단·안전·업데이트 기능을 임베디드 환경에서 직접 구현하고, 각 설계 결정이 시스템 동작에 미치는 영향을 정량적으로 평가한다 (세부 설계 근거는 `design-intent.md` 참고)
- 전체 일정: 1주차(본 문서: 진단 통신 기반 구현) → 2주차 `plan-week2.md`(제어 애플리케이션·기능 안전·진단 게이트웨이) → 3주차 `plan-week3.md`(부트로더·원격 업데이트, 최종 완료 1/8)
- CAN 통신 설정: 물리 요청 `0x7E0` / 응답 `0x7E8`, 기능 요청 `0x7DF`, 통신 속도 500 kbps

## 1. 세부 일정

| Day | 날짜 | 목표 | 핵심 개념 | 실험 및 검증 | 산출물 |
|---|---|---|---|---|---|
| 1 | 12/19 토 (6h) | 저장소 구조 구성 및 CAN 수신 구현 | 필터 뱅크, FIFO0/FIFO1 수신 인터럽트 및 NVIC 우선순위, Filter Match Index(FMI), ISR 설계, 링 버퍼, 오류 카운터, 중재 | CAN ID 필터 동작 검증 / `0x7E0` → FIFO0, `0x7DF` → FIFO1 분리 수신 및 FMI 확인 / `cangen` 기반 고부하 시험을 통한 링 버퍼 적용 전후 비교 / Pi `can-isotp` 모듈 확인 / Pi Python 가상환경(venv) 구성(python-can, pandas, matplotlib) 및 `candump -L` 로그 파서 초기 구현 | `can_drv`, `ringbuf`, `analysis/parse_log.py`, 링 버퍼 적용 여부에 따른 메시지 손실률 막대그래프, Flash/RAM 사용량 기준선(`arm-none-eabi-size`), `design-intent.md` 검토 및 수정 착수, `decisions.md` 초기 작성, `day-1.md` |
| 2 | 12/20 일 (6h) | ISO-TP 송수신 기능 구현 | SF/FF/CF/FC, SN, BS/STmin, N_Bs/N_Cr, 패딩 | 멀티 프레임 에코 시험 / BS·STmin 설정값별 전송 간격 측정(pandas 기반 SF/FF/CF/FC 분류, CF 전송 간격 계산 및 STmin 준수 여부 자동 판정) / SN 오류 주입 / ISO-TP 로직 단위시험: PC(Mac) 환경에서 `isotp.c`를 독립적으로 빌드하여 SF/FF/CF 조립 및 SN 오류 처리 검증 (`design-intent.md` D5) | `isotp.c/h`, `tests/test_isotp.c`, 실험 로그, STmin 설정값별 실제 전송 간격 히스토그램, `day-2.md` |
| 3 | 12/21 월 (2h) | UDS 디스패처, `0x10`/`0x3E`/S3 및 NRC 판정 순서 구현 | 긍정·부정 응답, 진단 세션, S3 타이머, suppressPosRspMsg | S3 타임아웃 동작 검증 / NRC `0x13`·`0x11` 반환 확인 / 복수의 오류 조건을 포함한 요청을 통한 NRC 판정 순서 검증 | `uds.c/h`, `diag-spec.md` 초안(요구사항별 `REQ-DIAG-xxx` ID 부여), Tester 구현 언어 선정 |
| 4 | 12/22 화 (2h) | `0x22` RDBI 및 자동 검증 Tester 초기 구현 | DID 테이블, NRC `0x31`, 멀티 프레임 응답 | VIN 응답의 FF+CF 전송 확인 / PASS/FAIL 자동 판정 1건 검증 / 동일 시나리오의 수동 검증 소요 시간 측정(수동 검증 기준선) | DID 모듈, Tester v0.1, DID 정의표 |
| 5 | 12/23 수 (2h) | DTC 관리, 디바운스, `0x19`(01/02) 및 `0x14` 구현 | 3바이트 DTC, 상태 바이트, Fault Detection Counter, 운전 사이클(DTC의 RAM 저장 특성을 고려하여 리셋 대신 USART 사이클 명령으로 운전 사이클 모사, `design-intent.md` D6) | 순간 고장 및 지속 고장 비교(디바운스 적용 전후 오검출 횟수 측정) / DTC 삭제 후 고장 재발 검증 / Fault Detection Counter 추이 로그 기록(Day 13 조기 경고 분석용) | `dtc.c/h`, DTC 정의표, `fmea.md`(주입 고장별 FMEA 분석표) |
| 6 | 12/24 목 (2h) | `0x11`, 기능 주소 `0x7DF` 처리 및 Tester 시험 시나리오 구성 + (Day 5 이월) 운전 사이클 시작 시 디바운스 카운터 초기화(SWS_Dem_00344) 적용 및 관련 시험 수정·추가 (+15분) | 응답 후 ECU 리셋, 기능 주소 요청에 대한 응답 억제, systemd 서비스(oneshot)를 이용한 부팅 시 CAN 인터페이스 자동 설정 | `0x7DF` + `3E 80` 요청에 대한 무응답 확인 / 리셋 이후 ECU 상태 검증 / Pi 재부팅 후 `can0` 자동 설정 확인(`ip -details link show can0`로 비트레이트 500 kbit/s 및 상태 확인, +15분) | 전체 Tester 시험 시나리오, `pi/can0-setup.service`, `day-6.md` |
| 7 | 12/25 금 (2h) | 통합 검증 및 1주차 결과 정리 | 시험 결과 보고서, 측정 기반 결과 분석 | 전체 시험 시나리오 자동 실행 및 결과 보고서 생성(pandas 기반 PASS/FAIL 및 응답 시간 통계 집계, Markdown 표 출력) | 시험 결과표, 서비스별 응답 시간 박스플롯, `diag-spec.md` 1주차 작성 범위 완료(요구사항 ID → 시험 시나리오 추적표 초안), 수동·자동 검증 소요 시간 비교, `design-intent.md` 설계 결정 상태 및 5절 1주차 측정 결과 갱신, README 초안(설계 근거: 목적, 시스템 구조도, 핵심 설계 결정 3~4개), 기술 블로그 게시글(AI 활용 범위와 직접 검증 범위 구분) |

> `0x27` SecurityAccess는 2주차 Day 11에 Freeze Frame과 함께 구현한다.

## 2. 로그 및 데이터 분석 (Python)

- 로그는 `candump -L` 형식으로 `docs/logs/`에 저장하고, `analysis/` 내 Python 스크립트를 통해 분석한다.
- 분석 도구: python-can(로그 파싱), pandas(데이터 처리 및 통계 분석), matplotlib(데이터 시각화, PNG 형식으로 `docs/img/`에 저장)
- Raspberry Pi(trixie) 환경에서는 시스템 Python에 대한 직접적인 pip 패키지 설치가 제한되므로 가상환경(venv)을 사용한다. 동일한 분석 스크립트는 Mac 환경에서도 실행할 수 있다.
- Day 3~6: 요청(`0x7E0`)과 응답(`0x7E8`) 간 매칭을 통한 응답 시간 계산, SID·NRC별 통계 집계 및 UDS 디코더 구현 (일별 10~20분)

## 3. 작업 원칙

- **실험 계획:** 실험 수행 전 `day-N.md`에 `문제 정의 → 가설 수립 → 성공 기준`을 항목별로 작성한다.
- **설계 결정 기록:** 복수의 대안을 검토한 설계 결정은 `docs/decisions.md`에 기록한다 (상황 / 선택지 / 결정 / 근거 / 트레이드오프 / 재검토 조건).
- **측정 기반 검증:** 실제 측정값만 `design-intent.md` 5절의 결과 항목에 기록한다. 측정하지 않은 항목은 추정값을 기입하지 않고 `미측정`으로 표시한다.
- **설계 근거 관리:** 프로젝트 목적, 구현 범위, 시스템 구조, 설계 결정(D1~D20), 기술 지표와 비용 간의 연관성 및 설계 검증 기준은 `docs/design-intent.md`에 정의한다. 실험을 통해 검증된 설계 결정의 상태는 `확인됨`으로 변경하며, 초기 설계와 실험 결과가 다른 경우 변경 근거와 함께 갱신한다.

## 문서별 작성 원칙 및 구성

각 문서의 목적과 역할에 따라 서술 관점과 구성 방식을 구분한다. 동일한 기술적 내용이라도 문서의 목적에 적합한 방식으로 작성한다.

| 문서 | 서술 관점 | 주요 구성 |
|---|---|---|
| `README.md` | 현장 문제 및 기술적 검증 과제 중심 | 문제 정의 → 기술적 검증 과제 → 과제별 측정 결과 |
| `docs/design-intent.md` | 시스템 설계 및 검증 중심 | 설계 목적 → 구현 범위 → 시스템 구조 → 설계 결정(대안, 근거, 트레이드오프) → 검증 기준 |
| `docs/diag-spec.md` | 요구사항 기반 개발 및 추적성 중심 | 요구사항 ID → 서비스·DID·DTC 정의 → 요구사항 추적표 |
| 기술 블로그 | 학습 및 문제 해결 과정 중심 | 학습 주제 및 기술적 의문 → 가설 수립 → 판단 오류 및 개선 과정 → 학습 결과 |
| `docs/day-N.md` | 실험 및 검증 과정 중심 | 문제 정의 → 가설 수립 → 성공 기준 → 실험 결과 → 학습 내용 점검 및 질의응답 |

## 4. 일별 기록 항목

- `docs/day-N.md`: 작업 내용, 실험 결과 및 로그, 문제 발생 및 해결 과정, **학습 내용 점검 및 질의응답(3문항)**

## 5. 일정 지연 시 범위 조정

일정 지연 시 다음 순서에 따라 구현 및 산출물의 범위를 조정한다.

1. Tester 시험 결과 보고서 → PASS/FAIL 출력으로 간소화
2. FMEA 분석표 → 분석 대상 고장 모드 2개로 축소
3. `0x11` 구현 → Day 7로 이관

**필수 유지 항목:** 진단 사양서, NRC 판정 순서, DTC 디바운스

## 6. 저장소 구조

```text
stm32-uds-diagnostics/
├── firmware/          # CubeMX(CMake) 프로젝트, 사용자 구현 코드는 Core/Src/app/에 배치
├── bootloader/        # 3주차: UDS 재프로그래밍 부트로더 (독립 프로젝트)
├── tests/             # PC 기반 로직 단위시험 (ISO-TP, DTC)
├── tester/            # 진단기, 게이트웨이(gateway.py), 펌웨어 갱신 도구(flash.py)
│   └── scripts/       # isotpsend/isotprecv 기반 셸 테스트
├── analysis/          # 로그 파서, pandas 기반 데이터 분석, matplotlib 시각화 스크립트
├── docs/              # plan*.md, design-intent.md, decisions.md, diag-spec.md, fmea.md, day-N.md, 시험 결과
│   ├── img/           # 분석 결과 그래프 (PNG)
│   └── logs/          # candump -L / isotpdump 원본 로그
└── README.md          # 프로젝트 요약, 시스템 구성도 및 대표 로그 (1주차 초안 → 1/8 최종본)
```

## 7. 기술 블로그 작성 계획 (3주간 총 8편)

기술 블로그는 일자별 작업 기록이 아닌 **개별 기술적 질문을 중심으로 구성**한다. 일별 구현 및 실험 과정은 `day-N.md`에 기록하고, 블로그에서는 실험 결과가 확보된 주제를 중심으로 학습 과정과 검증 결과를 정리한다.

작성 일정은 관련 실험이 완료된 이후, 상대적으로 구현 및 검증 부담이 적은 날로 배정한다.

| 번호 | 주제 (가제) | 관련 실험 | README 검증 과제 | 작성 예정일 |
|---|---|---|---|---|
| ① | CAN 수신 구조 설계: 링 버퍼 적용 및 FIFO 분리 근거 | Day 1 | Q3 (Day 10 실험 결과 추가) | Day 2 (12/20) |
| ② | ISO-TP 직접 구현 과정에서의 문제 분석 및 개선 | Day 2, 6 | — | Day 6 (12/24) |
| ③ | DTC 디바운스 임계값에 따른 오검출 분석 및 검증 자동화 | Day 5 ~ 7 | Q1, Q8 | Day 7 (12/25) |
| ④ | Watchdog 기반 태스크 실행 중단 검출 및 대응 | Day 8 | Q4 | Day 9 (12/27) |
| ⑤ | 고장 확정 이전의 이상 징후 검출: `19 14` 및 Fail-safe | Day 10, 13 | Q2, Q5 | Day 14 (1/1) |
| ⑥ | CAN 기반 펌웨어 업데이트: 부트로더 및 UDS 재프로그래밍 서비스(`34`/`36`/`37`) | Day 15, 16 | — | Day 16 (1/3) |
| ⑦ | REST 기반 진단 게이트웨이를 통한 차량 진단 및 원격 업데이트 | Day 12, 17 | Q6 | Day 19 (1/6) |
| ⑧ | 펌웨어 업데이트 실패에 대비한 복구 가능 구조 설계 | Day 16, 18 | Q7 | Day 21 (1/8) |

### 작성 원칙

- **서술 구조:** 학습 기록을 중심으로 기술적 의문 → 가설 수립 → 판단 오류 및 개선 과정 → 정량적 검증 결과 순으로 구성한다.
- **작성 범위 및 소요 시간:** 글 한 편당 하나의 핵심 질문을 중심으로 작성하며, 실험 결과를 나타내는 그래프 1~2개를 포함한다. 예상 작성 소요 시간은 편당 30~40분으로 설정한다.
- **공통 작성 항목:** 참고 자료(표준 문서 및 오픈소스 구현)와 직접 구현·검증한 범위를 명확히 구분하고, 본 프로젝트의 구현 방식과 양산 소프트웨어 구조(AUTOSAR 등)의 차이점을 별도 문단에서 기술한다.
- **README 연계:** 블로그 게시 이후 `README.md`의 기술적 검증 과제 및 측정 결과 표에 해당 게시글의 링크를 추가한다.
- **일정 지연 시 대응:** 예정된 작성 일정 내에 완료하기 어려운 경우 제목, 실험 결과 그래프 및 핵심 내용 3줄을 우선 기록하고, 다음 주말에 본문을 완성한다.

## 8. 참고 자료

- ST RM0090 (STM32F405/407 Reference Manual) — bxCAN 장
- Linux Kernel Documentation: ISO 15765-2 (ISO-TP) — https://www.kernel.org/doc/html/v6.18/networking/iso15765-2.html
- CSS Electronics: UDS Explained — https://www.csselectronics.com/pages/uds-protocol-tutorial-unified-diagnostic-services
- can-utils — https://github.com/linux-can/can-utils