#pragma once
#include <lvgl.h>

// ILI9341 pixel transfer through ESP-IDF esp_lcd (SPI2 + DMA). TFT_eSPI still runs the
// panel's power-on init; afterwards this module owns the SPI pins and TFT_eSPI must
// not touch the display again.
bool lcdDmaBegin(lv_display_t* display, size_t maxTransferBytes);
void lcdDmaFlush(lv_display_t* display, const lv_area_t* area, uint8_t* pixels);
void lcdDmaSetMadctl(uint8_t value);   // rotation / colour order register
void lcdDmaCommand(uint8_t command);
void lcdDmaScrollBegin();              // whole panel scrolls along its 320-line axis
void lcdDmaScroll(uint16_t line);      // panel memory line shown first
void lcdDmaWaitBelow(int transfers);   // until fewer than this many are queued
void lcdDmaWait();                     // until queued pixel transfers are done
// Line the panel is drawing right now (0-323, the first few are blank), or -1.
int lcdDmaScanLine();
// Idle lines between two panel frames. The long pause after the last visible line leaves time
// to fill the columns a page slide uncovers at the edge the panel draws first.
constexpr int LCD_FRONT_PORCH = 56, LCD_BACK_PORCH = 2, LCD_LINES = 320 + LCD_FRONT_PORCH + LCD_BACK_PORCH;
#ifdef HUD_UI_TEST
bool lcdDmaReadRow(int y, uint16_t* pixels);  // one row of panel memory, panel byte order
#endif
