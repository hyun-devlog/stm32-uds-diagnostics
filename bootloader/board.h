#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>

void board_init(void); /* 클럭, UART, CAN */
void board_print(const char* fmt, ...);

int flash_erase_sector(uint32_t sector);
int flash_write(uint32_t addr, const uint8_t* d, uint32_t n);
int boot_app_looks_ok(void);
void boot_jump(void);

#endif