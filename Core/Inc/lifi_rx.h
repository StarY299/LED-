#ifndef LIFI_RX_H
#define LIFI_RX_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

/* 用户配置区 */
#ifndef LIFI_PORT
#define LIFI_PORT        GPIOA
#endif
#ifndef LIFI_PIN
#define LIFI_PIN         GPIO_PIN_0
#endif

/* 发送端配置（闭环测试用）：正向驱动 LED，阳极接 IO，阴极接 GND，须串 220~470R */
#ifndef LIFI_TX_PORT
#define LIFI_TX_PORT     GPIOA
#endif
#ifndef LIFI_TX_PIN
#define LIFI_TX_PIN      GPIO_PIN_1
#endif

#ifndef LIFI_CHARGE_US
#define LIFI_CHARGE_US   5
#endif
#ifndef LIFI_TIMEOUT_US
/* Must stay < BIT_US/2. At 300 baud BIT_US=3333, half-bit=1666, so a dark
   sample clamps at 1300 and still ends before the next bit. */
#define LIFI_TIMEOUT_US  1300
#endif

/* Fixed threshold for the present bench setup (dark ~9000 us, light ~700 us).
   Adjust after measuring the actual receiver LED and ambient light. */
#ifndef LIFI_FIXED_THRESHOLD_US
#define LIFI_FIXED_THRESHOLD_US  3000
#endif

/* Bench baud. Stepped 5 -> 10 -> 20 -> 50 -> 100 -> 200 -> 400 -> 300.
   400 was marginal (memory effect pushed contaminated dark under threshold);
   300 keeps speed up while restoring dark margin (see lifi_update_threshold).
   If 300 still errors, fall back to 200 (proven clean). */
#ifndef LIFI_BAUD
#define LIFI_BAUD        300
#endif
#define LIFI_BIT_US      (1000000UL / LIFI_BAUD)

/* API */
void     lifi_rx_init(void);
uint16_t lifi_sample_us(void);
uint8_t  lifi_read_bit(void);
int      lifi_read_byte(uint8_t *out, uint32_t timeout_ms);
uint16_t lifi_get_dark_baseline(void);
void     lifi_calibrate_dark(void);
uint16_t lifi_get_light_baseline(void);
uint16_t lifi_calibrate_light(void);
void     lifi_update_threshold(void);
uint16_t lifi_get_threshold(void);

/* 发送端 API（闭环测试） */
void     lifi_tx_init(void);
void     lifi_tx_set(uint8_t on);
void     lifi_tx_byte(uint8_t b);
uint8_t  lifi_tx_rx_loopback(uint8_t b);   /* 边发边收，返回收到的字节 */
uint8_t  lifi_tx_rx_frame(uint8_t b);      /* 起始位同步：收端检测到亮锁定 t0，按绝对时刻采数据位 */
uint16_t lifi_get_frame_bit_us(uint8_t i); /* 上一帧第 i 位(0..7)放电时间，诊断用 */

#endif
