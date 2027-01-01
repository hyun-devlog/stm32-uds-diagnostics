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
| ECUReset | `0x11` | O | O | (Day 16) | 아니요 | 구현 완료 (Day 6, hardReset(`0x01`)만 지원) |
| ClearDiagnosticInformation | `0x14` | O | O | (Day 16) | 아니요 | 구현 중 (Day 5, 전체 DTC 삭제 그룹 `FFFFFF`만 지원) |
| ReadDTCInformation | `0x19` | O | O | (Day 16) | 아니요 | 구현 (Day 5 `0x01`·`0x02`, Day 11 `0x04` Freeze Frame, Day 130x14 FDC) |
| ReadDataByIdentifier | `0x22` | O | O | (Day 16) | 아니요 (DID별 세션 접근 조건은 6절 참조) | 구현 (Day 4) |
| SecurityAccess | `0x27` | X (`0x7F`) | O | (Day 16) | 아니요 (해당 서비스에서 보안 해제 수행) | 구현 (Day 11, 레벨 1: `0x01`/`0x02`). 보드 미검증 |
| RoutineControl | `0x31` | X (`0x7F`) | O | (Day 16) | 예 (레벨 1) | 구현 (Day 11, `startRoutine` `0x01`, RID `0x0201`만 지원). 보드 미검증 |
| TesterPresent | `0x3E` | O | O | (Day 16) | 아니요 | 구현 완료 (서브 기능 `0x00`) |

- 서브 기능 바이트의 최상위 비트(Bit 7, `0x80`)는 긍정 응답 억제 비트(`suppressPosRspMsgIndicationBit`)로 처리한다.
- 구현 예정인 서비스의 세션별 지원 여부 및 보안 접근 조건은 해당 서비스의 구현 단계에서 정의한다.
- `0x22` 서비스는 기본 및 확장 진단 세션에서 모두 허용하며, 개별 DID의 읽기 접근 조건은 6절에서 정의한다. 요청한 DID가 모두 현재 진단 세션에서 접근 불가능한 경우, 서비스 자체는 허용되므로 NRC `0x7F`가 아닌 `0x31`을 반환한다.
- `0x11` 서비스는 서브 기능 `0x01`(hardReset)만 지원한다. `0x02`(keyOffOnReset)와 `0x03`(softReset)은 단일 MCU 소프트웨어 리셋으로 각 서브 기능의 동작 차이를 구현하기 어려우므로 NRC `0x12`를 반환한다. `0x01` 역시 실제 전원 차단 없이 소프트웨어 리셋으로 구현하므로 hardReset의 근사 구현으로 간주한다.

- 보안 접근(`0x27`, Day 11):

  | 항목 | 값 |
  |---|---|
  | 레벨 | 1 (requestSeed `0x01`, sendKey `0x02`) |
  | Seed / Key | 각각 4 B. 보안 해제 상태에서 Seed 요청 시 `00 00 00 00` 반환. 잘못된 Key를 수신하면 해당 Seed 무효화 |
  | 시도 제한 | 잘못된 Key 3회 입력 시 `0x36` 반환 후 10,000 ms 동안 `27 01`·`27 02` 요청에 `0x37` 반환. 지연 종료 후 시도 횟수 초기화. `0x24`는 시도 횟수에 포함하지 않음 |
  | 부팅 직후 | 부팅 후 약 10,000 ms 동안 `0x37` 반환 (리셋을 통한 시도 횟수 초기화 방지) |
  | 재잠금 | 모든 `0x10` 요청, S3 만료 및 ECU 리셋 시 보안 잠금. 재잠금 시 시도 횟수와 지연 상태는 유지 |
  | 판정 순서 | 요청 길이 `0x13` → 지연 상태 `0x37` → 요청 순서 `0x24` → Key 검증 `0x35`/`0x36` |
  | 보호 대상 | `0x31` RID `0x0201` (위치 원점 설정) |

  Key 알고리즘은 학습용 대칭 방식으로 구현하였으며, 양산 수준의 보안성을 제공하지 않는다(decisions.md, 2026-12-29). 정비 시 부팅 후 약 10초 동안 보안 접근이 제한되는 점에 유의한다.

## 4. 서비스별 요구사항 (Day 3~)

| 요구사항 ID | 요구사항 | 정의 근거 | 검증 시험 ID |
|---|---|---|---|
| `REQ-DIAG-002` | ECU는 `10 01` 및 `10 03` 요청을 수신하면 해당 진단 세션으로 전환하고, `50 <세션> <P2Server_max 2B> <P2*Server_max 2B>` 형식으로 긍정 응답을 반환해야 한다. P2Server_max는 1 ms 단위로 50 ms, P2*Server_max는 10 ms 단위로 5,000 ms를 표현해야 한다. | D8, py-uds 서비스 형식 | `test_dsc_extended`, `test_dsc_back_to_default` |
| `REQ-DIAG-003` | ECU는 비기본 진단 세션에서 S3 타이머(5,000 ms)가 만료될 때까지 추가 진단 요청이 없으면 기본 진단 세션으로 복귀해야 한다. | py-uds 시간 파라미터(S3Server) | `test_s3_timeout`, `test_s3_wrap` |
| `REQ-DIAG-004` | ECU는 `3E 00` 요청에 대해 `7E 00`으로 응답해야 하며, 유효한 TesterPresent 요청을 수신하면 비기본 진단 세션의 S3 타이머를 재시작해야 한다. | ISO 14229-1 요약 자료 | `test_tester_present`, `test_s3_restarted_by_tester_present` |
| `REQ-DIAG-005` | ECU는 서브 기능의 `suppressPosRspMsgIndicationBit`가 1로 설정된 경우 긍정 응답을 억제해야 한다. 부정 응답에는 해당 비트에 따른 응답 억제를 적용하지 않아야 하며, 기능 주소 기반 요청에 대한 별도의 응답 억제 규칙은 `REQ-DIAG-007`을 따라야 한다. | AUTOSAR `SWS_Dcm_00200` | `test_dsc_suppressed_still_changes_session`, `test_mixed_errors` |
| `REQ-DIAG-006` | ECU는 5절에서 정의한 NRC 판정 순서에 따라 진단 요청을 검증하고, 최초로 충족하지 못한 검증 조건에 해당하는 NRC를 반환해야 한다. 단, 기능 주소 기반 요청에 대한 응답 억제 규칙은 `REQ-DIAG-007`을 따라야 한다. | AUTOSAR `SWS_Dcm_00827`, D8 | `test_single_errors`, `test_mixed_errors` |
| `REQ-DIAG-007` | ECU는 기능 주소(`0x7DF`)로 수신한 진단 요청의 처리 결과가 NRC `0x11`, `0x12`, `0x31`, `0x7E`, `0x7F` 중 하나에 해당하는 경우 부정 응답을 억제해야 한다. | AUTOSAR `SWS_Dcm_00001` | `test_functional_suppression` |
| `REQ-DIAG-008` | ECU는 `22 <DID 2B> [<DID 2B> ...]` 요청(DID 1~4개)을 수신하면, 읽기 가능한 각 DID에 대해 요청 순서대로 `<DID 2B> <데이터>`를 구성하여 `62`로 시작하는 긍정 응답을 반환해야 한다. 요청 길이가 `1 + 2×n`(1 ≤ n ≤ 4)을 충족하지 않으면 NRC `0x13`, 요청한 DID를 모두 읽을 수 없으면 NRC `0x31`, 전체 응답 길이가 `UDS_RSP_MAX`(256 B)를 초과하면 NRC `0x14`를 반환해야 한다. 단, 기능 주소 기반 요청에 대한 NRC 억제 규칙은 `REQ-DIAG-007`을 따라야 한다. | AUTOSAR Dcm 요구사항 `SWS_Dcm_01335`(허용 DID 개수 초과 시 NRC `0x13`), `SWS_Dcm_00438`(요청한 모든 DID가 미지원인 경우 NRC `0x31`), `SWS_Dcm_00434`(요청한 모든 DID를 현재 세션에서 읽을 수 없는 경우 NRC `0x31`)를 정의 근거로 적용한다. 요청 길이 형식(`1 + 2×n`) 검사, 일부 DID에 대한 읽기 불가 시 해당 DID를 응답에서 제외하는 처리 방식, 응답 길이 초과 시 NRC `0x14` 반환 조건은 해당 절에서 명시적인 근거를 확인하지 못했으므로 프로젝트의 설계 가정으로 정의한다. | `test_rdbi_length`, `test_rdbi_unknown_did`, `test_rdbi_multi`, `test_rdbi_partial` |
| `REQ-DIAG-009` | ECU는 기본 및 확장 진단 세션에서 `22 F1 90` 요청을 수신하면 17 B의 ASCII 형식 VIN 데이터를 포함하여 `62 F1 90 <VIN 17B>` 형식으로 긍정 응답을 반환해야 한다. | ISO 14229-1 표준 DID(`VINDataIdentifier`) | `test_rdbi_vin` |
| `REQ-DIAG-010` | ECU는 기본 및 확장 진단 세션에서 `22 F1 95` 요청을 수신하면 8 B의 ASCII 형식 소프트웨어 버전 데이터를 포함하여 `62 F1 95 <버전 8B>` 형식으로 긍정 응답을 반환해야 한다. | ISO 14229-1 표준 DID(`systemSupplierECUSoftwareVersionNumber`), 데이터 길이 및 인코딩 방식은 프로젝트 정의 | `test_rdbi_sw_version` |
| `REQ-DIAG-011` | ECU는 확장 진단 세션에서 `22 01 01` 요청을 수신하면 창문 위치(0~100 %)를 1 B 데이터로 인코딩하여 `62 01 01 <위치 1B>` 형식으로 긍정 응답을 반환해야 한다. 기본 진단 세션에서 동일한 요청을 수신하면 NRC `0x31`을 반환해야 한다. 단, 기능 주소 기반 요청에 대한 NRC 억제 규칙은 `REQ-DIAG-007`을 따라야 한다. | 프로젝트 설계 결정(진단 세션별 DID 접근 조건 검증용) | `test_rdbi_window_pos_session` |
| `REQ-DIAG-015` | ECU는 `19 01 <상태 마스크>` 요청에 대해 `59 01 7F 04 <개수 2B>` 형식으로 응답해야 한다. 개수는 각 DTC의 상태 바이트와 요청된 마스크의 비트 AND 연산 결과가 0이 아닌 DTC의 수로 계산한다. | ISO 14229-1 요약 자료, diag-spec 7절 | `test_rdtc_count`, `test_rdtc_format` |
| `REQ-DIAG-016` | ECU는 `19 02 <상태 마스크>` 요청에 대해 `59 02 7F` 뒤에 조회 조건을 만족하는 각 DTC의 `<DTC 3B> <상태 1B>`를 이어 붙여 응답해야 한다. 조건을 만족하는 DTC가 없으면 `59 02 7F`만 반환해야 한다. | ISO 14229-1 요약 자료, diag-spec 7절 | `test_rdtc_list`, `test_rdtc_format` |
| `REQ-DIAG-017` | ECU는 `14 FF FF FF` 요청을 수신하면 모든 DTC의 상태를 `0x50`으로 초기화하고 디바운스 카운터를 0으로 재설정한 뒤 `54`로 응답해야 한다. 요청 길이가 4 B가 아니면 `0x13`, 그룹 식별자가 `FFFFFF`가 아니면 `0x31`로 부정 응답해야 하며, 이 경우 DTC 상태를 변경하지 않아야 한다. | ISO 14229-1 요약 자료, 설계 결정(전체 삭제만 지원) | `test_clear_dtc`, `test_clear_dtc_errors` |
| `REQ-DIAG-018` | ECU는 `11 01` 요청을 수신하면 긍정 응답(`51 01`)의 송신 완료를 확인한 후 리셋을 수행해야 한다. 송신 완료를 확인하지 못한 경우 리셋 수락 시점부터 100 ms가 경과하면 리셋을 수행해야 한다. 리셋 수락 이후 리셋 수행 전까지 수신한 새로운 진단 요청은 처리하지 않아야 한다. `suppressPosRspMsgIndicationBit`가 설정된 `11 81` 요청은 긍정 응답 없이 리셋을 수행해야 한다. 서브 기능 `0x02`, `0x03`에는 NRC `0x12`를, 요청 길이 오류(2 B가 아닌 경우)에는 NRC `0x13`을 반환하고 리셋을 수행하지 않아야 한다. 단, 기능 주소 기반 요청에 대한 NRC 억제 규칙은 `REQ-DIAG-007`을 따라야 한다. 리셋 이후 ECU는 기본 진단 세션으로 시작해야 하며, RAM에 저장된 DTC 정보는 초기화되어야 한다(D6). | AUTOSAR Dcm 요구사항 `SWS_Dcm_00373`(긍정 응답 전 리셋 모드 결정), `SWS_Dcm_00594`(긍정 응답 송신 완료 확인 후 리셋 수행), `SWS_Dcm_00834`(리셋 처리 중 수신한 요청 무시)를 요구사항 정의 근거로 적용한다. 송신 완료 판단 조건(ISO-TP 송신 상태 `IDLE` 및 CAN 송신 메일박스 3개가 모두 비어 있는 상태), 최대 대기 시간 100 ms, `11 81` 요청의 리셋 수행 시점, 지원 서브 기능 범위는 참조 사양의 해당 절에서 명시적인 근거를 확인하지 못했으므로 프로젝트의 설계 가정으로 정의한다. | `test_ecu_reset`, `test_ecu_reset_suppressed`, `test_ecu_reset_errors`, `test_ecu_reset_functional`, Day 6 보드 실험 ②(`docs/logs/day6_ecu-reset.txt`) |
| `REQ-DIAG-019` | ECU는 부팅 시 리셋 원인을 1회 확인해야 한다. 이전 리셋이 Window Watchdog(WWDG)에 의해 발생한 경우 DTC `0xF00047`(U3000-47)을 디바운스 없이 확정 고장으로 기록하고, 그 외의 경우에는 고장 판정 결과를 통과(PASSED)로 기록해야 한다. 해당 DTC는 10 ms 주기의 고장 판정 대상에서 제외하며, `14 FF FF FF` 요청으로 삭제된 이후에는 다음 부팅까지 상태 바이트 `0x50`을 유지해야 한다. | 설계 결정(Day 8 생존 감시, `decisions.md` 2026-12-26 "생존 감시" 및 "리셋 원인 DTC 코드" 항목). DTC 코드 및 FTB는 정비 자료의 사용 사례를 근거로 선정하였으며, SAE J2012 원문과의 일치 여부는 확인하지 못하였다. | `test_report_final`, `test_init_status`, 보드 실험 ⑤ (`docs/logs/day8_rstdtc_pi.txt`) |
| `REQ-DIAG-020` | ECU는 확장 세션에서 `22 01 02` 요청을 수신하면 diagTask, faultTask, logTask, superTask의 최소 잔여 스택 크기와 최소 잔여 힙 크기를 각각 2 B(big-endian, 단위: 바이트), 총 10 B의 데이터로 응답해야 한다. 기본 세션에서는 NRC `0x31`을 반환해야 한다. 응답 데이터는 최대 1초 이전에 측정된 값일 수 있다. | 설계 결정(`decisions.md` 2026-12-26 "자원 여유량 DID") | `test_rdbi_resources`, 보드 실험 ③(`docs/logs/day8_selfcheck_pi.txt`) |
| `REQ-DIAG-021` | 부팅 시 자가 점검 결과를 DID `0x0103`으로 제공하며, 확장 세션에서만 조회할 수 있어야 한다. | 실험 ⑦: 기본 세션에서 `7F 22 31` 반환, 확장 세션에서 응답 데이터(17 B)와 부팅 메시지의 출력값 일치 확인 | Day 8 |
| `REQ-DIAG-022` | ECU는 확장 세션에서 `27 01` 요청에 `67 01 <Seed 4B>`로 응답하고, `27 02 <Key 4B>` 요청의 Key가 유효하면 `67 02`로 응답하여 보안 레벨 1을 해제해야 한다. 잘못된 Key가 3회 입력되면 `0x36`을 반환하고, 이후 10,000 ms 동안 `0x37`을 반환해야 한다. 부팅 직후에도 동일한 지연을 적용해야 한다. 유효한 Seed 없이 Key를 요청하면 `0x24`를 반환해야 하며, `0x10` 요청 또는 S3 만료 시 보안 상태를 다시 잠가야 한다. | ISO 14229-1 요약 자료, 공개 취약점 사례(시도 제한·지연 부재) | `test_security` 전체, `test_sa_session`, `test_sa_boot_delay`, `test_sa_length`, `test_sa_wrong_keys`, `test_relock`, `test_no_hooks` |
| `REQ-DIAG-023` | ECU는 확장 세션에서 보안 레벨 1이 해제된 경우에만 `31 01 02 01` 요청을 수행하고 `71 01 02 01`로 응답해야 한다. 기본 세션에서는 `0x7F`, 보안 잠금 상태에서는 `0x33`, 창문이 정지 상태(모드 OFF, 듀티 0, 최근 5 ms 동안 엔코더 변화 0)가 아니면 `0x22`, 지원하지 않는 RID에는 `0x31`을 반환해야 한다. | Day 9 한계(원점 복귀 없음), D18 | `test_sa_unlock_and_routine`, `test_routine_nrc`, `test_relock` |
| `REQ-DIAG-024` | ECU는 DTC의 `testFailed`가 0에서 1로 전환되는 시점에 창문 상태(DID `0x0120`, 11 B)를 저장해야 한다. 기록 `0x01`은 삭제 이후 최초 발생 기록, `0x02`는 가장 최근 발생 기록으로 관리한다. `19 04 <DTC 3B> <기록 번호>` 요청에는 `59 04 <DTC 3B> <상태> [<기록 번호> 01 01 20 <데이터 11B>]...` 형식으로 응답해야 한다. 저장된 기록이 없으면 DTC와 상태만 반환하고, 존재하지 않는 DTC 또는 지원하지 않는 기록 번호에는 `0x31`을 반환해야 한다. `14 FF FF FF` 요청 시 저장된 기록도 함께 삭제해야 한다. | ISO 14229-1 `0x19 04` 요약 자료, M1-3·T11-3 | `test_snap_first_last`, `test_snap_clear`, `test_snap_cycle_keeps`, `test_snap_final`, `test_snap_bad_args`, `test_rdtc_snapshot`, `test_rdtc_snapshot_nrc` |
| `REQ-DIAG-025` | ECU는 `19 14` 요청에 Fault Detection Counter가 `0x01`~`0x7E`(prefailed)인 DTC만 `59 14 (<DTC 3B> <FDC 1B>)...` 형식으로 응답해야 한다. | ISO 14229-1 reportDTCFaultDetectionCounter, Day 13 | `test_rdtc_fdc` |

## 5. NRC 판정 순서 (Day 3)

| 판정 순서 | 검증 조건 | NRC | 정의 근거 |
|---|---|---|---|
| 1 | 요청 SID의 지원 여부 | `0x11` | AUTOSAR `SWS_Dcm_00197` |
| 2 | 현재 진단 세션에서의 서비스 허용 여부 | `0x7F` | `SWS_Dcm_00211` |
| 3 | 서비스 접근에 필요한 보안 수준 충족 여부 | `0x33` | `SWS_Dcm_00217` (Day 11 구현: 서비스별 보안 레벨을 서비스 표에 정의했으며, 현재 `0x31`에만 레벨 1 적용) |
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
| `0xF190` | VIN (차대번호) | 17 B | ASCII, 학습용 모의 VIN | 기본, 확장 | `REQ-DIAG-009` |
| `0xF195` | 공급사 ECU 소프트웨어 버전 | 8 B | ASCII, `SW 0.4.0` | 기본, 확장 | `REQ-DIAG-010` |
| `0x0101` | 창문 위치 (모의 센서) | 1 B | 부호 없는 정수, 0~100 (%) | 확장 | `REQ-DIAG-011` |
| `0x0102` | 자원 여유량 (스택·힙 최소 잔여량) | 10 B | diagTask, faultTask, logTask, superTask의 최소 잔여 스택 크기와 최소 잔여 힙 크기 순으로 구성. 각 2 B(big-endian, 단위: B), 1초 주기로 갱신 | 확장 | `REQ-DIAG-020` |
| `0x0103` | 부팅 시 자가 점검 결과 | 17 | 확장 | RAM 검사 결과(1 B) · RAM 검사 시간(4 B, µs) · Flash CRC(4 B) · CRC 계산 범위(4 B, B) · CRC 계산 시간(4 B, µs), 다중 바이트 필드는 big-endian |

- 서비스 공통 규칙(요청 및 응답 형식, NRC 반환 조건)은 4절의 `REQ-DIAG-008`을 따른다.
- `0xF190`과 `0xF195`는 ISO 14229-1에서 정의한 표준 DID이며, `0x0101`과 `0x0102`는 제조사 정의 범위에서 선정한 프로젝트 전용 DID이다. 스택 및 힙 여유량에 해당하는 표준 DID는 확인하지 못하였다.
- DID `0x0103`의 RAM 검사 결과는 `0x01`(PASS), `0x00`(FAIL)로 정의한다. 검사 실패 시 부팅을 중단하므로 진단기를 통해 정상적으로 조회할 수 있는 값은 `0x01`로 제한된다. Flash CRC는 기준값과 비교하지 않은 단순 계산값이며, 무결성 판정 결과를 의미하지 않는다.
- 정의 근거 및 한계:
  - 요청한 DID 중 일부를 읽을 수 없는 경우, 해당 DID를 응답에서 제외하고 읽기 가능한 DID의 데이터만 포함하여 긍정 응답을 반환한다. 해당 처리 정책은 표준 원문과 대조하지 못했으므로 설계 가정으로 정의했으며, 공개된 UDS 서버 구현(`driftregion/iso14229`)과 비교하여 검증한다. `udsoncan`은 다중 DID 응답 해석 및 클라이언트 상호운용성 검증에 활용한다.
  - 현재 DID 정의 테이블에서 동일 DID의 중복 요청을 허용한다고 가정할 경우, 최대 응답 길이는 `1 + 4 × (2 + 17) = 77 B`이다. 이는 `UDS_RSP_MAX`(256 B) 이내이므로 현재 정의된 DID 및 요청 개수 제한에서는 NRC `0x14`의 반환 조건이 발생하지 않는다.
  - NRC `0x14` 판정 로직은 향후 DID 추가 및 응답 데이터 길이 증가에 대비한 방어적 구현이다. 시험용 DID를 주입하여 응답 버퍼 용량 초과 조건을 검증하기 전까지 요구사항 추적표에서 해당 검증 항목을 **미검증**으로 표시한다.

## 7. DTC 정의 (Day 5)

- DTC 형식: SAE J2012-DA 형식 04 (형식 식별자 `0x04`). 상위 2바이트는 J2012 코드, 세 번째 바이트는 고장 유형(FTB)을 나타낸다.
- 지원 상태 비트(DTCStatusAvailabilityMask): `0x7F` (bit 0~6). 경고등이 없어 bit 7(`warningIndicatorRequested`)은 지원하지 않는다.
- 고장 판정 주기: 10 ms. DTC 저장 위치: RAM (리셋 시 삭제, D6).

| DTC | 고장 정의 | 고장 판정 조건 | 디바운스 임계값 (고장 확정 기준) | 지원 상태 비트 | Freeze Frame 저장 항목 | 요구사항 ID |
|---|---|---|---|---|---|---|
| `0x96011C` (B1601-1C) | 창문 위치 센서 값 범위 초과 | 위치 값 > 100% | 카운터 +1/−1, 임계값 5 (고장 지속 시 약 50 ms) | `0x7F` | DID `0x0120` (최초·최근 기록, Day 11) | `REQ-DIAG-012` |
| `0x960219` (B1602-19) | 창문 모터 과전류 | 전류 값 > 임계값 (주입 값) | 카운터 +1/−1, 임계값 5 (고장 지속 시 약 50 ms) | `0x7F` | DID `0x0120` (최초·최근 기록, Day 11) | `REQ-DIAG-013` |
| `0xC14087` (U0140-87) | 차체 제어기(BCM) 메시지 누락 | WIN_CMD(`0x2A0`)를 150 ms 동안 수신하지 못한 경우. 최초 정상 수신 전에는 고장 판정을 수행하지 않으며, DTC 상태는 `0x50`으로 유지함. USART `b`/`B` 모의 고장 주입 기능 유지 (Day 10) | 카운터 +1/−1, 임계값 5 (실패 확정 40 ms, 통과 확정 90 ms, Day 10 실측) | `0x7F` | DID `0x0120` (최초·최근 기록, Day 11) | `REQ-DIAG-014` |
| `0xF00047` (U3000-47) | 제어기 내부 고장: Window Watchdog(WWDG) 리셋 발생 | 부팅 시 `RCC_CSR.WWDGRSTF` = 1 | 미적용 (부팅 시 1회 검사 후 최종 판정 결과를 직접 기록) | `0x7F` | 미저장 (스냅샷 함수 연결 전에 판정, Day 11) | `REQ-DIAG-019` |

### Freeze Frame 데이터 (DID `0x0120`, Day 11)

| 바이트 | 항목 | 형식 | 비고 |
|---|---|---|---|
| 0~1 | 창문 위치 | int16 ‰ | `win_t.pos_pm` |
| 2~3 | 모터 듀티 | int16 ‰ | `motor_duty()`. 브레이크 적용 중에는 0 |
| 4~5 | 엔코더 변화량 | int16 카운트 / 5 ms | 출력이 0이어도 회전 중이면 0이 아님 (Day 10 관성 회전) |
| 6 | 상태 플래그 | 비트 필드 | bit 0 위치 제어, bit 1 UART 시험 모드, bit 2 브레이크, bit 3 통신 두절, bit 4 끝단 구동 차단 |
| 7~10 | 가동 시간 | uint32 ms | `HAL_GetTick()`, 리셋 시 0부터 시작 |

- Freeze Frame은 testFailed가 0에서 1로 전환되는 시점(디바운스 확정)에 저장되므로 실제 고장 반응 시점보다 늦다. U0140-87 보드 시험에서는 두절 판정 후 45 ms 뒤에 저장되었으며, 그동안 창문이 98‰ 추가 이동했다(Day 12).
- 기록 번호 `0x01`(삭제 이후 최초 발생 기록)은 덮어쓰지 않으며, `0x02`(최근 발생 기록)는 고장이 발생할 때마다 갱신한다.
- 전압 항목은 ADC 입력 연결 여부를 확인한 후 추가한다.

- 정의 근거 및 한계:
  - **근거 수준:** SAE J2012 원문 및 DTC·FTB 목록이 수록된 J2012-DA는 유료 문서이므로 직접 확인하지 못하였다. SAE의 공식 문서 소개를 통해 확인한 범위는 DTC 형식 식별자 `0x00`과 `0x04`의 구분 및 제조사 정의 코드 범위의 존재로 한정된다. 개별 DTC 코드와 FTB의 의미는 실제 차량 정비 자료의 사용 사례를 기반으로 추정하였으며, 표준 원문과의 일치 여부는 검증하지 않았다.
  - B16xx는 J2012의 제조사 정의 범위(B1xxx)에 해당하는 학습용 코드로 지정했다. U0140은 J2012 표준 코드인 'BCM과 통신 두절'에 해당하는 것으로 알려져 있으나, 표준 원문은 확인하지 못했다.
  - FTB `1C`(회로 전압 범위 초과), `19`(회로 전류 임계값 초과), `87`(메시지 누락)은 J2012의 고장 유형 분류를 참고했으나, 원문을 확인하지 못해 적용 근거는 추정이다.
  - 디바운스 문턱값 5는 실험 전 설정한 가정이다. 오검출 및 검출 지연 측정 결과를 바탕으로 재조정하고, 결정 근거를 `decisions.md`에 기록한다.
  - 모터 정지와 같은 보호 동작은 DTC 디바운스와 분리하여 즉시 수행한다(Day 9, 10).
  - U3000-47을 리셋 원인 기록용 DTC로 지정하였다. 서로 다른 제조사의 정비 자료에서 U3000이 제어기 내부 고장에, FTB `47`이 워치독 관련 고장에 사용된 사례를 근거로 선정하였다. 코드 선정 근거와 대안은 `decisions.md`(2026-12-26 "리셋 원인 DTC 코드")에 기록하였다(SAE J2012 및 J2012-DA 원문 확인 필요).
  - 리셋 원인 DTC 역시 기존 저장 정책(D6)에 따라 RAM에 저장한다. WWDG 리셋 직후 부팅에서는 해당 DTC를 조회할 수 있으나, 이후 전원이 차단되거나 WWDG 이외의 원인으로 리셋되면 기존 고장 기록은 유지되지 않는다. 비휘발성 저장은 NVM 도입 시 검토한다.
  
## 8. 요구사항 추적표 (Day 7 초안 → Day 20 완성)

- 단위시험은 PC 호스트 환경에서 수행하는 시험(`tests/`)을 의미하며, 통합시험은 실제 CAN 버스 환경에서 수행하는 보드 시험을 의미한다. 자동 통합시험은 Tester v0.3의 시나리오 이름으로, 수동 통합시험은 해당 보드 실험의 로그 파일 이름으로 표기한다.
- 검증 결과는 각 요구사항의 검증이 수행된 일차를 기준으로 작성한다(Day 7 초안, Day 8~9 추가). 대응하는 검증 시험이 연결되지 않았거나 요구사항의 일부 조건에 대한 검증이 완료되지 않은 경우 **미검증**으로 표시한다.

| 요구사항 ID | 관련 설계 결정 | 구현 위치 | 단위시험 ID | 통합시험 ID | 검증 결과 |
|---|---|---|---|---|---|
| `REQ-DIAG-002` 세션 전환 | D8 | `uds.c` 0x10 처리 | `test_dsc_extended`, `test_dsc_back_to_default` | 자동: `dsc_default`, `dsc_extended` | 단위시험 통과, 보드 시험 31/31 PASS (Day 7) |
| `REQ-DIAG-003` S3 타임아웃 | D8 | `uds.c` S3 타이머 | `test_s3_timeout`, `test_s3_wrap`, `test_s3_not_counted_in_default` | 없음 | 단위시험 통과, **보드 미검증** (S3 만료 시점 실측 미수행) |
| `REQ-DIAG-004` TesterPresent | D8 | `uds.c` 0x3E 처리 | `test_tester_present`, `test_s3_restarted_by_tester_present` | 자동: `tester_present`, `func_tp`. 무작위 간격 요청 500회 × 2 (`day7_latency_hb_{on,off}`) | 단위시험 통과, 보드 시험 31/31 PASS, 무작위 간격 시험 1,000/1,000 정상 응답 |
| `REQ-DIAG-005` 긍정 응답 억제 | D8 | `uds.c` 공통 처리 | `test_dsc_suppressed_still_changes_session`, `test_mixed_errors` | 자동: `func_tp_suppressed` | 단위시험 통과, 보드 시험 31/31 PASS |
| `REQ-DIAG-006` NRC 판정 순서 | D8 | `uds.c` 서비스 테이블 기반 검사 | `test_single_errors`, `test_mixed_errors` | 자동: `phys_sid_unsupported` (단일 오류 조건) | 단위시험 통과, 보드에서는 단일 오류 조건만 확인. **복수 오류 조건 보드 미검증** |
| `REQ-DIAG-007` 기능 주소 NRC 억제 | D3, D8 | `uds.c` `nrc_suppressed_on_functional()` | `test_functional_suppression`, `test_rdbi_unknown_did`, `test_clear_dtc_errors` | 자동: `func_sid_unsupported`, `func_reset_soft`, `func_length_error` (억제 대상이 아닌 NRC의 반환 확인). 수동: `day6_func-addr*.txt` | 단위시험 통과, 보드 시험 31/31 PASS (시험에 포함된 NRC 조건 기준) |
| `REQ-DIAG-008` 다중 DID 조회 | D2 | `uds.c` 0x22 처리 | `test_rdbi_length`, `test_rdbi_unknown_did`, `test_rdbi_multi`, `test_rdbi_partial` | 자동: `rdbi_multi_cf` (49 B, CF 7개) | 단위시험 통과, 보드 시험 31/31 PASS. TXFP=0 결함 재현 빌드에서 5/5 FAIL을 기록하여 회귀 시험의 결함 검출 능력을 확인함. NRC `0x14` 반환 조건은 **미검증** (6절 참고). |
| `REQ-DIAG-009` VIN | — | `did.c` DID 테이블, `uds.c` 0x22 처리 | `test_rdbi_vin` | 자동: `rdbi_vin`, `rdbi_multi_cf` | 단위시험 통과, 보드 시험 31/31 PASS |
| `REQ-DIAG-010` SW 버전 | — | `did.c` DID 테이블, `uds.c` 0x22 처리 | `test_rdbi_sw_version` | 자동: `rdbi_multi_cf` (DID F195 포함) | 단위시험 통과, 보드 시험 31/31 PASS (다중 DID 조회를 통해 검증, 단독 조회 시나리오 없음) |
| `REQ-DIAG-011` 창문 위치 조회 세션 조건 | D8 | `did.c` DID 테이블, `uds.c` 0x22 처리 | `test_rdbi_window_pos_session` | 자동: `rdbi_pos_default`, `rdbi_pos_extended`, `session_after_reset` | 단위시험 통과, 보드 시험 31/31 PASS |
| `REQ-DIAG-012` B1601-1C | D6, D7, D9 | `dtc.c`, `fault.c` | `test_persistent_fault`, `test_transient_filtered`, `test_jump_up`, `test_heal_hysteresis`, `test_operation_cycle`, `test_cycle_fault_persists`, `test_fdc`, `test_period`, `test_persistent_latency`, `test_transient_20` | 수동: `day5_dtc-transient_deb5.txt`, `day5_dtc-latency_deb5.txt`, `day5_dtc-nodebounce.txt`, `day5_dtc-cycle.txt`, `day6_dtc-cycle-reset.txt` | 단위시험 통과, 수동 보드 시험 수행. **4절에 대응 요구사항 미정의** |
| `REQ-DIAG-013` B1602-19 | D6, D7, D9 | `dtc.c`, `fault.c` | `test_init_status`(DTC 코드), `test_clear_and_reoccur`(등록·삭제·재등록), `test_reoccur_after_clear`(삭제 후 재등록 40 ms) | 수동: `day5_dtc-clear-reoccur.txt`(삭제 직후 상태 바이트 `0x50` 및 통과 판정 이후 FDC −25 관찰) | 단위시험 통과. 보드에서는 DTC 삭제 및 통과 판정 동작만 확인. **고장 주입에 따른 DTC 등록은 보드 미검증** |
| `REQ-DIAG-014` U0140-87 | D6, D7, D9, D13 | `dtc.c`, `fault.c`(`fault_set_monitor()`, 미판정 상태 −1), `wincom.c`(`wincom_poll()`, `wincom_dtc_result()`), `tasks.c`(`fault_step()`) | `test_init_status`, `test_fdc`, `test_cycle_and_off`, `test_monitor`(미판정 상태 유지·5회 실패 판정 후 확정·10회 통과 판정 후 해제), `test_timeout_edge`, `test_boot_baseline` | 수동 검증: Day 10 실험 ②·②-b·③ (`day10_stop_uart.txt`, `day10_brake_uart.txt`, `day10_dtc_uart.txt`, `day10_dtc.txt`) | 단위시험 통과. 보드 시험: 통신 두절 판정부터 testFailed 설정까지 40 ms(14/14), `19 02 08` 응답에서 통신 두절 중 `0x2F` 및 복구 후 `0x2E` 확인(각 3/3), testFailed 해제까지 90 ms(3/3), 부팅 직후 오검출 0회(하트비트 78개). CAN 케이블 물리적 분리에 대해서는 **보드 미검증**(Day 19 검증 예정) |
| `REQ-DIAG-015` DTC 개수 조회 | D6 | `uds.c`의 `0x19` 서비스 처리 로직 | `test_rdtc_count`, `test_rdtc_format` | 자동: `dtc_after_reset` (`19 01 09` → 0건), `dtc_untested` (`19 01 50` → `--bcm off` 1건, `on` 0건) | 단위시험 통과. 자동 보드 시험 27/27 통과 (bcm_sim 끔·켬, Day 12, D-135). 1건 이상 조회 조건도 보드에서 확인 |
| `REQ-DIAG-016` DTC 목록 조회 | D6 | `uds.c`의 `0x19` 서비스 처리 로직 | `test_rdtc_list`, `test_rdtc_format` | 수동: Day 5 보드 시험(`19 02 09` → `59 02 7F 96 01 1C 2E`, 삭제 직후 `19 02 FF` 요청에 대한 세 DTC의 상태 바이트 `0x50` 확인; `day5_dtc-clear-reoccur.txt`, `day5_dtc-cycle.txt`) | 단위시험 통과, 수동 보드 시험을 통해 DTC 목록 조회 동작 확인. **자동 보드 시험 시나리오 미구현** |
| `REQ-DIAG-017` DTC 삭제 | D6, D7 | `uds.c` 0x14 처리, `dtc.c` | `test_clear_dtc`, `test_clear_dtc_errors`, `test_clear_and_reoccur`, `test_reoccur_after_clear` | 자동: `clear_dtc`. 수동: `day5_dtc-clear-reoccur.txt` | 단위시험 통과, 보드 시험 31/31 PASS. 오류 NRC(`0x13` / `0x31`) **보드 미검증** |
| `REQ-DIAG-018` ECUReset | D6 | `uds.c` `svc_ecu_reset`, `diag.c`, `main.c` `diag_reset_hook`, `can_drv.c` | `test_ecu_reset`, `test_ecu_reset_suppressed`, `test_ecu_reset_errors`, `test_ecu_reset_functional` | 자동: `ecu_reset`, `ecu_reset_soft`, `ecu_reset_length`, `ecu_reset_suppressed`, `func_reset`, `session_after_reset`. 수동: `day6_ecu-reset*.txt` | 단위시험 통과, 보드 시험 31/31 PASS, ECU 리셋 93/93회 `tx_done=1` 확인. 100 ms 송신 완료 대기 타임아웃 경로(`tx_done=0`) **미검증** |
| `REQ-DIAG-019` 리셋 원인 DTC | D6 | `dtc.c`의 `dtc_report_final()`, `main.c`(부팅 시 리셋 원인 기록), `fault.c`(주기 고장 판정 대상에서 제외) | `test_report_final`, `test_init_status` | 수동: Day 8 실험 ⑤ (WWDG 리셋 이후 `0x2F` 3/3, 정상 부팅 이후 `0x00` 3/3, DTC 삭제 이후 `0x50` 2/2) | 단위시험 통과(`test_dtc` 50/50), 보드 수동 시험 완료. 현재 WWDG 리셋 재현은 UART 시험 명령을 통한 고장 주입 방식으로 수행하므로 **자동 시험 미구현** |
| `REQ-DIAG-020` 자원 여유량 DID | — | `did.c`, `tasks.c`의 `update_resource_did()` | `test_rdbi_resources` | 수동: Day 8 실험 ③ (하트비트 출력값과 일치 3/3, 기본 세션 NRC `0x31` 반환 확인) | 단위시험 통과, 보드 수동 시험 완료 |
| `REQ-DIAG-021` 자가 점검 결과 DID | D19 | `selftest.c`, `did.c`의 `did_set_selftest()`, `main.c`(부팅 시 자가 점검) | `test_rdbi_selftest` | 수동: Day 8 실험 ⑦ (`day8_selfcheck_pi.txt` ⑦-0 기본 세션 NRC `0x31`, ⑦-1 확장 세션 응답이 부팅 기록과 일치), `day8_selfcheck_board.txt`(보드·PC CRC 7/7 일치) | 단위시험 통과, 보드 수동 시험 완료. RAM 시험 FAIL 경로 및 Flash 손상 검출은 **보드 미검증**(고장 주입 Day 15) |
| `REQ-WIN-001` 위치 제어 정착 | D18, D5 | `win.c`의 `win_step()`, `pid.c`, `tasks.c`의 `MotorTask()` | `test_pid_p`, `test_win_modes`, `test_deadband` | 수동: Day 9 실험 ③ 재측정 (`day9_track2.txt`, 0/25/50/75/100% 스텝 8회) | 단위시험 통과, 보드 시험 8/8 정착(오차 0~4‰, D-101 이후). D-100에서는 전체 스텝 중 1회 미정착(+13‰) |
| `REQ-WIN-002` 끝 위치 제한 | D18 | `win.c`의 `win_step()`(목표 범위 제한, 끝 위치 초과 방향 출력 차단, 끝 근처 감속) | `test_win_limits`, `test_end_cap` | 수동: Day 9 실험 ④ (`day9_track.txt`, `day9_track2.txt`, 0↔100% 스텝) | 단위시험 통과. **보드 시험 미달**: 관성으로 인해 목표 위치를 최대 18‰ 초과(Day 9). Day 13 재측정 21회에서도 최대 위치가 목표 위치를 15~18‰ 초과. 속도 기반 제어는 미적용 상태로 후속 과제에 이월 |
| `REQ-WIN-003` 출력 듀티 상한 | D18 | `motor.h`의 `motor_clamp()`, `motor_duty_to_ccr()` | `test_clamp`, `test_slow_decay` | 수동: Day 9 실험 ①·② (`day9_motor_open.txt`, `day9_step.txt`, 최대 출력 800‰) | 단위시험 통과, 보드 시험에서 출력 상한 초과 없음 |
| `REQ-WIN-004` 끼임 시 역회전 | D-140~145 | `pinch.c`의 `pinch_step()`·`pinch_reverse_target()`, `tasks.c`의 `MotorTask()`(감지한 제어 주기 내 역회전), `wc_send_sts()`(PINCH 플래그 설정) | `test_stall_trips_after_debounce`, `test_blank_at_start`, `test_brief_dip_no_trip`, `test_threshold_boundary`, `test_opening_and_low_duty_ignored`, `test_end_zone_ignored`, `test_reverse_target`, `test_normal_close_no_trip` | 수동: Day 13 실험 ② (`day13_pinch_board.txt`, `day13_pinch2_board.txt`) | 단위시험 22 checks 통과. 보드 시험: 천을 이용한 끼임 모사 시험 6/6회 역회전 성공, 반응 시간 중앙값 65 ms, 정상 닫힘 시험 1/21회 오감지 발생. 점진적인 끼임 상황 1회에서 반응 시간 515 ms 기록 (데모 수준) |
| `REQ-WIN-005` CAN 목표 위치 명령 | D18 | `wincom.c`(`wincom_rx()`), `can_drv.c`(필터 뱅크 2, `0x2A0` → FIFO0), `tasks.c`(`wc_on_frame()`, `wc_send_sts()`) | `test_boot_baseline`, `test_repeat_ignored`, `test_bad_frames`, `test_build_sts` | 수동 검증: Day 10 실험 ① (`day10_cmd.txt`, `day10_cmd_uart.txt`, `day10_cmd_bcm.txt`) | 단위시험 통과(`test_wincom` 32개 검증 항목). 보드 시험: 목표 위치 정착 오차 1~4‰(10/10), 부팅 후 최초 수신 프레임에 대한 명령 미실행 확인 |
| `REQ-SAFE-001` 리셋 후 출력 0 | D19 | `motor.c`의 `motor_init()`, `win.c`(`WIN_OFF` → 0), `tasks.c`(motorTask 생존 감시, `WDG_MISS_MOTOR`) | `test_zero`, `test_win_modes` | 수동: Day 9 실험 ⑤ (`day9_wdg_motor.txt`, 구동 중 WWDG 리셋 3회) | 단위시험 통과, 보드 시험 3/3 재구동 없음. 리셋 중 관성 회전(약 1바퀴)은 별도 한계로 기록. `motorTask` 단독 정지에 따른 리셋은 **보드 미검증** |
| `REQ-SAFE-002` 통신 두절 시 정지 | D13 | `wincom.c`(`wincom_poll()`, 150 ms), `tasks.c`(`MotorTask()` 통신 두절 판정·브레이크 상태 유지), `motor.c`(`motor_brake()`) | `test_timeout_edge`, `test_rx_after_now`, `test_tick_wrap`, `test_recover_needs_new_req`, `test_brake` | 수동 검증: Day 10 실험 ②·②-b (`day10_stop*.txt`, `day10_brake*.txt`) | 단위시험 통과. 보드 시험: 마지막 메시지 수신부터 브레이크 상태 전환까지 150~153 ms(11/11), 브레이크 적용 후 추가 이동량 307~336카운트(6/6, 400카운트 이하), 동일한 req_id 수신에 따른 재구동 0회(11회 시험) |
| `REQ-SAFE-003` 고장별 기능 제한 | D-148~151 | `failsafe.c`의 `fs_step()`, `fs_apply()` | `test_init_normal`, `test_warning_hold`, `test_safe_stop_needs_new_req`, `test_pinch_degrade`, `test_fault_priority_and_exit`, `test_tick_wrap` | 미연결 | 단위시험 통과, 펌웨어 미포함 |
| `REQ-DIAG-022` SecurityAccess | D12 | `security.c` (`sec_request_seed()`, `sec_send_key()`, `sec_lock()`), `uds.c` (`svc_security_access()`, 재잠금 처리), `diag.c` (`diag_set_hooks()`), `rng_hw.c` | `test_security` (43 checks), `test_sa_session`, `test_sa_boot_delay`, `test_sa_length`, `test_sa_wrong_keys`, `test_relock`, `test_no_hooks` | 자동: `sa_default` / 수동: `logs/day12_h5.txt`, `day12_h11.txt` (Seed 100개 고유), `day12_zero.txt` (보안 해제 `67 02`) | 단위시험 및 보드 검증 완료. 잘못된 Key 3회 입력과 지연 처리(`0x36`·`0x37`)는 **보드 미검증**. RNG Seed 오류로 유휴 상태 이후 첫 요청에서 `0x22` 반환 (#R) |
| `REQ-DIAG-023` 원점 설정 루틴 | D12, D18 | `uds.c` (`svc_routine_control()`, 판정 3단계), `tasks.c` (`diag_zero_pos()`, `s_mot_dcnt`, D-134) | `test_sa_unlock_and_routine`, `test_routine_nrc`, `test_relock` | 자동: `rc_default`, `rc_locked` / 수동: `logs/day12_zero.txt` (정지 상태 `71`, 이동 중 30/30 `0x22`) | 단위시험 및 보드 검증 완료. 원점 설정 후 실제 카운트가 0이 되는지 확인하는 시험과 경쟁 상태 재현은 **보드 미검증** |
| `REQ-DIAG-024` Freeze Frame | D6, D13 | `dtc.c` (`snap_capture()`, `dtc_snapshot()`, `dtc_set_snapshot_fn()`), `uds.c` (`read_dtc_snapshot()`), `tasks.c` (`dtc_snap_fill()`) | `test_snap_first_last`, `test_snap_clear`, `test_snap_cycle_keeps`, `test_snap_final`, `test_snap_bad_args`, `test_rdtc_snapshot`, `test_rdtc_snapshot_nrc` | 자동: `rdtc_snap_none`, `rdtc_snap_bad_dtc` / 수동: `logs/day12_ff.txt` (이동 중 통신 두절, 기록 01·02, 위치 712‰, 플래그 0x0C) | 단위시험 및 보드 검증 완료. 동일 고장 재발 시 최근 기록 갱신 동작은 **보드 미검증** |
| `REQ-DIAG-025` FDC 조회 | D-146, D-147 | `uds.c`의 `read_dtc_fdc()`, `dtc.c`의 `dtc_fdc()` | `test_rdtc_fdc` | 보드 미시험 | 단위시험 통과. U0140-87은 두절 전 FDC가 양수가 되지 않음(D-147) |

### 추적표를 통해 확인한 요구사항 및 검증 공백 (Day 7)

| 구분 | 내용 | 조치 계획 |
|---|---|---|
| ISO-TP 요구사항 정의 누락 | `isotp.c` 구현, `test_isotp.c`의 25개 시험 및 Day 6 STmin·TXFP 보드 실험에 대응하는 요구사항 ID가 정의되지 않음 | 기존 요구사항 ID와의 중복 여부를 확인한 후 ISO-TP 송수신, STmin, FC 및 SN 오류 처리에 대한 요구사항을 4절에 정의 |
| DTC 요구사항 정의 누락 | `REQ-DIAG-012~014`는 7절 DTC 테이블에만 정의되어 있으며, 4절에 대응하는 요구사항 문장이 존재하지 않음 | 4절에 고장 판정 조건, 디바운스 및 DTC 상태 비트 처리에 대한 요구사항을 정의 |
| 보드 시험 미수행 | `REQ-DIAG-003`(S3 타이머 만료), `REQ-DIAG-013`(고장 주입에 따른 DTC 등록). `REQ-DIAG-014`는 Day 10에서 실제 통신 감시를 통한 보드 검증 완료 | Tester에 S3 타이머 만료 검증 시나리오 추가(대기 시간 약 5.1 s), B1602-19에 대한 고장 주입 명령 실행 후 DTC 등록 여부를 검증하는 보드 시험 수행 |
| 부분 검증 | `REQ-DIAG-006`(복수 오류 조건), `REQ-DIAG-008`(NRC `0x14`), `REQ-DIAG-017`(오류 NRC), `REQ-DIAG-018`(`tx_done=0` 경로) | Day 20 이전까지 대응 시험 시나리오를 추가하거나 미검증 사유 및 검증 제약 사항을 기록 |
| 검증 근거 연결 미확인 | `REQ-DIAG-015`의 자동 시험에서 사용하는 0x19 하위 기능 및 `REQ-DIAG-016`의 수동 보드 시험 로그 연결 여부 미확인 | Tester 시나리오의 요청·응답 데이터와 기존 보드 실험 로그를 대조하여 요구사항별 검증 근거를 명확히 연결 |
| 자동 시험 미구현 | `REQ-DIAG-012`·`016`은 수동 보드 시험으로만 검증하였으며, `015`는 DTC 조회 결과가 0건인 조건만 자동 검증 | USART 기반 고장 주입 기능을 Tester와 연계하여(D9), 고장 주입부터 DTC 등록 및 `19 01`/`19 02`를 통한 개수·목록 조회까지의 검증 과정 자동화 |

## 9. 파워 윈도우 기능 요구사항 (Day 9~)

| 요구사항 ID | 요구사항 | 정의 근거 | 검증 결과 | 일정 |
|---|---|---|---|---|
| `REQ-WIN-001` | ECU는 열림 0~100%의 목표 위치를 수신하면 창문을 해당 위치로 이동시키고, 정착 오차는 전체 이동 범위의 ±1% 이내여야 한다. | D18 | 달성: D-101 이후 8/8, 오차 0~4‰ (Day 9 실험 ③) | Day 9 |
| `REQ-WIN-002` | 창문 위치는 0%와 100%(소프트웨어 한계값)를 초과하지 않아야 하며, 한계에 도달하면 모터 출력을 0으로 설정해야 한다. | D18 | **미달**: 전체 스텝에서 목표 위치를 최대 18‰ 초과 (Day 9 실험 ④). Day 13 재측정 21회에서도 최대 위치가 목표 위치를 15~18‰ 초과. 속도 기반 제어는 후속 과제로 이월 | Day 9 → 13 |
| `REQ-WIN-003` | 모터 출력 듀티는 80%를 초과하지 않아야 한다. | 모터 정격 7.4 V, 완충 시 전원 전압 상승 | 달성: `test_motor` 상한 시험 통과, 실험 중 최대 800‰ | Day 9 |
| `REQ-WIN-004` | 닫힘 방향 이동 중 끼임이 감지되면 모터를 정지한 후 열림 방향으로 역회전해야 한다. (데모 수준, 법규 시험 조건 미적용) | FMVSS 118 S5 개념 참고 | **부분 달성(데모 수준)**: 천을 이용한 끼임 모사 시험 6/6회 역회전 성공, 반응 시간 중앙값 65 ms, 정상 닫힘 시험 1/21회 오감지 발생. 점진적인 끼임 상황에서는 감지 지연 확인(D-145) | Day 13 |
| `REQ-WIN-005` | ECU는 CAN 제어 명령을 통해 목표 위치를 수신할 수 있어야 한다. | D18 | 달성: 목표 위치 정착 오차 1~4‰ (10/10, Day 10 실험 ①) | Day 10 |
| `REQ-SAFE-001` | ECU 리셋 이후 유효한 새 명령을 수신하기 전까지 모터 출력을 0으로 유지해야 한다. | Day 8 Safety Mechanism 표 | 달성: WWDG 리셋 3/3, 재부팅 후 재구동 없음 (Day 9 실험 ⑤). 리셋 중 관성 회전 약 1바퀴는 별도 한계로 기록 | Day 9 |
| `REQ-SAFE-002` | WIN_CMD를 150 ms 동안 수신하지 못한 경우, 160 ms 이내에 모터를 브레이크 상태로 전환해야 하며, 전환 후 추가 이동량은 400카운트(약 180‰) 이하여야 한다. 기존 req_id와 다른 새로운 명령을 수신하기 전까지 재구동하지 않아야 한다. | D13, FTTI 개념(감지 시간 + 반응 시간) | 달성(D-117 이후): 브레이크 전환 시간 150~153 ms(11/11), 전환 후 추가 이동량 307~336카운트(6/6), 재구동 0회(11회 시험). 기존 요구사항("출력 0")으로는 관성 회전에 따른 추가 이동량 2,796~2,821카운트를 검증 기준에서 식별할 수 없어 요구사항 문구 변경(Day 10 실험 ②) | Day 10 |
| `REQ-SAFE-003` | ECU는 고장 유형에 따라 기능을 제한해야 한다. 통신 두절·위치 센서·모터 고장 시 출력을 0으로 하고 원인 해소 후 새 명령이 있어야 재구동하며, 반복 끼임 시 같은 운전 사이클 동안 닫힘을 금지해야 한다. | Day 13 | **부분**: PC 단위시험 35 checks, MotorTask 미연결 (D-151) | Day 13 → 이월 |

- Vehicle HAL(`vhal_get/vhal_set`)은 속성 ID 기반의 학습용 인터페이스이며, Android VHAL이나 COVESA VSS 등 특정 규격을 구현한 것은 아니다.
- 통신 두절 시 대응 동작은 Day 10에서 `REQ-SAFE-002`로 정의하였다. 추가 이동량의 허용 기준인 400카운트는 무부하 조건에서 측정한 최대값(336카운트)에 여유를 반영한 값이며, 실제 창문 부하 조건에서는 재산정해야 한다.

### 협조 제어 메시지 (Day 10)

| ID | 방향 | 주기 | 바이트 | 내용 |
|---|---|---|---|---|
| `0x2A0` WIN_CMD | BCM → ECU | 50 ms | 0 | 제어 모드 (0 = 정지, 1 = 위치 제어) |
| | | | 1~2 | 목표 위치 ‰ (0~1000, 리틀 엔디언). 허용 범위를 벗어난 프레임은 무시 |
| | | | 3 | req_id (새로운 명령에 대해서만 1 증가). 동일한 req_id를 반복 수신한 경우 명령을 재실행하지 않음 |
| | | | 4 | 하위 4비트 alive counter |
| `0x2A1` WIN_STS | ECU → BCM | 50 ms | 0 | 현재 제어 모드 (0 = 정지, 1 = 위치 제어, 0x80 = UART 시험 모드) |
| | | | 1~2 | 현재 위치 ‰ |
| | | | 3 | 상태 플래그: bit 0 = 끝단 구동 차단, bit 1 = 통신 두절, bit 2 = 재구동 대기, bit 3 = 끼임 감지에 따른 역회전 (새로운 명령을 수신할 때까지 유지, Day 13) |
| | | | 4 | 마지막으로 실행한 명령의 req_id |
| | | | 5 | 하위 4비트 alive counter |

- 부팅 후 최초로 수신한 WIN_CMD는 실행하지 않으며, req_id의 기준값으로만 사용한다(`REQ-SAFE-001`과 동일한 원칙 적용).
- 두 메시지의 CAN ID는 진단 ID(`0x7E0`/`0x7E8`)보다 작은 값으로 설정하여 버스 중재 시 우선순위를 확보한다.
- 수신 경로는 진단 메시지와 동일한 FIFO0을 사용한다(분리 전 구조). FIFO 분리에 따른 효과는 Day 19에서 측정한다.