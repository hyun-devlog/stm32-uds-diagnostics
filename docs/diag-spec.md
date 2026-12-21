# 진단 사양서 (Diagnostic Specification) — 파워 윈도우 ECU

> 본 문서는 ECU와 진단기(Tester 및 게이트웨이) 간의 **진단 인터페이스 및 기능 요구사항**을 정의한다.
> 구현 대상 기능은 요구사항으로 정의하고, 구현 방법은 설계 결정(`design-intent.md`의 D번호)과 연결하며, 요구사항 충족 여부는 시험을 통해 검증한다.
>
> 본 사양서는 차량 진단 소프트웨어의 구조와 동작 원리를 이해하기 위한 학습용 ECU를 대상으로 하며, 실제 양산 제품의 사양을 의미하지 않는다.
>
> 버전: v0.1 (Day 3 초안)
>
> 작성 일정: Day 3 세션 및 서비스 정의 → Day 4 DID 정의 → Day 5 DTC 정의 → Day 7 요구사항 추적표 초안 작성 → 2·3주차 구현 범위 확장 및 사양 갱신 → Day 20 요구사항 추적표 완성

## 1. 개요

| 항목 | 사양 |
|---|---|
| 대상 ECU | 파워 윈도우 ECU (STM32F407, RRC Lite) |
| CAN 통신 설정 | CAN 2.0A, 500 kbps, 11비트 CAN ID |
| 진단 주소 지정 방식 | Normal Addressing |
| 진단 요청 ID | 물리 주소 `0x7E0`, 기능 주소 `0x7DF` |
| 진단 응답 ID | `0x7E8` |
| 전송 계층 | ISO-TP (ISO 15765-2), 패딩 값: (Day 2에 결정) |
| 응용 계층 | UDS (ISO 14229-1) 일부 서비스 |

## 2. 요구사항 식별 및 정의 규칙

| ID 접두어 | 적용 범위 | 정의 시작 일정 |
|---|---|---|
| `REQ-DIAG-xxx` | 진단 통신, UDS 서비스 및 DTC 관리 | Day 3 |
| `REQ-WIN-xxx` | 파워 윈도우 제어 기능(위치 제어, 끝 위치 정지, 끼임 방지, 원격 제어 명령) | Day 9 |
| `REQ-SAFE-xxx` | 안전 메커니즘(Watchdog, 자가 점검, Fail-safe, 통신 두절 대응) | Day 8, 10, 13 |
| `REQ-PROG-xxx` | ECU 재프로그래밍 및 원격 펌웨어 업데이트 | Day 15 |

- 개별 요구사항은 **독립적으로 검증 가능한 단일 요구사항**으로 정의한다.
  - 예: S3 타임아웃(5 s)이 만료되면 ECU는 기본 세션으로 전환되어야 한다.
- 각 요구사항에는 정의 근거(관련 표준 조항 요약 또는 설계 결정 D번호)와 대응 검증 시험을 연결하여 추적성을 확보한다.

## 3. 진단 세션별 서비스 지원 및 접근 조건 (Day 3)

| 서비스 | SID | 기본 세션 | 확장 세션 | 프로그래밍 세션 | 보안 접근 필요 여부 | 구현 상태 |
|---|---|---|---|---|---|---|
| DiagnosticSessionControl | `0x10` | O | O | (Day 16) | 아니요 | 구현 완료 (서브 기능 `0x01`, `0x03`) |
| ECUReset | `0x11` | | | | | 구현 예정 (Day 6) |
| ClearDiagnosticInformation | `0x14` | | | | | 구현 예정 (Day 5~) |
| ReadDTCInformation | `0x19` | | | | | 구현 예정 (Day 5~) |
| ReadDataByIdentifier | `0x22` | | | | | 구현 예정 (Day 4) |
| SecurityAccess | `0x27` | | | | | 구현 예정 (Day 16) |
| TesterPresent | `0x3E` | O | O | (Day 16) | 아니요 | 구현 완료 (서브 기능 `0x00`) |

- 서브 기능 바이트의 최상위 비트(Bit 7, `0x80`)는 긍정 응답 억제 비트(`suppressPosRspMsgIndicationBit`)로 처리한다.
- 구현 예정인 서비스의 세션별 지원 여부 및 보안 접근 조건은 해당 서비스의 구현 단계에서 정의한다.

## 4. 서비스별 요구사항 (Day 3~)

| 요구사항 ID | 요구사항 | 정의 근거 | 검증 시험 ID |
|---|---|---|---|
| `REQ-DIAG-002` | ECU는 `10 01` 및 `10 03` 요청을 수신하면 해당 진단 세션으로 전환하고, `50 <세션> <P2Server_max 2B> <P2*Server_max 2B>` 형식으로 긍정 응답을 반환해야 한다. P2Server_max는 1 ms 단위로 50 ms, P2*Server_max는 10 ms 단위로 5,000 ms를 표현해야 한다. | D8, py-uds 서비스 형식 | `test_dsc_extended`, `test_dsc_back_to_default` |
| `REQ-DIAG-003` | ECU는 비기본 진단 세션에서 S3 타이머(5,000 ms)가 만료될 때까지 추가 진단 요청이 없으면 기본 진단 세션으로 복귀해야 한다. | py-uds 시간 파라미터(S3Server) | `test_s3_timeout`, `test_s3_wrap` |
| `REQ-DIAG-004` | ECU는 `3E 00` 요청에 대해 `7E 00`으로 응답해야 하며, 유효한 TesterPresent 요청을 수신하면 비기본 진단 세션의 S3 타이머를 재시작해야 한다. | ISO 14229-1 요약 자료 | `test_tester_present`, `test_s3_restarted_by_tester_present` |
| `REQ-DIAG-005` | ECU는 서브 기능의 `suppressPosRspMsgIndicationBit`가 1로 설정된 경우 긍정 응답을 억제해야 한다. 부정 응답에는 해당 비트에 따른 응답 억제를 적용하지 않아야 하며, 기능 주소 기반 요청에 대한 별도의 응답 억제 규칙은 `REQ-DIAG-007`을 따라야 한다. | AUTOSAR `SWS_Dcm_00200` | `test_dsc_suppressed_still_changes_session`, `test_mixed_errors` |
| `REQ-DIAG-006` | ECU는 5절에서 정의한 NRC 판정 순서에 따라 진단 요청을 검증하고, 최초로 충족하지 못한 검증 조건에 해당하는 NRC를 반환해야 한다. 단, 기능 주소 기반 요청에 대한 응답 억제 규칙은 `REQ-DIAG-007`을 따라야 한다. | AUTOSAR `SWS_Dcm_00827`, D8 | `test_single_errors`, `test_mixed_errors` |
| `REQ-DIAG-007` | ECU는 기능 주소(`0x7DF`)로 수신한 진단 요청의 처리 결과가 NRC `0x11`, `0x12`, `0x31`, `0x7E`, `0x7F` 중 하나에 해당하는 경우 부정 응답을 억제해야 한다. | AUTOSAR `SWS_Dcm_00001` | `test_functional_suppression` |

## 5. NRC 판정 순서 (Day 3)

| 판정 순서 | 검증 조건 | NRC | 정의 근거 |
|---|---|---|---|
| 1 | 요청 SID의 지원 여부 | `0x11` | AUTOSAR `SWS_Dcm_00197` |
| 2 | 현재 진단 세션에서의 서비스 허용 여부 | `0x7F` | `SWS_Dcm_00211` |
| 3 | 서비스 접근에 필요한 보안 수준 충족 여부 | `0x33` | `SWS_Dcm_00217` (Day 16 구현 예정) |
| 4 | 최소 요청 길이 충족 여부 (서브 기능을 포함하는 서비스는 최소 2 B) | `0x13` | `SWS_Dcm_00696` (판정 순서상 위치는 설계 가정) |
| 5 | 요청 서브 기능의 지원 여부 | `0x12` | `SWS_Dcm_00273` |
| 6 | 현재 진단 세션에서의 서브 기능 허용 여부 | `0x7E` | `SWS_Dcm_00616` |
| 7 | 서비스별 전체 요청 길이의 유효성 | `0x13` | 서비스 처리 함수에서 판정 (판정 순서상 위치는 설계 가정) |
| 8 | 서비스별 실행 조건 충족 여부 | `0x22` | 서비스 처리 함수에서 판정 |

- 출처: [AUTOSAR SWS Diagnostic Communication Manager R20-11, 7.5.4절](https://www.autosar.org/fileadmin/standards/R20-11/CP/AUTOSAR_SWS_DiagnosticCommunicationManager.pdf)
- 정의 근거 및 한계:
  - ISO 14229-1 원문은 직접 확인하지 않았으며, AUTOSAR Dcm 사양서를 참고하여 NRC 판정 순서를 정의했다.
  - 참고한 AUTOSAR 사양서에서는 서비스의 세션 및 보안 접근 검사를 요청 형식 검사보다 우선하도록 정의하고 있다.
  - 요청 형식 검사 단계의 세부 판정 순서에 대해서는 명시적인 근거를 확인하지 못했다. 따라서 4번(최소 요청 길이 검사)과 7번(전체 요청 길이 검사)의 판정 순서상 위치는 본 프로젝트의 설계 가정으로 정의했다.

## 6. DID 정의 (Day 4)

| DID | 데이터 항목명 | 데이터 길이 | 데이터 형식 | 읽기 허용 세션 | 요구사항 ID |
|---|---|---|---|---|---|
| | | | | | |

## 7. DTC 정의 (Day 5~)

| DTC | 고장 정의 | 고장 판정 조건 | 디바운스 임계값 (고장 확정 기준) | 지원 상태 비트 | Freeze Frame 저장 항목 | 요구사항 ID |
|---|---|---|---|---|---|---|
| | | | | | | |

## 8. 요구사항 추적표 (Day 7 초안 → Day 20 완성)

| 요구사항 ID | 관련 설계 결정 | 구현 위치 | 단위시험 ID | 통합시험 ID | 검증 결과 |
|---|---|---|---|---|---|
| | | | | | |

대응 검증 시험이 연결되지 않은 요구사항은 검증 결과 항목에 **미검증**으로 표시한다.