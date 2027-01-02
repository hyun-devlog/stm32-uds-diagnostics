# 리눅스 커널 ISO-TP와 직접 구현한 ISO-TP 비교

- 날짜: 2027-01-02
- 이슈: #28

## FC 송신이 실패하면 커널은 재시도하나?

- 읽기 전 예상: FC 재전송
- 매뉴얼의 답 (내 말로): 재시도하지 않는다. 송신에 실패하면 로그를 한 번 기록하고, 1초의 수신 타이머를 시작한 뒤 후속 프레임의 수신을 기다린다.
- 문서, 절 제목, 쪽: `raspberrypi/linux`, `rpi-6.12.y` 브랜치, `net/can/isotp.c`, `isotp_send_fc()`, 331~346행
- 코드 위치와 실험 결과: 직접 구현한 `firmware/Core/Src/app/isotp.c`의 FC 송신 로직과 비교 (개발 단계의 `look_isotp` 실험 결과 기록 예정)
- 상태: 확인

## CF 대기 시간이 끝나면 사용자 프로그램은 어떤 오류를 받나?

- 읽기 전 예상: 타임아웃 오류
- 매뉴얼의 답 (내 말로): 사용자 프로그램에 `ETIMEDOUT` 오류가 전달된다. Python 소켓에서는 `recv()` 호출 시 `OSError` 계열의 예외로 나타난다.
- 문서, 절 제목, 쪽: `raspberrypi/linux`, `rpi-6.12.y` 브랜치, `net/can/isotp.c`, `isotp_rx_timer_handler()`, 264~283행
- 코드 위치와 실험 결과: 직접 구현한 ISO-TP 모듈에서는 `err_timeout_cr` 카운터가 증가한다 (`firmware/Core/Src/app/isotp.c`).
- 상태: 확인

## 다음 CF는 무엇을 계기로 전송되나?

- 읽기 전 예상: 이전 CF의 송신 완료를 확인한 뒤 다음 CF 전송
- 매뉴얼의 답 (내 말로): 이전에 송신한 CF의 에코(Echo)를 수신하면 다음 CF의 전송을 진행한다. `STmin`이 0이면 즉시 전송하고, 0이 아니면 타이머를 통해 `STmin`만큼 대기한 뒤 전송한다.
- 문서, 절 제목, 쪽: `raspberrypi/linux`, `rpi-6.12.y` 브랜치, `net/can/isotp.c`, `isotp_rcv_echo()`, 968행부터
- 코드 위치와 실험 결과: 직접 구현한 ISO-TP 모듈에서는 에코 수신을 기다리지 않고, 송신 메일박스의 가용 여부와 `STmin` 충족 여부를 기준으로 다음 CF의 전송 시점을 결정한다 (`firmware/Core/Src/app/isotp.c`).
- 상태: 확인