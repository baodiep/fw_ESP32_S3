// Freenove FNK0104N, ST77922 and ES8311
#include "panel.h"
#include "board.h"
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
#include <atomic>
#include <cstring>
#include "esp_timer.h"

namespace board {
static spi_device_handle_t lcd;
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t tddi;
static esp_codec_dev_handle_t codec;
static uint16_t *previous, *lines, *stage[2];
static spi_transaction_t job;
static bool flying;
static int turnNow;
static uint8_t contacts;
static std::atomic<uint32_t> contact{}; // down << 31 | x << 16 | y, on the panel
extern const unsigned char fontData[] asm("_binary_deskfont_bin_start");
extern const unsigned char fontEnd[] asm("_binary_deskfont_bin_end");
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
// Its own task, so slow I2C does not hold back an animation.
static void watchTouch(void *) {
    int64_t last = 0;
    uint8_t info, points[70];
    for (;;) {
        // Reading the entire coordinate report acknowledges it. A quiet bus may
        // mean the same contact is still down, not a release.
        info = 0;
        if (!readTouch(0x10, &info, 1)) {
            if (esp_timer_get_time() - last > 150000)
                contact = 0;
        } else if ((info & 8) && readTouch(0x14, points, contacts * 7)) {
            int x, y;
            contact = fnk::locate(points, contacts, x, y) ? 1u << 31 | uint32_t(x) << 16 | uint32_t(y) : 0;
            last = esp_timer_get_time();
        }
        vTaskDelay(pdMS_TO_TICKS(8));
    }
}
bool finger(int &x, int &y) {
    const uint32_t c = contact;
    fnk::place(turnNow, c >> 16 & 0x7fff, c & 0xffff, x, y);
    return c >> 31;
}
const unsigned char *font(size_t &length) {
    length = fontEnd - fontData;
    return fontData;
}
static void transfer(uint8_t reg, const void *block, int bytes) {
    spi_transaction_t t{};
    t.cmd = 0x02;
    t.addr = uint32_t(reg) << 8;
    t.tx_buffer = bytes ? block : nullptr;
    t.length = bytes * 8;
    ESP_ERROR_CHECK(spi_device_polling_transmit(lcd, &t));
}
// Waits until the strip on its way to the display has been sent.
static void land() {
    spi_transaction_t *done;
    if (flying)
        ESP_ERROR_CHECK(spi_device_get_trans_result(lcd, &done, portMAX_DELAY));
    flying = false;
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
    dev.clock_speed_hz = 80000000; // as in Freenove's own driver
    dev.spics_io_num = 10;
    dev.queue_size = 1;
    dev.flags = SPI_DEVICE_HALFDUPLEX;
    if (spi_bus_initialize(SPI2_HOST, &cfg, SPI_DMA_CH_AUTO) != ESP_OK ||
        spi_bus_add_device(SPI2_HOST, &dev, &lcd) != ESP_OK)
        return false;
    previous = (uint16_t *)heap_caps_calloc(480 * 320, 2, MALLOC_CAP_SPIRAM);
    lines = (uint16_t *)heap_caps_malloc(fnk::count * 2, MALLOC_CAP_INTERNAL);
    for (auto &s : stage)
        s = (uint16_t *)heap_caps_malloc(fnk::count * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!previous || !lines || !stage[0] || !stage[1])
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
    if (contacts && xTaskCreate(watchTouch, "touch", 3072, nullptr, 4, nullptr) != pdPASS)
        ESP_LOGW("board", "Touch task not started");
    return true;
}
// Sends one strip while the next one is being prepared.
static void send(int turn, int y, const uint16_t *src) {
    static int side = 0;
    side ^= 1;
    fnk::rotate(turn, src, stage[side]);
    const auto w = fnk::window(turn, y);
    land();
    range(0x2a, w.x0, w.x1);
    range(0x2b, w.y0, w.y1);
    job = {};
    job.cmd = 0x32;
    job.addr = 0x3c << 8;
    job.tx_buffer = stage[side];
    job.length = fnk::count * 16;
    job.flags = SPI_TRANS_MODE_QIO;
    ESP_ERROR_CHECK(spi_device_queue_trans(lcd, &job, portMAX_DELAY));
    flying = true;
}
void show(const uint16_t *frame, int turn, bool all) {
    turnNow = turn;
    for (int y = 0, W = turn & 1 ? 320 : 480; y < 480 * 320 / W; y += fnk::rows(turn)) {
        auto p = frame + y * W;
        auto old = previous + y * W;
        if (!all && !memcmp(old, p, fnk::count * 2))
            continue;
        memcpy(lines, p, fnk::count * 2);
        send(turn, y, lines);
        memcpy(old, lines, fnk::count * 2);
    }
    land();
}
void present(const Motion &motion, int turn) {
    for (int y = 0; y < motion.H; y += fnk::rows(turn)) {
        for (int j = 0; j < fnk::rows(turn); j++)
            composeRow(motion, y + j, lines + j * motion.W);
        send(turn, y, lines);
    }
    land();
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
