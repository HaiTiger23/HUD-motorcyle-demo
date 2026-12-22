#include "lcd_dma.h"
#include <Arduino.h>
#include <atomic>
#include <driver/spi_master.h>
#include <esp_lcd_panel_io.h>
#include <soc/gpio_reg.h>
#include <soc/gpio_struct.h>
#include <soc/io_mux_reg.h>
#include <hal/gpio_ll.h>

namespace {
esp_lcd_panel_io_handle_t io = nullptr;
esp_lcd_panel_io_handle_t slowIo = nullptr;    // reads need a slower clock than writes
std::atomic<int> inflight{0};

bool IRAM_ATTR transferDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* ctx) {
    if (inflight.load() > 0) inflight.fetch_sub(1);
    lv_display_flush_ready(static_cast<lv_display_t*>(ctx));
    return false;
}
}

bool lcdDmaBegin(lv_display_t* display, size_t maxTransferBytes) {
    spi_bus_config_t bus{};
    bus.mosi_io_num = TFT_MOSI;
    bus.miso_io_num = TFT_MISO;
    bus.sclk_io_num = TFT_SCLK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = int(maxTransferBytes) + 64;
    // SPI2 (FSPI) is the native IOMUX host for GPIO 10-13 on the ESP32-S3.
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
    esp_lcd_panel_io_spi_config_t config{};
    config.cs_gpio_num = TFT_CS;
    config.dc_gpio_num = TFT_DC;
    config.spi_mode = 0;
    config.pclk_hz = SPI_FREQUENCY;
    config.trans_queue_depth = 4;
    config.on_color_trans_done = transferDone;
    config.user_ctx = display;
    config.lcd_cmd_bits = 8;
    config.lcd_param_bits = 8;
    if (esp_lcd_new_panel_io_spi(reinterpret_cast<esp_lcd_spi_bus_handle_t>(SPI2_HOST), &config, &io) != ESP_OK) {
        spi_bus_free(SPI2_HOST);
        io = nullptr;
        return false;
    }
    config.cs_gpio_num = -1;                   // lcdDmaScanLine() drives it
    config.pclk_hz = 5000000;
    config.trans_queue_depth = 1;
    config.on_color_trans_done = nullptr;
    if (esp_lcd_new_panel_io_spi(reinterpret_cast<esp_lcd_spi_bus_handle_t>(SPI2_HOST), &config, &slowIo) != ESP_OK) slowIo = nullptr;
    return true;
}

void lcdDmaFlush(lv_display_t* display, const lv_area_t* area, uint8_t* pixels) {
    const uint32_t count = uint32_t(area->x2 - area->x1 + 1) * uint32_t(area->y2 - area->y1 + 1);
    // LVGL renders RGB565_SWAPPED (big-endian), exactly what the panel expects.
    // tx_param waits for the previous strip's DMA, so the window never changes mid-transfer.
    const uint8_t columns[] = {uint8_t(area->x1 >> 8), uint8_t(area->x1), uint8_t(area->x2 >> 8), uint8_t(area->x2)};
    const uint8_t rows[] = {uint8_t(area->y1 >> 8), uint8_t(area->y1), uint8_t(area->y2 >> 8), uint8_t(area->y2)};
    esp_lcd_panel_io_tx_param(io, 0x2A, columns, 4);
    esp_lcd_panel_io_tx_param(io, 0x2B, rows, 4);
    inflight.fetch_add(1);
    // Returns once queued; transferDone() reports the buffer free to LVGL.
    if (esp_lcd_panel_io_tx_color(io, 0x2C, pixels, count * 2) != ESP_OK) {
        inflight.fetch_sub(1);                 // refused: nobody will report it as done
        lv_display_flush_ready(display);
        Serial.println("Display transfer refused");
    }
}

void lcdDmaSetMadctl(uint8_t value) {
    if (!io) return;
    esp_lcd_panel_io_tx_param(io, 0x36, &value, 1);
}

void lcdDmaCommand(uint8_t command) {
    if (io) esp_lcd_panel_io_tx_param(io, command, nullptr, 0);
}

void lcdDmaScrollBegin() {
    const uint8_t area[] = {0, 0, 320 >> 8, 320 & 0xFF, 0, 0};
    if (io) esp_lcd_panel_io_tx_param(io, 0x33, area, sizeof(area));
    lcdDmaScroll(0);
}

void lcdDmaScroll(uint16_t line) {
    const uint8_t start[] = {uint8_t(line >> 8), uint8_t(line)};
    if (io) esp_lcd_panel_io_tx_param(io, 0x37, start, sizeof(start));
}

static bool readPanel(uint8_t command, uint8_t* data, size_t size) {
    lcdDmaWait();
    // Take the chip select over from the fast device for one read.
    const uint32_t mux = GPIO_PIN_MUX_REG[TFT_CS];
    const uint32_t savedMux = REG_READ(mux), savedSignal = GPIO.func_out_sel_cfg[TFT_CS].val;
    gpio_ll_set_level(&GPIO, gpio_num_t(TFT_CS), 0);
    GPIO.func_out_sel_cfg[TFT_CS].val = 0x100 | (1 << 10);     // plain GPIO, always enabled
    gpio_ll_output_enable(&GPIO, gpio_num_t(TFT_CS));
    gpio_ll_iomux_func_sel(mux, PIN_FUNC_GPIO);
    const bool ok = esp_lcd_panel_io_rx_param(slowIo, command, data, size) == ESP_OK;
    gpio_ll_set_level(&GPIO, gpio_num_t(TFT_CS), 1);
    REG_WRITE(mux, savedMux);
    GPIO.func_out_sel_cfg[TFT_CS].val = savedSignal;
    return ok;
}

int lcdDmaScanLine() {
    uint8_t raw[4] = {};
    if (!slowIo || !readPanel(0x45, raw, sizeof(raw))) return -1;
    return raw[1] * 2 <= LCD_LINES + 4 ? raw[1] * 2 : -1;     // the panel counts in pairs of lines
}

#ifdef HUD_UI_TEST
bool lcdDmaReadRow(int y, uint16_t* pixels) {
    WORD_ALIGNED_ATTR DMA_ATTR static uint8_t raw[320 * 3 + 4];
    const uint8_t columns[] = {0, 0, 319 >> 8, 319 & 0xFF}, rows[] = {0, uint8_t(y), 0, uint8_t(y)};
    esp_lcd_panel_io_tx_param(io, 0x2A, columns, 4);
    esp_lcd_panel_io_tx_param(io, 0x2B, rows, 4);
    if (!slowIo || !readPanel(0x2E, raw, 320 * 3 + 1)) return false;
    for (int x = 0; x < 320; ++x) {
        const uint8_t* p = raw + 1 + x * 3;
        const uint16_t value = uint16_t(p[0] >> 3) << 11 | uint16_t(p[1] >> 2) << 5 | p[2] >> 3;
        pixels[x] = uint16_t(value << 8 | value >> 8);
    }
    return true;
}
#endif

void lcdDmaWaitBelow(int transfers) {
    // Strips take a millisecond or less: sleeping a whole tick would cost more than it saves.
    const uint32_t start = micros();
    while (inflight.load() >= transfers) {
        const uint32_t waited = micros() - start;
        if (waited > 500000) {                 // a lost completion must not freeze the HUD
            Serial.printf("Display transfer lost (%d)\n", inflight.load());
            inflight.store(0);
            return;
        }
        if (waited < 3000) delayMicroseconds(10); else delay(1);
    }
}

void lcdDmaWait() { lcdDmaWaitBelow(1); }
