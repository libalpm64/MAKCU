#pragma once
/*
 * W5500 encrypted‑UDP server – public API
 */

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- user‑tweakables --------------------------------------------------- */
#ifndef W5500_DEFAULT_UDP_PORT
#define W5500_DEFAULT_UDP_PORT    1337
#endif

#ifndef W5500_SPI_CLOCK_MHZ       
#define W5500_SPI_CLOCK_MHZ       40 
#endif
/* ----------------------------------------------------------------------- */

esp_err_t w5500_start(void);   
void      w5500_stop(void);  

#ifdef __cplusplus
}
#endif
