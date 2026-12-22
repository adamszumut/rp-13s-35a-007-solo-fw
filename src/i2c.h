/* i2c.h — I2C1 register-szintu driver (PB6=SCL, PB7=SDA, AF1, 100 kHz @ 8 MHz).
 * A bq76940 + (nem hasznalt) LIS3DH busza. Egy regiszter = 1 bajt olvasas
 * (a bq-klon CRC-s valtozata a tobb-bajtos blokkolvasast elrontja -> egyesevel). */
#ifndef I2C_H
#define I2C_H
#include <stdint.h>

void i2c_init(void);
int  i2c_tx(uint8_t addr7, const uint8_t *d, int n);     /* 0=OK, -1=NACK/timeout */
int  i2c_rx_reg(uint8_t addr7, uint8_t reg, uint8_t *v); /* ismetelt start, 1 bajt */

#endif
