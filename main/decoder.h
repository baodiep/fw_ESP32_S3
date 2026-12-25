#pragma once
#include "stream.h"
#include "esp_aac_dec.h"
#include "esp_audio_simple_dec.h"
#include "esp_log.h"
#include "esp_mp3_dec.h"
#include <functional>
#include <vector>

// Turns MP3 or AAC arriving in pieces of any size into 16 kHz mono, handed to
// `sink` in batches until it returns false. Used by the radio and by spoken
// answers. Needs about 20 KB of stack, and the codec registered beforehand.
class Decoder {
    esp_audio_simple_dec_handle_t h{};
    bool layer3 = false;
    std::vector<uint8_t> out;
    stream::Resampler resampler;
    int16_t batch[256];
    int batched = 0;
    std::function<bool(const int16_t *, int)> sink;

  public:
    int errors = 0;
    bool stopped = false, sound = false;

    explicit Decoder(std::function<bool(const int16_t *, int)> sink) : out(8192), sink(std::move(sink)) {}
    ~Decoder() {
        if (h)
            esp_audio_simple_dec_close(h);
    }
    // Does nothing when this kind of decoder is already open.
    bool open(bool mp3) {
        if (h && layer3 == mp3)
            return true;
        if (h)
            esp_audio_simple_dec_close(h);
        h = nullptr;
        layer3 = mp3;
        esp_audio_simple_dec_cfg_t c{};
        esp_aac_dec_cfg_t aac = ESP_AAC_DEC_CONFIG_DEFAULT();
        c.dec_type = mp3 ? ESP_AUDIO_SIMPLE_DEC_TYPE_MP3 : ESP_AUDIO_SIMPLE_DEC_TYPE_AAC;
        if (!mp3) {
            c.dec_cfg = &aac;
            c.cfg_size = sizeof aac;
        }
        return esp_audio_simple_dec_open(&c, &h) == ESP_AUDIO_ERR_OK;
    }
    bool feed(const uint8_t *data, int n) {
        esp_audio_simple_dec_raw_t raw{};
        raw.buffer = const_cast<uint8_t *>(data);
        raw.len = n;
        while (raw.len && !stopped) {
            esp_audio_simple_dec_out_t frame{};
            frame.buffer = out.data();
            frame.len = out.size();
            raw.consumed = 0;
            auto err = esp_audio_simple_dec_process(h, &raw, &frame);
            if (err == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH && frame.needed_size > out.size() &&
                frame.needed_size <= 65536) {
                out.resize(frame.needed_size);
                continue;
            }
            if (err != ESP_AUDIO_ERR_OK) {
                // A damaged frame: find the next one in later data.
                esp_audio_simple_dec_reset(h);
                return ++errors < 20;
            }
            if (frame.decoded_size) {
                errors = 0;
                sound = true;
                esp_audio_simple_dec_info_t info{};
                esp_audio_simple_dec_get_info(h, &info);
                if (info.bits_per_sample != 16 || !info.channel || !info.sample_rate)
                    return false;
                if (resampler.inputRate() != int(info.sample_rate))
                    ESP_LOGI("decoder", "%u Hz, %u channels", unsigned(info.sample_rate), info.channel);
                resampler.set(info.sample_rate, info.channel);
                resampler.feed((int16_t *)out.data(), frame.decoded_size / 2 / info.channel,
                               [this](int16_t y) {
                                   batch[batched++] = y;
                                   if (batched == int(sizeof batch / 2)) {
                                       batched = 0;
                                       if (!stopped && !sink(batch, sizeof batch / 2))
                                           stopped = true;
                                   }
                               });
            } else if (!raw.consumed)
                break;
            raw.len -= std::min(raw.len, raw.consumed);
            raw.buffer += raw.consumed;
        }
        return !stopped;
    }
    // Hands over the last samples, fewer than a full batch.
    void finish() {
        if (batched && !stopped)
            sink(batch, batched);
        batched = 0;
    }
};
