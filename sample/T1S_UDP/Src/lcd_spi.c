#include "main.h"
#include "lcd_spi.h"

#define LCD_SPI_DMA_BUFFER_SIZE 4092U
#define LCD_SPI_PANEL_WIDTH     320U
#define LCD_SPI_REGION_X        ((LCD_SPI_PANEL_WIDTH - LCD_SPI_WIDTH) / 2U)

#define LCD_CS_PORT        GPIOD
#define LCD_CS_PIN         GPIO_PIN_15
#define LCD_DC_PORT        GPIOD
#define LCD_DC_PIN         GPIO_PIN_2
#define LCD_RESET_PORT     GPIOB
#define LCD_RESET_PIN      GPIO_PIN_2

static SPI_HandleTypeDef lcdSpi;
static DMA_HandleTypeDef lcdSpiDmaTx;
static uint8_t lcdDmaBuffer[LCD_SPI_DMA_BUFFER_SIZE];

static void LCD_WriteByte(uint8_t value)
{
  uint32_t start = HAL_GetTick();

  if (HAL_SPI_Transmit_DMA(&lcdSpi, &value, 1U) != HAL_OK)
  {
    return;
  }
  while (HAL_SPI_GetState(&lcdSpi) != HAL_SPI_STATE_READY)
  {
    if ((HAL_GetTick() - start) >= 100U)
    {
      HAL_SPI_Abort(&lcdSpi);
      return;
    }
  }
}

static void LCD_WriteBytes(const uint8_t *data, uint32_t length)
{
  uint32_t start = HAL_GetTick();

  if ((data == NULL) || (length == 0U))
  {
    return;
  }
  if (HAL_SPI_Transmit_DMA(&lcdSpi, (uint8_t *)data, length) != HAL_OK)
  {
    return;
  }
  while (HAL_SPI_GetState(&lcdSpi) != HAL_SPI_STATE_READY)
  {
    if ((HAL_GetTick() - start) >= 100U)
    {
      HAL_SPI_Abort(&lcdSpi);
      return;
    }
  }
}

static void LCD_WriteCommand(uint8_t command)
{
  HAL_GPIO_WritePin(LCD_DC_PORT, LCD_DC_PIN, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_RESET);
  LCD_WriteByte(command);
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_SET);
}

static void LCD_WriteCommandData(uint8_t command, const uint8_t *data, uint32_t length)
{
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(LCD_DC_PORT, LCD_DC_PIN, GPIO_PIN_RESET);
  LCD_WriteByte(command);
  HAL_GPIO_WritePin(LCD_DC_PORT, LCD_DC_PIN, GPIO_PIN_SET);
  LCD_WriteBytes(data, length);
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_SET);
}

static void LCD_SetWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height)
{
  uint16_t physicalX = (uint16_t)(x + LCD_SPI_REGION_X);
  uint16_t xEnd = (uint16_t)(physicalX + width - 1U);
  uint16_t yEnd = (uint16_t)(y + height - 1U);
  const uint8_t columns[4] = {
    (uint8_t)(physicalX >> 8U), (uint8_t)physicalX,
    (uint8_t)(xEnd >> 8U), (uint8_t)xEnd
  };
  const uint8_t rows[4] = {
    (uint8_t)(y >> 8U), (uint8_t)y, (uint8_t)(yEnd >> 8U), (uint8_t)yEnd
  };

  LCD_WriteCommandData(0x2AU, columns, sizeof(columns));
  LCD_WriteCommandData(0x2BU, rows, sizeof(rows));
}

static void LCD_StartMemoryWrite(void)
{
  LCD_WriteCommand(0x2CU);
  HAL_GPIO_WritePin(LCD_DC_PORT, LCD_DC_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_RESET);
}

void LCD_SPI_DMA_IRQHandler(void)
{
  HAL_DMA_IRQHandler(&lcdSpiDmaTx);
}

void LCD_SPI_Init(void)
{
  GPIO_InitTypeDef gpio = {0};

  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  gpio.Pin = LCD_CS_PIN;
  HAL_GPIO_Init(LCD_CS_PORT, &gpio);
  gpio.Pin = LCD_DC_PIN;
  HAL_GPIO_Init(LCD_DC_PORT, &gpio);
  gpio.Pin = LCD_RESET_PIN;
  HAL_GPIO_Init(LCD_RESET_PORT, &gpio);

  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LCD_DC_PORT, LCD_DC_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(LCD_RESET_PORT, LCD_RESET_PIN, GPIO_PIN_SET);

  lcdSpi.Instance = SPI2;
  lcdSpi.Init.Mode = SPI_MODE_MASTER;
  lcdSpi.Init.Direction = SPI_DIRECTION_2LINES;
  lcdSpi.Init.DataSize = SPI_DATASIZE_8BIT;
  lcdSpi.Init.CLKPolarity = SPI_POLARITY_LOW;
  lcdSpi.Init.CLKPhase = SPI_PHASE_1EDGE;
  lcdSpi.Init.NSS = SPI_NSS_SOFT;
  lcdSpi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
  lcdSpi.Init.FirstBit = SPI_FIRSTBIT_MSB;
  lcdSpi.Init.TIMode = SPI_TIMODE_DISABLE;
  lcdSpi.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  lcdSpi.Init.CRCPolynomial = 10U;
  lcdSpi.hdmatx = &lcdSpiDmaTx;
  lcdSpiDmaTx.Parent = &lcdSpi;

  if (HAL_SPI_Init(&lcdSpi) != HAL_OK)
  {
    Console_Write("LCD: SPI2 initialization failed\r\n");
    APP_ErrorHandler();
  }

  lcdSpiDmaTx.Instance = DMA1_Channel1;
  lcdSpiDmaTx.Init.Direction = DMA_MEMORY_TO_PERIPH;
  lcdSpiDmaTx.Init.SrcWidth = DMA_SRC_WIDTH_BYTE;
  lcdSpiDmaTx.Init.DstWidth = DMA_DST_WIDTH_BYTE;
  lcdSpiDmaTx.Init.SrcBurstLen = DMA_SRC_BURST_LEN_1;
  lcdSpiDmaTx.Init.DstBurstLen = DMA_DST_BURST_LEN_1;
  lcdSpiDmaTx.Init.SrcInc = DMA_SRC_ADDR_INC;
  lcdSpiDmaTx.Init.DstInc = DMA_DST_ADDR_FIX;
  lcdSpiDmaTx.Init.Mode = DMA_NORMAL;
  lcdSpiDmaTx.Init.SrcReload = DMA_SRC_RELOAD_DISABLE;
  lcdSpiDmaTx.Init.DstReload = DMA_DST_RELOAD_DISABLE;
  lcdSpiDmaTx.Init.SrcHandshakeType = DMA_SRC_HS_TYPE_SOFT;
  lcdSpiDmaTx.Init.DstHandshakeType = DMA_DST_HS_TYPE_HARD;
  lcdSpiDmaTx.Init.Priority = DMA_PRIORITY_3;
  lcdSpiDmaTx.Init.BlockMaxLen = DMA_BLOCK_DEFAULT_MAX_LEN;
  if (HAL_DMA_Init(&lcdSpiDmaTx) != HAL_OK)
  {
    Console_Write("LCD: SPI2 TX DMA initialization failed\r\n");
    APP_ErrorHandler();
  }
  HAL_DMA_ChannelReq(&lcdSpiDmaTx, DMA_REQ_TYPE_DST,
                     DMA_REQ_NUM_0, DMA_REQ_FUNC_SPI2_TX);

  HAL_Delay(10U);
  HAL_GPIO_WritePin(LCD_RESET_PORT, LCD_RESET_PIN, GPIO_PIN_RESET);
  HAL_Delay(15U);
  HAL_GPIO_WritePin(LCD_RESET_PORT, LCD_RESET_PIN, GPIO_PIN_SET);
  HAL_Delay(150U);

  LCD_WriteCommand(0x01U);
  HAL_Delay(120U);
  LCD_WriteCommandData(0xEFU, (const uint8_t[]){0x03U, 0x80U, 0x02U}, 3U);
  LCD_WriteCommandData(0xCFU, (const uint8_t[]){0x00U, 0xC1U, 0x30U}, 3U);
  LCD_WriteCommandData(0xEDU, (const uint8_t[]){0x64U, 0x03U, 0x12U, 0x81U}, 4U);
  LCD_WriteCommandData(0xE8U, (const uint8_t[]){0x85U, 0x00U, 0x78U}, 3U);
  LCD_WriteCommandData(0xCBU,
                       (const uint8_t[]){0x39U, 0x2CU, 0x00U, 0x34U, 0x02U}, 5U);
  LCD_WriteCommandData(0xF7U, (const uint8_t[]){0x20U}, 1U);
  LCD_WriteCommandData(0xEAU, (const uint8_t[]){0x00U, 0x00U}, 2U);
  LCD_WriteCommandData(0xC0U, (const uint8_t[]){0x23U}, 1U);
  LCD_WriteCommandData(0xC1U, (const uint8_t[]){0x10U}, 1U);
  LCD_WriteCommandData(0xC5U, (const uint8_t[]){0x3EU, 0x28U}, 2U);
  LCD_WriteCommandData(0xC7U, (const uint8_t[]){0x86U}, 1U);
  LCD_WriteCommandData(0x36U, (const uint8_t[]){0x28U}, 1U);
  LCD_WriteCommandData(0x37U, (const uint8_t[]){0x00U}, 1U);
  LCD_WriteCommandData(0x3AU, (const uint8_t[]){0x55U}, 1U);
  LCD_WriteCommandData(0xB1U, (const uint8_t[]){0x00U, 0x18U}, 2U);
  LCD_WriteCommandData(0xB6U, (const uint8_t[]){0x08U, 0x82U, 0x27U}, 3U);
  LCD_WriteCommandData(0xF2U, (const uint8_t[]){0x00U}, 1U);
  LCD_WriteCommandData(0x26U, (const uint8_t[]){0x01U}, 1U);
  LCD_WriteCommandData(0xE0U,
                       (const uint8_t[]){0x0FU, 0x31U, 0x2BU, 0x0CU, 0x0EU,
                                         0x08U, 0x4EU, 0xF1U, 0x37U, 0x07U,
                                         0x10U, 0x03U, 0x0EU, 0x09U, 0x00U}, 15U);
  LCD_WriteCommandData(0xE1U,
                       (const uint8_t[]){0x00U, 0x0EU, 0x14U, 0x03U, 0x11U,
                                         0x07U, 0x31U, 0xC1U, 0x48U, 0x08U,
                                         0x0FU, 0x0CU, 0x31U, 0x36U, 0x0FU}, 15U);
  LCD_WriteCommand(0x11U);
  HAL_Delay(120U);
  LCD_WriteCommand(0x29U);
  HAL_Delay(20U);
}

void LCD_SPI_Clear(void)
{
  uint32_t offset;
  uint32_t remaining;
  uint32_t length;
  uint32_t i;

  LCD_SetWindow(0U, 0U, LCD_SPI_WIDTH, LCD_SPI_HEIGHT);
  LCD_StartMemoryWrite();
  for (i = 0U; i < sizeof(lcdDmaBuffer); i++)
  {
    lcdDmaBuffer[i] = 0U;
  }
  remaining = (uint32_t)LCD_SPI_WIDTH * LCD_SPI_HEIGHT * 2U;
  for (offset = 0U; offset < remaining; offset += length)
  {
    length = remaining - offset;
    if (length > sizeof(lcdDmaBuffer))
    {
      length = sizeof(lcdDmaBuffer);
    }
    LCD_WriteBytes(lcdDmaBuffer, length);
  }
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_SET);
}

void LCD_SPI_DrawRgb888(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                        const uint8_t *pixels)
{
  uint16_t sourceWidth = width;
  uint16_t row;
  uint16_t column;
  uint16_t rowsPerTransfer;

  if ((pixels == NULL) || (width == 0U) || (height == 0U) ||
      (x >= LCD_SPI_WIDTH) || (y >= LCD_SPI_HEIGHT))
  {
    return;
  }
  if ((uint32_t)x + width > LCD_SPI_WIDTH)
  {
    width = (uint16_t)(LCD_SPI_WIDTH - x);
  }
  if ((uint32_t)y + height > LCD_SPI_HEIGHT)
  {
    height = (uint16_t)(LCD_SPI_HEIGHT - y);
  }
  rowsPerTransfer = (uint16_t)(sizeof(lcdDmaBuffer) / ((uint32_t)width * 2U));

  LCD_SetWindow(x, y, width, height);
  LCD_StartMemoryWrite();
  for (row = 0U; row < height;)
  {
    uint16_t transferRows = (uint16_t)(height - row);
    uint16_t transferRow;
    uint32_t bufferOffset = 0U;

    if (transferRows > rowsPerTransfer)
    {
      transferRows = rowsPerTransfer;
    }
    for (transferRow = 0U; transferRow < transferRows; transferRow++)
    {
      const uint8_t *pixel =
          pixels + ((uint32_t)(row + transferRow) * sourceWidth * 3U);
      for (column = 0U; column < width; column++)
      {
        uint16_t rgb565 = (uint16_t)(((uint16_t)(pixel[0] & 0xF8U) << 8U) |
                                     ((uint16_t)(pixel[1] & 0xFCU) << 3U) |
                                     ((uint16_t)pixel[2] >> 3U));
        lcdDmaBuffer[bufferOffset++] = (uint8_t)(rgb565 >> 8U);
        lcdDmaBuffer[bufferOffset++] = (uint8_t)rgb565;
        pixel += 3U;
      }
    }
    LCD_WriteBytes(lcdDmaBuffer, bufferOffset);
    row = (uint16_t)(row + transferRows);
  }
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_SET);
}
