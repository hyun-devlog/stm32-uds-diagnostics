#ifndef HW_RNG_H
#define HW_RNG_H

#include <stdint.h>

void hw_rng_init(void);
uint32_t hw_rng_get(void); /* 실패하면 0 */
int hw_rng_failed(void);   /* 마지막 hw_rng_get()이 실패했으면 1 */

#endif