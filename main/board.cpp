// Freenove FNK0104N, ST77922 and ES8311
#include "panel.h"
#include "board.h"
#include "ui.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/spi_master.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstring>
#include "esp_timer.h"

namespace board {
static spi_device_handle_t lcd;
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t tddi;
static esp_codec_dev_handle_t codec;
static uint16_t *frame, *previous, *stage;
static uint8_t contacts;
static bool touching;
static int fingerX, fingerY;
extern const unsigned char font[] asm("_binary_deskfont_bin_start");
extern const unsigned char endFont[] asm("_binary_deskfont_bin_end");
struct Setting {
    uint8_t reg, size, wait, payload[16];
};
static constexpr Setting startup[] = {
#include "panel_init.inc"
};

static bool readTouch(uint16_t reg, uint8_t *out, int len) {
    uint8_t address[]{uint8_t(reg >> 8), uint8_t(reg)};
    return tddi && i2c_master_transmit_receive(tddi, address, 2, out, len, 40) == ESP_OK;
}
static void initTouch() {
    gpio_set_direction(GPIO_NUM_47, GPIO_MODE_INPUT);
    gpio_set_direction(GPIO_NUM_48, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_48, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    gpio_set_level(GPIO_NUM_48, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
    i2c_device_config_t dev{};
    dev.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev.device_address = 0x55;
    dev.scl_speed_hz = 100000;
    if (i2c_master_bus_add_device(bus, &dev, &tddi) != ESP_OK)
        return;
    uint8_t status = 0xff, n = 0;
    for (int tries = 0; tries < 30; tries++) {
        if (readTouch(1, &status, 1) && !(status & 15) && readTouch(9, &n, 1) && n && n <= 10) {
            contacts = n;
            ESP_LOGI("board", "ST77922 touch, up to %u contacts", contacts);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    ESP_LOGW("board", "Touch not ready; physical BOOT button available");
}
desk::Key touch(desk::Page page) {
    static desk::Key key = desk::Key::None;
    static int64_t last = 0;
    uint8_t info = 0, points[70];
    if (!contacts)
        return desk::Key::None;
    // Reading the entire coordinate report acknowledges it. A quiet bus may
    // mean the same contact is still down, not a release.
    if (!readTouch(0x10, &info, 1)) {
        if (esp_timer_get_time() - last > 150000)
            key = desk::Key::None, touching = false;
    } else if ((info & 8) && readTouch(0x14, points, contacts * 7)) {
        touching = fnk::locate(points, contacts, fingerX, fingerY);
        key = touching ? desk::hit(fingerX, fingerY, page) : desk::Key::None;
        last = esp_timer_get_time();
    }
    return key;
}
bool finger(int &x, int &y) {
    x = fingerX, y = fingerY;
    return touching;
}
static void transfer(uint8_t reg, const void *block, int bytes, bool quad = false) {
    spi_transaction_t t{};
    t.cmd = quad ? 0x32 : 0x02;
    t.addr = uint32_t(reg) << 8;
    t.tx_buffer = bytes ? block : nullptr;
    t.length = bytes * 8;
    t.flags = quad ? SPI_TRANS_MODE_QIO : 0;
    ESP_ERROR_CHECK(spi_device_polling_transmit(lcd, &t));
}
static void range(uint8_t reg, int low, int high) {
    uint8_t b[] = {uint8_t(low >> 8), uint8_t(low), uint8_t(high >> 8), uint8_t(high)};
    transfer(reg, b, 4);
}
bool init() {
    gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT);
    gpio_pullup_en(GPIO_NUM_0);
    gpio_set_direction(GPIO_NUM_1, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_1, 1);
    gpio_set_direction(GPIO_NUM_41, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_41, 0);
    i2c_master_bus_config_t bc{};
    bc.i2c_port = I2C_NUM_0;
    bc.sda_io_num = GPIO_NUM_38;
    bc.scl_io_num = GPIO_NUM_39;
    bc.clk_source = I2C_CLK_SRC_DEFAULT;
    bc.glitch_ignore_cnt = 7;
    bc.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&bc, &bus) != ESP_OK)
        return false;
    spi_bus_config_t cfg{};
    cfg.sclk_io_num = 12;
    cfg.data0_io_num = 11;
    cfg.data1_io_num = 13;
    cfg.data2_io_num = 14;
    cfg.data3_io_num = 9;
    cfg.max_transfer_sz = fnk::count * 2 + 8;
    cfg.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_QUAD;
    spi_device_interface_config_t dev{};
    dev.command_bits = 8;
    dev.address_bits = 24;
    dev.clock_speed_hz = 40000000;
    dev.spics_io_num = 10;
    dev.queue_size = 1;
    dev.flags = SPI_DEVICE_HALFDUPLEX;
    if (spi_bus_initialize(SPI2_HOST, &cfg, SPI_DMA_CH_AUTO) != ESP_OK ||
        spi_bus_add_device(SPI2_HOST, &dev, &lcd) != ESP_OK)
        return false;
    frame = (uint16_t *)heap_caps_malloc(480 * 320 * 2, MALLOC_CAP_SPIRAM);
    previous = (uint16_t *)heap_caps_calloc(480 * 320, 2, MALLOC_CAP_SPIRAM);
    stage = (uint16_t *)heap_caps_malloc(fnk::count * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!frame || !previous || !stage)
        return false;
    vTaskDelay(pdMS_TO_TICKS(120));
    for (auto &op : startup) {
        transfer(op.reg, op.payload, op.size);
        if (op.wait)
            vTaskDelay(pdMS_TO_TICKS(op.wait));
    }
    ledc_timer_config_t timer{};
    timer.speed_mode = LEDC_LOW_SPEED_MODE;
    timer.timer_num = LEDC_TIMER_0;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.freq_hz = 5000;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ledc_channel_config_t channel{};
    channel.speed_mode = timer.speed_mode;
    channel.gpio_num = 41;
    channel.channel = LEDC_CHANNEL_0;
    channel.timer_sel = timer.timer_num;
    if (ledc_timer_config(&timer) != ESP_OK || ledc_channel_config(&channel) != ESP_OK)
        return false;
    initTouch();
    return true;
}
void show(const desk::Screen &s) {
    draw(s, frame, font, endFont - font);
    for (int y = 0; y < 320; y += fnk::rows) {
        auto p = frame + y * 480, old = previous + y * 480;
        if (!memcmp(old, p, fnk::count * 2))
            continue;
        fnk::rotate(p, stage);
        range(0x2a, 320 - y - fnk::rows, 319 - y);
        range(0x2b, 0, 479);
        transfer(0x3c, stage, fnk::count * 2, true);
        memcpy(old, p, fnk::count * 2);
    }
}
void brightness(int value) {
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023 * value / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}
void volume(int value) {
    if (codec && esp_codec_dev_set_out_vol(codec, value))
        ESP_LOGW("board", "Volume change failed");
}
bool held() {
    return gpio_get_level(GPIO_NUM_0) == 0;
}
bool audio() {
    if (i2c_master_probe(bus, ES8311_CODEC_DEFAULT_ADDR >> 1, 50) != ESP_OK)
        return false;
    i2s_chan_handle_t tx = nullptr, rx = nullptr;
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.auto_clear = true;
    chan.dma_frame_num = 160;
    chan.dma_desc_num = 4;
    i2s_std_config_t c{};
    c.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000);
    c.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    c.gpio_cfg.mclk = GPIO_NUM_17;
    c.gpio_cfg.bclk = GPIO_NUM_18;
    c.gpio_cfg.ws = GPIO_NUM_21;
    c.gpio_cfg.dout = GPIO_NUM_15;
    c.gpio_cfg.din = GPIO_NUM_16;
    if (i2s_new_channel(&chan, &tx, &rx) || i2s_channel_init_std_mode(tx, &c) ||
        i2s_channel_init_std_mode(rx, &c) || i2s_channel_enable(tx) || i2s_channel_enable(rx))
        return false;
    audio_codec_i2s_cfg_t io{};
    io.rx_handle = rx;
    io.tx_handle = tx;
    audio_codec_i2c_cfg_t ctrl{};
    ctrl.bus_handle = bus;
    ctrl.addr = ES8311_CODEC_DEFAULT_ADDR;
    es8311_codec_cfg_t es{};
    es.codec_mode = ESP_CODEC_DEV_WORK_MODE_BOTH;
    es.ctrl_if = audio_codec_new_i2c_ctrl(&ctrl);
    es.gpio_if = audio_codec_new_gpio();
    es.pa_pin = GPIO_NUM_NC;
    es.use_mclk = true;
    es.hw_gain.pa_voltage = 5.0;
    es.hw_gain.codec_dac_voltage = 3.3;
    if (!es.ctrl_if || !es.gpio_if)
        return false;
    esp_codec_dev_cfg_t cfg{};
    cfg.dev_type = ESP_CODEC_DEV_TYPE_IN_OUT;
    cfg.codec_if = es8311_codec_new(&es);
    cfg.data_if = audio_codec_new_i2s_data(&io);
    if (!cfg.codec_if || !cfg.data_if || !(codec = esp_codec_dev_new(&cfg)))
        return false;
    esp_codec_dev_sample_info_t fs{};
    fs.sample_rate = 16000;
    fs.channel = 1;
    fs.bits_per_sample = 16;
    bool active = !esp_codec_dev_open(codec, &fs) && !esp_codec_dev_set_in_gain(codec, 30) &&
                  !esp_codec_dev_set_out_vol(codec, 55);
    if (active)
        gpio_set_level(GPIO_NUM_1, 0); // active-low amplifier shutdown control
    return active;
}
bool capture(void *data, int bytes) {
    return codec && !esp_codec_dev_read(codec, data, bytes);
}
bool play(void *data, int bytes) {
    return codec && !esp_codec_dev_write(codec, data, bytes);
}
} // namespace board
