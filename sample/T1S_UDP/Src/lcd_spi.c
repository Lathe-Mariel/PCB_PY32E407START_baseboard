#include "main.h"
#include "lcd_spi.h"

#define LCD_SPI_DMA_BUFFER_SIZE 4092U
#define LCD_SPI_PANEL_WIDTH     320U
#define LCD_SPI_PANEL_HEIGHT    240U
#define LCD_SPI_REGION_X        ((LCD_SPI_PANEL_WIDTH - LCD_SPI_WIDTH) / 2U)
#define LCD_SPI_REGION_Y        ((LCD_SPI_PANEL_HEIGHT - LCD_SPI_HEIGHT) / 2U)
#define LCD_DASHBOARD_HEIGHT    150U
#define LCD_GAUGE_CENTER_Y      75
#define LCD_GAUGE_FACE_RADIUS   65
#define LCD_GAUGE_RING_INNER    63
#define LCD_GAUGE_RING_OUTER    65
#define LCD_GAUGE_TICK_INNER    52
#define LCD_GAUGE_TICK_OUTER    62
#define LCD_GAUGE_NEEDLE_RADIUS 48
#define LCD_METER_LABEL_Y       0U
#define LCD_METER_LABEL_SCALE   2U
#define LCD_METER_VALUE_Y       115U
#define LCD_METER_VALUE_SCALE   3U

#define LCD_COLOR_BACKGROUND    0x0000U
#define LCD_COLOR_FACE          0x0841U
#define LCD_COLOR_RING          0xBDF7U
#define LCD_COLOR_TICK          0xFFFFU
#define LCD_COLOR_NEEDLE        0xF800U
#define LCD_COLOR_LABEL         0x07FFU
#define LCD_COLOR_DIVIDER       0x4208U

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
  uint16_t physicalY = (uint16_t)(y + LCD_SPI_REGION_Y);
  uint16_t xEnd = (uint16_t)(physicalX + width - 1U);
  uint16_t yEnd = (uint16_t)(physicalY + height - 1U);
  const uint8_t columns[4] = {
    (uint8_t)(physicalX >> 8U), (uint8_t)physicalX,
    (uint8_t)(xEnd >> 8U), (uint8_t)xEnd
  };
  const uint8_t rows[4] = {
    (uint8_t)(physicalY >> 8U), (uint8_t)physicalY,
    (uint8_t)(yEnd >> 8U), (uint8_t)yEnd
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

void LCD_SPI_DrawRgb565(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                        const uint8_t *pixelBytes)
{
  uint32_t length;
  uint32_t offset;

  if ((pixelBytes == NULL) || (width == 0U) || (height == 0U) ||
      ((uint32_t)x + width > LCD_SPI_WIDTH) ||
      ((uint32_t)y + height > LCD_SPI_HEIGHT))
  {
    return;
  }

  LCD_SetWindow(x, y, width, height);
  LCD_StartMemoryWrite();
  length = (uint32_t)width * height * 2U;
  for (offset = 0U; offset < length; )
  {
    uint32_t transferLength = length - offset;
    if (transferLength > sizeof(lcdDmaBuffer))
    {
      transferLength = sizeof(lcdDmaBuffer);
    }
    LCD_WriteBytes(&pixelBytes[offset], transferLength);
    offset += transferLength;
  }
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_SET);
}

static void LCD_StoreScanlinePixel(uint8_t *scanline, int16_t x, uint16_t color)
{
  if ((x >= 0) && (x < (int16_t)LCD_SPI_WIDTH))
  {
    scanline[(uint16_t)x * 2U] = (uint8_t)(color >> 8U);
    scanline[(uint16_t)x * 2U + 1U] = (uint8_t)color;
  }
}

static uint8_t LCD_GaugeGlyphRow(char character, uint8_t row)
{
  static const uint8_t blank[5] = {0U, 0U, 0U, 0U, 0U};
  static const uint8_t digit0[5] = {7U, 5U, 5U, 5U, 7U};
  static const uint8_t digit1[5] = {2U, 6U, 2U, 2U, 7U};
  static const uint8_t digit2[5] = {7U, 1U, 7U, 4U, 7U};
  static const uint8_t digit3[5] = {7U, 1U, 7U, 1U, 7U};
  static const uint8_t digit4[5] = {5U, 5U, 7U, 1U, 1U};
  static const uint8_t digit5[5] = {7U, 4U, 7U, 1U, 7U};
  static const uint8_t digit6[5] = {7U, 4U, 7U, 5U, 7U};
  static const uint8_t digit7[5] = {7U, 1U, 2U, 2U, 2U};
  static const uint8_t digit8[5] = {7U, 5U, 7U, 5U, 7U};
  static const uint8_t digit9[5] = {7U, 5U, 7U, 1U, 7U};
  static const uint8_t letterH[5] = {5U, 5U, 7U, 5U, 5U};
  static const uint8_t letterK[5] = {5U, 5U, 6U, 5U, 5U};
  static const uint8_t letterM[5] = {5U, 7U, 7U, 5U, 5U};
  static const uint8_t letterP[5] = {6U, 5U, 6U, 4U, 4U};
  static const uint8_t letterR[5] = {6U, 5U, 6U, 5U, 5U};
  static const uint8_t slash[5] = {1U, 1U, 2U, 4U, 4U};
  const uint8_t *glyph = blank;

  switch (character)
  {
    case '0': glyph = digit0; break;
    case '1': glyph = digit1; break;
    case '2': glyph = digit2; break;
    case '3': glyph = digit3; break;
    case '4': glyph = digit4; break;
    case '5': glyph = digit5; break;
    case '6': glyph = digit6; break;
    case '7': glyph = digit7; break;
    case '8': glyph = digit8; break;
    case '9': glyph = digit9; break;
    case 'H': glyph = letterH; break;
    case 'K': glyph = letterK; break;
    case 'M': glyph = letterM; break;
    case 'P': glyph = letterP; break;
    case 'R': glyph = letterR; break;
    case '/': glyph = slash; break;
    default: break;
  }
  return glyph[row];
}

static uint16_t LCD_GaugeTextWidth(const char *text, uint8_t scale)
{
  uint16_t length = 0U;

  while (text[length] != '\0')
  {
    length++;
  }
  return (length == 0U) ? 0U : (uint16_t)((length * 4U - 1U) * scale);
}

static void LCD_DrawGaugeTextScanline(uint8_t *scanline, uint16_t y,
                                      uint16_t x, uint16_t textY,
                                      const char *text, uint8_t scale,
                                      uint16_t color)
{
  uint16_t characterIndex;
  uint8_t row;

  if ((y < textY) || (y >= (uint16_t)(textY + 5U * scale)))
  {
    return;
  }
  row = (uint8_t)((y - textY) / scale);

  for (characterIndex = 0U; text[characterIndex] != '\0'; characterIndex++)
  {
    uint8_t glyph = LCD_GaugeGlyphRow(text[characterIndex], row);
    uint8_t column;
    uint8_t repeatX;

    for (column = 0U; column < 3U; column++)
    {
      if ((glyph & (uint8_t)(1U << (2U - column))) != 0U)
      {
        for (repeatX = 0U; repeatX < scale; repeatX++)
        {
          LCD_StoreScanlinePixel(
              scanline,
              (int16_t)(x + characterIndex * 4U * scale +
                        column * scale + repeatX),
              color);
        }
      }
    }
  }
}

static void LCD_DrawLineScanline(uint8_t *scanline, uint16_t scanY,
                                 int16_t x0, int16_t y0,
                                 int16_t x1, int16_t y1, uint16_t color)
{
  int16_t dx = (x1 >= x0) ? (int16_t)(x1 - x0) : (int16_t)(x0 - x1);
  int16_t dy = (y1 >= y0) ? (int16_t)(y0 - y1) : (int16_t)(y1 - y0);
  int16_t stepX = (x0 < x1) ? 1 : -1;
  int16_t stepY = (y0 < y1) ? 1 : -1;
  int16_t error = (int16_t)(dx + dy);

  while (1)
  {
    if (y0 == (int16_t)scanY)
    {
      LCD_StoreScanlinePixel(scanline, x0, color);
    }
    if ((x0 == x1) && (y0 == y1))
    {
      break;
    }

    {
      int16_t doubledError = (int16_t)(2 * error);
      if (doubledError >= dy)
      {
        error = (int16_t)(error + dy);
        x0 = (int16_t)(x0 + stepX);
      }
      if (doubledError <= dx)
      {
        error = (int16_t)(error + dx);
        y0 = (int16_t)(y0 + stepY);
      }
    }
  }
}

static void LCD_DrawGaugeFaceScanline(uint8_t *scanline, uint16_t y,
                                      int16_t centerX)
{
  int16_t x;

  for (x = (int16_t)(centerX - LCD_GAUGE_FACE_RADIUS);
       x <= (int16_t)(centerX + LCD_GAUGE_FACE_RADIUS); x++)
  {
    int16_t dx = (int16_t)(x - centerX);
    int16_t dy = (int16_t)((int16_t)y - LCD_GAUGE_CENTER_Y);
    int16_t distanceSquared = (int16_t)(dx * dx + dy * dy);

    if (distanceSquared <= ((LCD_GAUGE_FACE_RADIUS - 1) *
                            (LCD_GAUGE_FACE_RADIUS - 1)))
    {
      LCD_StoreScanlinePixel(scanline, x, LCD_COLOR_FACE);
    }
    if ((distanceSquared >= (LCD_GAUGE_RING_INNER * LCD_GAUGE_RING_INNER)) &&
        (distanceSquared <= (LCD_GAUGE_RING_OUTER * LCD_GAUGE_RING_OUTER)))
    {
      LCD_StoreScanlinePixel(scanline, x, LCD_COLOR_RING);
    }
  }
}

static void LCD_DrawGaugeValue(uint8_t *scanline, uint16_t y,
                               int16_t centerX, uint16_t value)
{
  char digits[6];
  uint16_t count = 0U;
  uint16_t i;
  uint16_t width;

  do
  {
    digits[count++] = (char)('0' + (value % 10U));
    value = (uint16_t)(value / 10U);
  } while ((value != 0U) && (count < sizeof(digits) - 1U));
  digits[count] = '\0';

  for (i = 0U; i < count / 2U; i++)
  {
    char tmp = digits[i];
    digits[i] = digits[count - i - 1U];
    digits[count - i - 1U] = tmp;
  }
  width = LCD_GaugeTextWidth(digits, LCD_METER_VALUE_SCALE);
  LCD_DrawGaugeTextScanline(scanline, y,
                            (uint16_t)(centerX - (width / 2U)),
                            LCD_METER_VALUE_Y, digits,
                            LCD_METER_VALUE_SCALE, LCD_COLOR_TICK);
}

void LCD_SPI_DrawMeters(uint16_t speedKmh, uint16_t engineRpm)
{
  static const int8_t tickX[7] = {-71, -100, -71, 0, 71, 100, 71};
  static const int8_t tickY[7] = {71, 0, -71, -100, -71, 0, 71};
  static const int8_t needleX[19] = {
    -71, -87, -97, -100, -97, -87, -71, -50, -26, 0,
     26,  50,  71,  87,  97,  100,  97,  87,  71
  };
  static const int8_t needleY[19] = {
     71,  50,  26,    0, -26, -50, -71, -87, -97, -100,
    -97, -87, -71, -50, -26,    0,  26,  50,  71
  };
  const int16_t centers[2] = {80, 240};
  uint16_t values[2] = {speedKmh, engineRpm};
  const uint16_t limits[2] = {180U, 8000U};
  const char *units[2] = {"KM/H", "RPM"};
  uint8_t scanline[LCD_SPI_WIDTH * 2U];
  uint16_t y;
  uint8_t meter;

  if (speedKmh > limits[0])
  {
    values[0] = limits[0];
  }
  if (engineRpm > limits[1])
  {
    values[1] = limits[1];
  }

  LCD_SetWindow(0U, 0U, LCD_SPI_WIDTH, LCD_DASHBOARD_HEIGHT);
  LCD_StartMemoryWrite();
  for (y = 0U; y < LCD_DASHBOARD_HEIGHT; y++)
  {
    uint16_t x;

    for (x = 0U; x < LCD_SPI_WIDTH; x++)
    {
      LCD_StoreScanlinePixel(scanline, (int16_t)x, LCD_COLOR_BACKGROUND);
    }

    LCD_StoreScanlinePixel(scanline, 159, LCD_COLOR_DIVIDER);
    LCD_StoreScanlinePixel(scanline, 160, LCD_COLOR_DIVIDER);

    for (meter = 0U; meter < 2U; meter++)
    {
      int16_t centerX = centers[meter];
      uint16_t tick;
      uint16_t needleIndex =
          (uint16_t)(((uint32_t)values[meter] * 18U) / limits[meter]);
      int16_t needleEndX;
      int16_t needleEndY;
      uint16_t xFromCenter;
      uint16_t textWidth;

      LCD_DrawGaugeFaceScanline(scanline, y, centerX);
      for (tick = 0U; tick < 7U; tick++)
      {
        int16_t innerX =
            (int16_t)(centerX + (tickX[tick] * LCD_GAUGE_TICK_INNER) / 100);
        int16_t innerY =
            (int16_t)(LCD_GAUGE_CENTER_Y +
                      (tickY[tick] * LCD_GAUGE_TICK_INNER) / 100);
        int16_t outerX =
            (int16_t)(centerX + (tickX[tick] * LCD_GAUGE_TICK_OUTER) / 100);
        int16_t outerY =
            (int16_t)(LCD_GAUGE_CENTER_Y +
                      (tickY[tick] * LCD_GAUGE_TICK_OUTER) / 100);
        uint16_t tickColor =
            ((meter == 1U) && (tick >= 5U)) ? LCD_COLOR_NEEDLE : LCD_COLOR_TICK;

        LCD_DrawLineScanline(scanline, y, innerX, innerY,
                             outerX, outerY, tickColor);
      }

      needleEndX =
          (int16_t)(centerX +
                    (needleX[needleIndex] * LCD_GAUGE_NEEDLE_RADIUS) / 100);
      needleEndY =
          (int16_t)(LCD_GAUGE_CENTER_Y +
                    (needleY[needleIndex] * LCD_GAUGE_NEEDLE_RADIUS) / 100);
      LCD_DrawLineScanline(scanline, y, centerX, LCD_GAUGE_CENTER_Y,
                           needleEndX, needleEndY, LCD_COLOR_NEEDLE);

      for (xFromCenter = 0U; xFromCenter <= 2U; xFromCenter++)
      {
        int16_t xOffset = (int16_t)xFromCenter - 1;
        int16_t yOffset;
        for (yOffset = -1; yOffset <= 1; yOffset++)
        {
          if ((xOffset * xOffset + yOffset * yOffset) <= 1)
          {
            if ((int16_t)y == (LCD_GAUGE_CENTER_Y + yOffset))
            {
              LCD_StoreScanlinePixel(scanline, centerX + xOffset,
                                     LCD_COLOR_TICK);
            }
          }
        }
      }

      textWidth = LCD_GaugeTextWidth(units[meter], LCD_METER_LABEL_SCALE);
      LCD_DrawGaugeTextScanline(scanline, y,
                                (uint16_t)(centerX - textWidth / 2U),
                                LCD_METER_LABEL_Y, units[meter],
                                LCD_METER_LABEL_SCALE, LCD_COLOR_LABEL);
      LCD_DrawGaugeValue(scanline, y, centerX, values[meter]);
    }
    LCD_WriteBytes(scanline, sizeof(scanline));
  }
  HAL_GPIO_WritePin(LCD_CS_PORT, LCD_CS_PIN, GPIO_PIN_SET);
}
