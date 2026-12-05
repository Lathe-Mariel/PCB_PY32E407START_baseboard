#ifndef LCD_SPI_H
#define LCD_SPI_H

#include <stdint.h>

#define LCD_SPI_WIDTH  320U
#define LCD_SPI_HEIGHT 240U

void LCD_SPI_Init(void);
void LCD_SPI_Clear(void);
void LCD_SPI_DrawMeters(uint16_t speedKmh, uint16_t engineRpm);
void LCD_SPI_DrawRgb565(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                        const uint8_t *pixelBytes);
void LCD_SPI_DMA_IRQHandler(void);

#endif
