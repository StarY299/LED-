# LiFi-RX 项目指令文档

> 基于 STM32 HAL 的 LED 反向偏置光接收器，实现几十 bps 的 OOK 光通信（简易 LiFi）。
> 适用范围：Cortex-M3/M4 内核（F1/F3/F4/L4 等），不适用于无 DWT 的 M0 内核。

---

## 一、项目目标

将一个普通 LED 接在单片机 IO 与 GND 之间，反向偏置作为光敏元件使用：

1. IO 推挽输出拉高，给 LED 结电容充电。
2. IO 切换为高阻输入，光生电流让结电容放电。
3. 记录从切输入到 IDR 读回 0 的时间，该时间随光强变化。
4. 按固定周期重复采样，恢复对方 LED 闪烁携带的 OOK 信号。

**通信参数**

| 项目 | 默认值 | 说明 |
|---|---|---|
| 调制方式 | OOK（亮灭） | 亮=1 灭=0 |
| 帧格式 | UART 8N1 | 空闲=暗，起始位=亮，LSB 先，停止位=暗 |
| 波特率 | 100 bps | 可通过 `LIFI_BAUD` 调整 |
| 单 bit 时间 | 10000 μs | `LIFI_BIT_US = 1000000 / LIFI_BAUD` |

---

## 二、目录结构

```
/workspace/
├── lifi_rx.h        配置宏与 API 声明
├── lifi_rx.c        实现（DWT 计时 + 放电测量 + 字节解码）
└── INSTRUCTIONS.md  本文档
```

> 接入工程：把 `lifi_rx.c` 加入你的 CubeMX/Keil/CubeIDE 工程源文件列表，`lifi_rx.h` 放在 Include 路径可达处。

---

## 三、文件接口

### 3.1 `lifi_rx.h` — 用户配置宏

| 宏 | 默认值 | 用途 |
|---|---|---|
| `LIFI_PORT` | `GPIOA` | LED 所在端口 |
| `LIFI_PIN` | `GPIO_PIN_0` | LED 所在引脚（接 GND） |
| `LIFI_CHARGE_US` | `5` | 结电容充电时间（μs） |
| `LIFI_TIMEOUT_US` | `1000` | 放电超时（视为全黑）；**必须 < BIT_US/2** |
| `LIFI_LIGHT_THRESHOLD_US` | `50` | 放电时间低于此值视为"有光"（逻辑 1） |
| `LIFI_BAUD` | `100` | bit/s |

### 3.2 `lifi_rx.c` — API 列表

| 函数 | 返回 | 作用 |
|---|---|---|
| `lifi_rx_init()` | `void` | 初始化 DWT + GPIO（默认高阻输入） |
| `lifi_sample_us()` | `uint16_t` | 一次"充电→放电"测量，返回放电耗时（μs） |
| `lifi_read_bit()` | `uint8_t` | 阈值判定：1=有光 0=无光 |
| `lifi_read_byte(uint8_t *out)` | `int` | UART 8N1 解码一个字节，1=成功 |
| `lifi_calibrate_dark()` | `void` | 采集 16 次暗环境基线 |
| `lifi_get_dark_baseline()` | `uint16_t` | 取最近一次暗基线（μs） |

---

## 四、最小调用示例

```c
#include "lifi_rx.h"

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_USART1_UART_Init();   /* 用于把收到的字节转发出来 */

    lifi_rx_init();
    lifi_calibrate_dark();    /* sender 关灯时调一次 */

    for (;;) {
        uint8_t b;
        if (lifi_read_byte(&b)) {
            HAL_UART_Transmit(&huart1, &b, 1, 10);
        }
    }
}
```

---

## 五、核心原理：放电阈值与时间测量

### 5.1 等效电路

```
       IO ──┬──[ 结电容 C ]──┐
            │                 │
            └─[ 光生电流 I ]──┘  ← 光照时 I 流出 IO，把 C 拉低
                              │
                             GND
```

### 5.2 "放完"的判据

放电**不是真放完到 0V**，而是降到 STM32 输入的**逻辑低阈值** `V_IL`（约 0.8–1.3V，看数据手册）。施密特触发器把模拟电压翻译成 0/1，所以只要轮询 IDR：

- `HAL_GPIO_ReadPin(...) == GPIO_PIN_RESET` → 放电完成。

### 5.3 时间测量

用 **DWT 周期计数器**（32 位、CPU 时钟、μs 精度，几 ms 内不会回绕）：

```c
uint32_t s = DWT->CYCCNT;            // 起点
HAL_GPIO_Init(LIFI_PORT, &cfg_in);   // 切高阻
do {
    if (HAL_GPIO_ReadPin(...) == RESET) break;        // IDR 翻 0 = 放完
    t = (DWT->CYCCNT - s) / (SystemCoreClock/1e6);  // 换算 us
} while (t < LIFI_TIMEOUT_US);
```

### 5.4 阈值标定（现场必须做）

| 场景 | 调用 | 典型值 |
|---|---|---|
| Sender 关灯（暗） | `lifi_calibrate_dark()` → `lifi_get_dark_baseline()` | 几百 μs（慢放） |
| Sender 开灯（亮） | 手动多次采样取平均 | 几 μs（快放） |

**阈值取中点**：`LIFI_LIGHT_THRESHOLD_US ≈ (dark_baseline + light_us) / 2`

判定逻辑：`t < THRESHOLD → 1`，`t > THRESHOLD → 0`。

### 5.5 字节解码时序

1. 等待起始位（出现光）。
2. 锁定时序基准：`target = CYCCNT + 1.5 × BIT_US`。
3. 在每个数据位中心采样 8 次，LSB 先。
4. 停止位中心对时（不强校验）。

---

## 六、调试步骤（按顺序做）

### 步骤 1：硬件接线

- LED 阴极（短脚/带切角端）接 IO，阳极（长脚）接 GND（颜色与 sender LED 一致）。
  - 这样 IO 拉高时 LED 为反向偏置，仅 µA 级漏电流，无需串电阻；
  - 若接反（阳极接 IO），IO 拉高会正向导通，可能超出引脚 ±25mA 额定值。
- 接收时屏蔽环境强光突变。
- 若噪声大，可在 LED 上并联 1–10 MΩ 电阻加速放电并稳定基线。

### 步骤 2：验证 raw 采样

把 `lifi_rx.c` 加入工程，main 中：

```c
lifi_rx_init();
for (;;) {
    uint16_t t = lifi_sample_us();
    printf("%u\n", t);
    HAL_Delay(1);
}
```

观察：
- 手遮挡 LED → 数值变大（几百 μs）
- 强光直射 → 数值变小（几 μs）

数值能稳定跳变即硬件正常。

### 步骤 3：标定阈值

1. Sender 关灯，调 `lifi_calibrate_dark()`，读 `lifi_get_dark_baseline()`，记录 `D`。
2. Sender 开灯最强档，手动跑 `lifi_sample_us()` 多次取平均，记录 `L`。
3. 修改 `lifi_rx.h` 中 `LIFI_LIGHT_THRESHOLD_US = (D + L) / 2`。

### 步骤 4：联调解码

Sender 端用同样 100 bps、8N1、起始位=亮发字节，接收端跑 `lifi_read_byte(&b)`，串口打印验证。

---

## 七、注意事项

### 7.1 平台兼容

- **可用**：F1（Cortex-M3）、F3/F4/L4（M4 带 FPU）。
- **不可用**：F0/L0（M0 内核无 DWT），需改用 TIM2 输入捕获替代。

### 7.2 时序约束

- `LIFI_TIMEOUT_US` **必须 < LIFI_BIT_US / 2**，否则单次采样会跨 bit 边界。
- 100 bps 默认 `BIT_US = 10000 μs`，`TIMEOUT_US = 1000`，留出 5× 余量。
- 提速时（如 1000 bps → BIT_US=1000）必须同步把 `TIMEOUT_US` 降到 ~300 以下，并缩短 `CHARGE_US`。

### 7.3 抗干扰

- 环境光漂移会改变暗基线，固定阈值会误码。
- 工程实践建议加**滑动基线**：每收到一次长放电更新 dark 基线，阈值 = dark × 0.5。
- 强噪声场景可加**多采样中位值滤波**（如每次 bit 采 3 次取中位）。

### 7.4 GPIO 时钟

`lifi_rx_init()` 里默认只使能了 `GPIOA` 时钟。换端口时需在函数内同步加上对应 RCC 使能，例如换到 GPIOB：

```c
__HAL_RCC_GPIOB_CLK_ENABLE();
```

---

## 八、扩展方向（可选）

- [ ] 滑动基线自适应阈值
- [ ] 多次采样中位值滤波去抖
- [ ] TIM2 输入捕获版本（兼容 M0 内核）
- [ ] 提速到 1–10 kbps（需缩短 CHARGE/TIMEOUT，可能要换 ADC 法）
- [ ] 加 CRC 校验帧
