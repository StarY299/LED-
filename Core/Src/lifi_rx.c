#include "lifi_rx.h"

#define LIFI_US_TO_CYC(us)  ((uint32_t)(us) * (SystemCoreClock / 1000000UL))

static GPIO_InitTypeDef cfg_out, cfg_in, cfg_tx;
static uint16_t         dark_baseline_us;
static uint16_t         light_baseline_us;
static uint16_t         threshold_us;
static uint16_t         frame_bit_us[8];   /* 上一帧 8 个 bit 的放电时间，供诊断 */

/* Enable the clock for a configured GPIO port.  The original code only
   enabled GPIOA, which made changing LIFI_PORT/LIFI_TX_PORT unsafe. */
static void lifi_enable_gpio_clock(GPIO_TypeDef *port)
{
    if (port == GPIOA) __HAL_RCC_GPIOA_CLK_ENABLE();
    else if (port == GPIOB) __HAL_RCC_GPIOB_CLK_ENABLE();
    else if (port == GPIOC) __HAL_RCC_GPIOC_CLK_ENABLE();
    else if (port == GPIOD) __HAL_RCC_GPIOD_CLK_ENABLE();
    else if (port == GPIOE) __HAL_RCC_GPIOE_CLK_ENABLE();
    else if (port == GPIOF) __HAL_RCC_GPIOF_CLK_ENABLE();
    else if (port == GPIOG) __HAL_RCC_GPIOG_CLK_ENABLE();
    else if (port == GPIOH) __HAL_RCC_GPIOH_CLK_ENABLE();
}

/* F407 DWT初始化，不需要DBGMCU时钟 */
static void dwt_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static inline void lifi_delay_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t cycles = LIFI_US_TO_CYC(us);
    while ((DWT->CYCCNT - start) < cycles)
    {
        __NOP();
    }
}

void lifi_rx_init(void)
{
    dwt_init();

    lifi_enable_gpio_clock(LIFI_PORT);

    cfg_out.Pin   = LIFI_PIN;
    cfg_out.Mode  = GPIO_MODE_OUTPUT_PP;
    cfg_out.Pull  = GPIO_NOPULL;
    cfg_out.Speed = GPIO_SPEED_FREQ_HIGH;

    cfg_in.Pin    = LIFI_PIN;
    cfg_in.Mode   = GPIO_MODE_INPUT;
    cfg_in.Pull   = GPIO_NOPULL;

    HAL_GPIO_Init(LIFI_PORT, &cfg_in);
    dark_baseline_us  = LIFI_TIMEOUT_US;
    light_baseline_us = 0;
    threshold_us      = LIFI_FIXED_THRESHOLD_US;   /* 固定阈值，开机不再标定 */
}

void lifi_tx_init(void)
{
    lifi_enable_gpio_clock(LIFI_TX_PORT);

    cfg_tx.Pin   = LIFI_TX_PIN;
    cfg_tx.Mode  = GPIO_MODE_OUTPUT_PP;
    cfg_tx.Pull  = GPIO_NOPULL;
    cfg_tx.Speed = GPIO_SPEED_FREQ_HIGH;

    HAL_GPIO_Init(LIFI_TX_PORT, &cfg_tx);
    HAL_GPIO_WritePin(LIFI_TX_PORT, LIFI_TX_PIN, GPIO_PIN_RESET); /* 空闲=暗 */
}

void lifi_tx_set(uint8_t on)
{
    HAL_GPIO_WritePin(LIFI_TX_PORT, LIFI_TX_PIN,
                      on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/**
 * @brief 闭环回环测试：逐位边发边收。
 *        每发一个 bit，等半拍到 bit 中心采样 RX，拼回一字节。
 * @retval 收到的字节（若光路/阈值正常应等于 b）
 */
uint8_t lifi_tx_rx_loopback(uint8_t b)
{
    uint8_t rx = 0;

    /* 起始位：亮 1 拍，结束时即 bit0 边界 */
    lifi_tx_set(1);
    lifi_delay_us(LIFI_BIT_US);

    for (uint8_t i = 0; i < 8; i++)
    {
        uint8_t bit = (b >> i) & 1u;
        lifi_tx_set(bit);                        /* bit 边界即设 TX 值 */
        lifi_delay_us(LIFI_BIT_US / 2);          /* 到 bit 中心 */
        if (lifi_read_bit())                     /* 中心采样 RX */
            rx |= (1u << i);
        lifi_delay_us(LIFI_BIT_US / 2);          /* 补足到 bit 结束 */
    }

    /* 停止位：暗 */
    lifi_tx_set(0);
    lifi_delay_us(LIFI_BIT_US);

    return rx;
}

/**
 * @brief 带起始位同步的闭环测试（真实接收逻辑）。
 *        发端：空闲(暗)2拍 → 起始位(亮) → 8数据位 → 停止位(暗)。
 *        收端：轮询读到"亮"才锁定 t0，数据位按 t0 的绝对时刻在 bit 中心采样，
 *              同 lifi_read_byte 的同步方式。
 * @retval 收到的字节（光路/阈值正常时应等于 b）
 */
uint8_t lifi_tx_rx_frame(uint8_t b)
{
    uint8_t rx = 0;

    /* 1) 空闲 2 拍（暗），保证接收端处于"等起始位"状态 */
    lifi_tx_set(0);
    lifi_delay_us(LIFI_BIT_US * 2);

    /* 2) 起始位：亮 1 拍 */
    lifi_tx_set(1);

    /* 3) 接收端等起始位：轮询读到"亮"即同步点，t0 = 同步时刻 */
    while (lifi_read_bit() == 0)
    {
    }
    uint32_t t0 = DWT->CYCCNT;

    /* 4) 数据位：设 TX 值 + 在 bit 中心采样，全部相对 t0 绝对计时 */
    for (uint8_t i = 0; i < 8; i++)
    {
        uint32_t edge   = t0 + LIFI_US_TO_CYC((uint32_t)(i + 1) * LIFI_BIT_US);
        uint32_t center = edge + LIFI_US_TO_CYC(LIFI_BIT_US / 2);

        while ((int32_t)(DWT->CYCCNT - edge) < 0) { }
        lifi_tx_set((b >> i) & 1u);

        while ((int32_t)(DWT->CYCCNT - center) < 0) { }
        uint16_t t = lifi_sample_us();
        frame_bit_us[i] = t;
        if (t < threshold_us)
            rx |= (uint8_t)(1u << i);
    }

    /* 5) 停止位：暗 */
    uint32_t stop = t0 + LIFI_US_TO_CYC(9U * LIFI_BIT_US);
    while ((int32_t)(DWT->CYCCNT - stop) < 0) { }
    lifi_tx_set(0);
    lifi_delay_us(LIFI_BIT_US);

    return rx;
}

uint16_t lifi_get_frame_bit_us(uint8_t i)
{
    return (i < 8) ? frame_bit_us[i] : 0;
}

/**
 * @brief 发送一字节，8N1：空闲暗，起始亮，8数据位LSB先，停止暗
 */
void lifi_tx_byte(uint8_t b)
{
    /* 起始位 = 亮 */
    HAL_GPIO_WritePin(LIFI_TX_PORT, LIFI_TX_PIN, GPIO_PIN_SET);
    lifi_delay_us(LIFI_BIT_US);

    /* 8 数据位 LSB 先 */
    for (uint8_t i = 0; i < 8; i++)
    {
        if (b & (1u << i))
            HAL_GPIO_WritePin(LIFI_TX_PORT, LIFI_TX_PIN, GPIO_PIN_SET);
        else
            HAL_GPIO_WritePin(LIFI_TX_PORT, LIFI_TX_PIN, GPIO_PIN_RESET);
        lifi_delay_us(LIFI_BIT_US);
    }

    /* 停止位 = 暗 */
    HAL_GPIO_WritePin(LIFI_TX_PORT, LIFI_TX_PIN, GPIO_PIN_RESET);
    lifi_delay_us(LIFI_BIT_US);
}

uint16_t lifi_sample_us(void)
{
    HAL_GPIO_Init(LIFI_PORT, &cfg_out);
    HAL_GPIO_WritePin(LIFI_PORT, LIFI_PIN, GPIO_PIN_SET);
    lifi_delay_us(LIFI_CHARGE_US);

    uint32_t s = DWT->CYCCNT;
    HAL_GPIO_Init(LIFI_PORT, &cfg_in);

    uint32_t delta;
    for(;;)
    {
        if (HAL_GPIO_ReadPin(LIFI_PORT, LIFI_PIN) == GPIO_PIN_RESET)
        {
            delta = DWT->CYCCNT - s;
            break;
        }
        delta = DWT->CYCCNT - s;
        if( delta/(SystemCoreClock/1000000UL) >= LIFI_TIMEOUT_US )
        {
            return LIFI_TIMEOUT_US;
        }
    }
    return (uint16_t)(delta / (SystemCoreClock / 1000000UL));
}

uint8_t lifi_read_bit(void)
{
    uint16_t t = lifi_sample_us();
    return (t < threshold_us) ? 1 : 0;
}

static uint16_t lifi_sample_avg(uint8_t n)
{
    uint32_t sum = 0;
    for (uint8_t i = 0; i < n; i++) {
        sum += lifi_sample_us();
        HAL_Delay(1);
    }
    return (uint16_t)(sum / n);
}

void lifi_calibrate_dark(void)
{
    dark_baseline_us = lifi_sample_avg(200);
}

uint16_t lifi_get_dark_baseline(void)
{
    return dark_baseline_us;
}

uint16_t lifi_calibrate_light(void)
{
    light_baseline_us = lifi_sample_avg(200);
    return light_baseline_us;
}

uint16_t lifi_get_light_baseline(void)
{
    return light_baseline_us;
}

void lifi_update_threshold(void)
{
    /* 阈值 = 亮基线 × 4，再套上下限。
       上限 2300：必须 < 跑码暗位最低值(~2533µs)。远距离时光强衰减→亮基线升高
       →4×亮可能冲破暗位下限，导致暗位误判成亮、整帧乱掉。
       上限 LIFI_TIMEOUT_US：暗采样超时后返回值=超时值，若阈值>超时值，暗位
       超时会被判成亮（t=超时值 < 阈值）。所以阈值必须 ≤ 超时值。
       下限 1000：兜底，光弱时也不让阈值过低。 */
    threshold_us = (uint16_t)(light_baseline_us * 4u);
    if (threshold_us > 2300u)
        threshold_us = 2300u;
    if (threshold_us > LIFI_TIMEOUT_US)
        threshold_us = LIFI_TIMEOUT_US;
    if (threshold_us < 1000u)
        threshold_us = 1000u;
}

uint16_t lifi_get_threshold(void)
{
    return threshold_us;
}

/**
 * @brief 阻塞读取一字节 8N1
 * @param out 输出字节
 * @param timeout_ms 超时毫秒
 * @retval 1成功，0超时
 */
int lifi_read_byte(uint8_t *out, uint32_t timeout_ms)
{
    uint32_t start_tick = HAL_GetTick();
    while (lifi_read_bit() == 0)
    {
        if(HAL_GetTick() - start_tick >= timeout_ms)
            return 0;
    }

    uint32_t target = DWT->CYCCNT + LIFI_US_TO_CYC(LIFI_BIT_US + LIFI_BIT_US/2);

    uint8_t b = 0;
    for (uint8_t i = 0; i < 8; i++)
    {
        while ((int32_t)(DWT->CYCCNT - target) < 0) { }
        if (lifi_read_bit())
            b |= (uint8_t)(1u << i);
        target += LIFI_US_TO_CYC(LIFI_BIT_US);
    }

    while ((int32_t)(DWT->CYCCNT - target) < 0) { }

    *out = b;
    return 1;
}
