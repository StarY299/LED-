/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "lifi_rx.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

#define TX_BUF_LEN  256
uint8_t TxBuf[TX_BUF_LEN];

/* ---- Integer to string ---- */
void itoa(int num, char* str) {
    int i = 0;
    if (num < 0) {
        str[i++] = '-';
        num = -num;
    }
    int start = i;
    do {
        str[i++] = '0' + (num % 10);
        num /= 10;
    } while (num > 0);
    str[i] = '\0';
    /* Reverse */
    for (int j = start; j < (start + (i - start) / 2); j++) {
        char temp = str[j];
        str[j] = str[start + i - 1 - j];
        str[start + i - 1 - j] = temp;
    }
}

/* ---- Float to string (simple version) ---- */
void ftoa(float num, char* str, int precision) {
    if (num < 0) {
        *str++ = '-';
        num = -num;
    }
    int int_part = (int)num;
    float frac_part = num - int_part;
    if (frac_part < 0) frac_part = -frac_part;

    itoa(int_part, str);
    int len = strlen(str);
    str[len] = '.';

    for (int i = 1; i <= precision; i++) {
        frac_part *= 10;
        int digit = (int)frac_part;
        str[len + i] = '0' + digit;
        frac_part -= digit;
    }
    str[len + precision + 1] = '\0';
}

/* ---- Formatted UART print (supports %s, %d, %f) ---- */
void MyPrintf(const char *__format, ...)
{
    va_list ap;
    va_start(ap, __format);

    memset(TxBuf, 0x0, TX_BUF_LEN);

    const char *p = __format;
    int idx = 0;

    while (*p != '\0' && idx < TX_BUF_LEN - 20) {
        if (*p == '%' && *(p+1) == 's') {
            char *s = va_arg(ap, char*);
            while (*s != '\0' && idx < TX_BUF_LEN - 1) {
                TxBuf[idx++] = *s++;
            }
            p += 2;
        } else if (*p == '%' && *(p+1) == 'd') {
            int num = va_arg(ap, int);
            char num_str[20];
            itoa(num, num_str);
            char *s = num_str;
            while (*s != '\0' && idx < TX_BUF_LEN - 1) {
                TxBuf[idx++] = *s++;
            }
            p += 2;
        } else if (*p == '%' && *(p+1) == 'f') {
            float num = (float)va_arg(ap, double);
            char num_str[20];
            ftoa(num, num_str, 4);
            char *s = num_str;
            while (*s != '\0' && idx < TX_BUF_LEN - 1) {
                TxBuf[idx++] = *s++;
            }
            p += 2;
        } else {
            TxBuf[idx++] = *p++;
        }
    }

    va_end(ap);

    HAL_UART_Transmit(&huart1, TxBuf, strlen((char*)TxBuf), 0xFFFF);
}

/* ---- 按键扫描：PE4/PE3/PE2，CubeMX 已配为上拉输入，按下为低 ----
   返回：1=KEY0(PE4)  2=KEY1(PE3)  3=KEY2(PE2)  0=无按键
   （key.c 的 WK_UP 在 PA0，与 LiFi 光电二极管冲突，不能用） */
uint8_t key_scan(void)
{
    if (HAL_GPIO_ReadPin(GPIOE, GPIO_PIN_4) == GPIO_PIN_RESET) return 1;   /* KEY0: PE4 */
    if (HAL_GPIO_ReadPin(GPIOE, GPIO_PIN_3) == GPIO_PIN_RESET) return 2;   /* KEY1: PE3 */
    if (HAL_GPIO_ReadPin(GPIOE, GPIO_PIN_2) == GPIO_PIN_RESET) return 3;   /* KEY2: PE2 */
    return 0;
}

/* ---- 发送一段文字（逐字节 8N1 起始位同步回环比对），返回 1=全对 0=有错 ---- */
uint8_t lifi_send_text_verify(const char *msg)
{
    uint8_t rxbuf[64];
    uint16_t n, i;
    uint8_t ok = 1;

    for (n = 0; msg[n] != '\0'; n++)
    {
        rxbuf[n] = lifi_tx_rx_frame((uint8_t)msg[n]);
        if (rxbuf[n] != (uint8_t)msg[n])
            ok = 0;
    }
    rxbuf[n] = '\0';

    if (ok)
    {
        MyPrintf("TEXT OK: %s\r\n", rxbuf);
    }
    else
    {
        MyPrintf("TEXT ERR: exp=\"%s\" rx=\"%s\"\r\n", msg, rxbuf);
        for (i = 0; i < n; i++)
        {
            if (rxbuf[i] != (uint8_t)msg[i])
                MyPrintf("  byte[%d] exp=%d rx=%d\r\n", i, (uint8_t)msg[i], rxbuf[i]);
        }
    }
    return ok;
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
  MyPrintf("LED LiFi RX Ready\r\n");

  /* ---- LiFi 初始化（RX + TX） ---- */
  lifi_rx_init();
  lifi_tx_init();

  /* ---- 标定（两步）：暗基线 → 亮基线 → 阈值取中点 ----
     TX 灭采样得暗基线，TX 亮采样得亮基线 */
  lifi_tx_set(0);
  MyPrintf("calibrating dark (TX off)...\r\n");
  lifi_calibrate_dark();
  MyPrintf("dark baseline  = %d us\r\n", lifi_get_dark_baseline());
  HAL_Delay(1000);

  lifi_tx_set(1);
  MyPrintf("calibrating light (TX on)...\r\n");
  lifi_calibrate_light();
  MyPrintf("light baseline = %d us\r\n", lifi_get_light_baseline());
  HAL_Delay(1000);

  lifi_update_threshold();
  MyPrintf("threshold      = %d us\r\n", lifi_get_threshold());
  lifi_tx_set(0);
  MyPrintf("loopback mode, baud=300, TX=PA1 -> RX=PA0\r\n");
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    /* ---- 按键发送：PE4/PE3/PE2 按下分别发送不同文字，回环比对验证链路 ---- */
    static uint8_t key_prev = 0;   /* 上次键状态，按下沿只发一次 */
    uint8_t key = key_scan();

    if (key)              /* 读到按下 → 消抖 20ms 再确认 */
    {
        HAL_Delay(20);
        key = key_scan();
    }

    if (key && !key_prev)          /* 按下沿触发 */
    {
        const char *msg;
        if (key == 1)       msg = "KEY0 pressed!";
        else if (key == 2)  msg = "KEY1 pressed!";
        else                msg = "KEY2 pressed!";

        MyPrintf(">>> send: %s\r\n", msg);
        lifi_send_text_verify(msg);
    }
    key_prev = key;
    HAL_Delay(10);         /* 扫描周期 10ms */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
