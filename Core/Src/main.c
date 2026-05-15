/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : I2C control of CS43L22 Beep Generator
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* Коди нот, які підтримує вбудований Beep Generator аудіокодека CS43L22 */
typedef enum
{
  NOTE_C4 = 0x00,
  NOTE_C5 = 0x01,
  NOTE_D5 = 0x02,
  NOTE_E5 = 0x03,
  NOTE_F5 = 0x04,
  NOTE_G5 = 0x05,
  NOTE_A5 = 0x06,
  NOTE_B5 = 0x07,
  NOTE_C6 = 0x08,
  NOTE_D6 = 0x09,
  NOTE_E6 = 0x0A,
  NOTE_F6 = 0x0B,
  NOTE_G6 = 0x0C,
  NOTE_A6 = 0x0D,
  NOTE_B6 = 0x0E,
  NOTE_C7 = 0x0F
} BeepNoteCode;

/* Структура одного кроку мелодії */
typedef struct
{
  BeepNoteCode note;
  uint32_t time_ms;
  uint16_t led_mask;
} SongStep;

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#define AUDIO_CODEC_ADDR      0x94
#define I2C_WAIT_TIME         100

#define CS43L22_ENABLE_PORT   GPIOD
#define CS43L22_ENABLE_PIN    GPIO_PIN_4

#define LD_GREEN              GPIO_PIN_12
#define LD_ORANGE             GPIO_PIN_13
#define LD_RED                GPIO_PIN_14
#define LD_BLUE               GPIO_PIN_15
#define LD_ALL                (LD_GREEN | LD_ORANGE | LD_RED | LD_BLUE)

#define SONG_REPEATS          3

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;

I2S_HandleTypeDef hi2s3;
DMA_HandleTypeDef hdma_spi3_tx;

/* USER CODE BEGIN PV */

/* Порожній буфер для I2S. Він потрібний для подачі тактування на аудіокодек */
int16_t silent_i2s_buffer[100] = {0};

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_I2C1_Init(void);
static void MX_I2S3_Init(void);

/* USER CODE BEGIN PFP */

static void AudioReg_Write(uint8_t reg_addr, uint8_t value);
static void AudioCodec_Enable(void);
static void AudioCodec_StartupSequence(void);

static void Beep_Stop(void);
static void Beep_PlayNote(BeepNoteCode note, uint32_t duration_ms);

static void BoardLeds_Clear(void);
static void BoardLeds_Show(uint16_t mask);

static void Demo_PlaySupportedNotes(void);
static void Demo_PlaySongLoop(void);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* Запис одного байта у регістр аудіокодека через інтерфейс I2C */
static void AudioReg_Write(uint8_t reg_addr, uint8_t value)
{
  uint8_t packet[2];

  packet[0] = reg_addr;
  packet[1] = value;

  if (HAL_I2C_Master_Transmit(&hi2c1,
                              AUDIO_CODEC_ADDR,
                              packet,
                              2,
                              I2C_WAIT_TIME) != HAL_OK)
  {
    Error_Handler();
  }
}

/* Увімкнення аудіокодека за допомогою керуючого виводу PD4 */
static void AudioCodec_Enable(void)
{
  HAL_GPIO_WritePin(CS43L22_ENABLE_PORT, CS43L22_ENABLE_PIN, GPIO_PIN_RESET);
  HAL_Delay(10);

  HAL_GPIO_WritePin(CS43L22_ENABLE_PORT, CS43L22_ENABLE_PIN, GPIO_PIN_SET);
  HAL_Delay(10);
}

/*
  Початкове налаштування CS43L22.

  У цій функції виконується послідовність записів у службові регістри
  аудіокодека. Вона потрібна для переведення мікросхеми у робочий режим
  перед використанням вбудованого генератора тону.
*/
static void AudioCodec_StartupSequence(void)
{
  AudioCodec_Enable();

  AudioReg_Write(0x0D, 0x01);

  AudioReg_Write(0x00, 0x99);
  AudioReg_Write(0x47, 0x80);
  AudioReg_Write(0x32, 0xFF);
  AudioReg_Write(0x32, 0x7F);
  AudioReg_Write(0x00, 0x00);

  AudioReg_Write(0x04, 0xAF);
  AudioReg_Write(0x0D, 0x70);
  AudioReg_Write(0x05, 0x81);
  AudioReg_Write(0x06, 0x07);

  AudioReg_Write(0x0A, 0x00);
  AudioReg_Write(0x27, 0x00);

  AudioReg_Write(0x1A, 0x0A);
  AudioReg_Write(0x1B, 0x0A);

  AudioReg_Write(0x1F, 0x0F);

  AudioReg_Write(0x02, 0x9E);
}

/* Вимкнення генератора тону */
static void Beep_Stop(void)
{
  AudioReg_Write(0x1E, 0x00);
}

/* Програвання однієї ноти за допомогою Beep Generator */
static void Beep_PlayNote(BeepNoteCode note, uint32_t duration_ms)
{
  /*
    Регістр 0x1D задає додаткові параметри beep-сигналу.
    Для цієї програми використовується базове значення.
  */
  AudioReg_Write(0x1D, 0x00);

  /*
    У регістр 0x1C записується код частоти.
    Код ноти розміщується у старших чотирьох бітах.
  */
  AudioReg_Write(0x1C, ((uint8_t)note << 4));

  /*
    Запускаємо генератор у режимі безперервного звучання.
    Тривалість ноти задається програмною затримкою.
  */
  AudioReg_Write(0x1E, 0xC0);

  HAL_Delay(duration_ms);

  Beep_Stop();

  /* Невелика пауза між нотами, щоб вони не зливалися */
  HAL_Delay(35);
}

/* Вимкнення всіх світлодіодів */
static void BoardLeds_Clear(void)
{
  HAL_GPIO_WritePin(GPIOD, LD_ALL, GPIO_PIN_RESET);
}

/* Виведення поточного стану світлодіодів */
static void BoardLeds_Show(uint16_t mask)
{
  BoardLeds_Clear();
  HAL_GPIO_WritePin(GPIOD, mask, GPIO_PIN_SET);
}

/* Послідовне програвання всіх нот, доступних для Beep Generator */
static void Demo_PlaySupportedNotes(void)
{
  BeepNoteCode notes_table[] =
  {
    NOTE_C4, NOTE_C5, NOTE_D5, NOTE_E5,
    NOTE_F5, NOTE_G5, NOTE_A5, NOTE_B5,
    NOTE_C6, NOTE_D6, NOTE_E6, NOTE_F6,
    NOTE_G6, NOTE_A6, NOTE_B6, NOTE_C7
  };

  uint16_t led_table[] =
  {
    LD_GREEN,
    LD_ORANGE,
    LD_RED,
    LD_BLUE,
    LD_GREEN | LD_ORANGE,
    LD_ORANGE | LD_RED,
    LD_RED | LD_BLUE,
    LD_GREEN | LD_BLUE
  };

  for (uint8_t i = 0; i < 16; i++)
  {
    /* Для кожної ноти вмикається своя комбінація світлодіодів */
    BoardLeds_Show(led_table[i % 8]);

    Beep_PlayNote(notes_table[i], 220);

    BoardLeds_Clear();
    HAL_Delay(70);
  }
}

/*
  Програвання простої мелодії зі світловим супроводом.
  Кожен елемент масиву містить ноту, тривалість звучання та маску світлодіодів.
*/
static void Demo_PlaySongLoop(void)
{
  SongStep song[] =
  {
    {NOTE_E5, 260, LD_GREEN},
    {NOTE_E5, 260, LD_ORANGE},
    {NOTE_F5, 260, LD_RED},
    {NOTE_G5, 260, LD_BLUE},

    {NOTE_G5, 260, LD_GREEN | LD_BLUE},
    {NOTE_F5, 260, LD_ORANGE | LD_RED},
    {NOTE_E5, 260, LD_GREEN},
    {NOTE_D5, 260, LD_BLUE},

    {NOTE_C5, 260, LD_ORANGE},
    {NOTE_C5, 260, LD_RED},
    {NOTE_D5, 260, LD_GREEN | LD_ORANGE},
    {NOTE_E5, 260, LD_RED | LD_BLUE},

    {NOTE_E5, 390, LD_ALL},
    {NOTE_D5, 180, LD_GREEN | LD_RED},
    {NOTE_D5, 520, LD_BLUE},

    {NOTE_E5, 260, LD_GREEN},
    {NOTE_E5, 260, LD_ORANGE},
    {NOTE_F5, 260, LD_RED},
    {NOTE_G5, 260, LD_BLUE},

    {NOTE_G5, 260, LD_GREEN | LD_BLUE},
    {NOTE_F5, 260, LD_ORANGE | LD_RED},
    {NOTE_E5, 260, LD_GREEN},
    {NOTE_D5, 260, LD_BLUE},

    {NOTE_C5, 260, LD_ORANGE},
    {NOTE_C5, 260, LD_RED},
    {NOTE_D5, 260, LD_GREEN | LD_ORANGE},
    {NOTE_E5, 260, LD_RED | LD_BLUE},

    {NOTE_D5, 390, LD_GREEN | LD_BLUE},
    {NOTE_C5, 180, LD_ORANGE | LD_RED},
    {NOTE_C5, 600, LD_ALL}
  };

  uint32_t song_len = sizeof(song) / sizeof(song[0]);

  for (uint8_t round = 0; round < SONG_REPEATS; round++)
  {
    for (uint32_t pos = 0; pos < song_len; pos++)
    {
      BoardLeds_Show(song[pos].led_mask);

      Beep_PlayNote(song[pos].note, song[pos].time_ms);

      BoardLeds_Clear();
      HAL_Delay(45);
    }

    /* Пауза між повтореннями мелодії */
    HAL_Delay(450);
  }

  Beep_Stop();
  BoardLeds_Clear();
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

  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  MX_GPIO_Init();
  MX_DMA_Init();
  MX_I2C1_Init();
  MX_I2S3_Init();

  /* USER CODE BEGIN 2 */

  /* Налаштовуємо аудіокодек перед початком роботи */
  AudioCodec_StartupSequence();

  /*
    Запускаємо передачу порожнього I2S-буфера через DMA.
    Це потрібно для формування тактування аудіокодека.
  */
  if (HAL_I2S_Transmit_DMA(&hi2s3,
                           (uint16_t *)silent_i2s_buffer,
                           100) != HAL_OK)
  {
    Error_Handler();
  }

  HAL_Delay(300);

  /* Спочатку перевіряємо всі ноти, які підтримує генератор */
  Demo_PlaySupportedNotes();

  HAL_Delay(700);

  /* Далі програємо мелодію три рази */
  Demo_PlaySongLoop();

  /* Після завершення роботи вимикаємо звук та світлодіоди */
  Beep_Stop();
  BoardLeds_Clear();

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /*
      Основна частина завдання вже виконана.
      Повторний запуск мелодії не виконується.
    */
    HAL_Delay(1000);

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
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

  /** Macro to configure the PLL multiplication factor
  */
  __HAL_RCC_PLL_PLLM_CONFIG(16);

  /** Macro to configure the PLL clock source
  */
  __HAL_RCC_PLL_PLLSOURCE_CONFIG(RCC_PLLSOURCE_HSI);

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
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;

  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                              | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{
  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */

  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;

  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }

  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */
}

/**
  * @brief I2S3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2S3_Init(void)
{
  /* USER CODE BEGIN I2S3_Init 0 */

  /* USER CODE END I2S3_Init 0 */

  /* USER CODE BEGIN I2S3_Init 1 */

  /* USER CODE END I2S3_Init 1 */

  hi2s3.Instance = SPI3;
  hi2s3.Init.Mode = I2S_MODE_MASTER_TX;
  hi2s3.Init.Standard = I2S_STANDARD_PHILIPS;
  hi2s3.Init.DataFormat = I2S_DATAFORMAT_16B;
  hi2s3.Init.MCLKOutput = I2S_MCLKOUTPUT_ENABLE;
  hi2s3.Init.AudioFreq = I2S_AUDIOFREQ_48K;
  hi2s3.Init.CPOL = I2S_CPOL_LOW;
  hi2s3.Init.ClockSource = I2S_CLOCK_PLL;
  hi2s3.Init.FullDuplexMode = I2S_FULLDUPLEXMODE_DISABLE;

  if (HAL_I2S_Init(&hi2s3) != HAL_OK)
  {
    Error_Handler();
  }

  /* USER CODE BEGIN I2S3_Init 2 */

  /* USER CODE END I2S3_Init 2 */
}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{
  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Stream5_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD,
                    GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 |
                    GPIO_PIN_15 | GPIO_PIN_4,
                    GPIO_PIN_RESET);

  /* Configure GPIO pins : PD12 PD13 PD14 PD15 PD4 */
  GPIO_InitStruct.Pin = GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 |
                        GPIO_PIN_15 | GPIO_PIN_4;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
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

  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
