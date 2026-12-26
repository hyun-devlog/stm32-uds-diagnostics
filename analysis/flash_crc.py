#!/usr/bin/env python3
"""STM32F4 하드웨어 CRC와 같은 방식으로 펌웨어 이미지 CRC 계산 (Day 8, D-89)

STM32F4 CRC 장치: 다항식 0x04C11DB7, 초기값 0xFFFFFFFF, 32비트 워드를 MSB부터 처리,
반사·최종 XOR 없음(CRC-32/MPEG-2). Flash의 워드는 리틀 엔디언으로 읽힌다.

    arm-none-eabi-objcopy -O binary firmware/build/Debug/firmware.elf build_test/firmware.bin
    python3 analysis/flash_crc.py build_test/firmware.bin
"""
import sys


def crc32_stm32(data: bytes) -> int:
    crc = 0xFFFFFFFF
    for off in range(0, len(data) - len(data) % 4, 4):
        crc ^= int.from_bytes(data[off:off + 4], "little")
        for _ in range(32):
            crc = ((crc << 1) ^ 0x04C11DB7) if crc & 0x80000000 else (crc << 1)
            crc &= 0xFFFFFFFF
    return crc


def main():
    data = open(sys.argv[1], "rb").read()
    n = len(data) - len(data) % 4
    print(f"len={n} crc={crc32_stm32(data):08X}")


if __name__ == "__main__":
    main()