#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Parts of the radio player that do not touch hardware, so they run in the
// host tests: HLS playlists, MPEG-TS audio extraction and conversion to the
// 16 kHz mono the codec plays.
namespace stream {
struct Playlist {
    std::string variant; // set when this is a master playlist
    long long sequence = 0;
    int target = 2;
    std::vector<std::string> segments;
};
inline Playlist parse(const std::string &text) {
    Playlist p;
    bool next = false;
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        if (line.empty())
            continue;
        auto value = [&](const char *tag) -> const char * {
            size_t n = strlen(tag);
            return line.compare(0, n, tag) ? nullptr : line.c_str() + n;
        };
        if (line[0] != '#') {
            if (next && p.variant.empty())
                p.variant = line;
            else if (!next)
                p.segments.push_back(line);
            next = false;
        } else if (value("#EXT-X-STREAM-INF:"))
            next = true;
        else if (auto v = value("#EXT-X-MEDIA-SEQUENCE:"))
            p.sequence = atoll(v);
        else if (auto v = value("#EXT-X-TARGETDURATION:"))
            p.target = std::clamp(atoi(v), 1, 30);
    }
    return p;
}
// Resolves a playlist entry against the address the playlist came from.
inline std::string join(const std::string &base, const std::string &ref) {
    if (!ref.compare(0, 7, "http://") || !ref.compare(0, 8, "https://"))
        return ref;
    size_t scheme = base.find("://");
    if (scheme == std::string::npos)
        return ref;
    if (!ref.compare(0, 2, "//"))
        return base.substr(0, scheme + 1) + ref;
    std::string path = base.substr(0, base.find_first_of("?#"));
    size_t root = path.find('/', scheme + 3);
    if (root == std::string::npos)
        return path + (ref[0] == '/' ? "" : "/") + ref;
    return path.substr(0, ref[0] == '/' ? root : path.rfind('/') + 1) + ref;
}

// Finds the AAC or MP3 stream of an MPEG transport stream through PAT and
// PMT and hands its bytes to `sink(const uint8_t *, int)`. Video is skipped.
class TsAudio {
    uint8_t packet[188];
    int have = 0, table = -1, audio = -1;
    bool layer3 = false;

    template <class Sink> void take(Sink &&sink) {
        const uint8_t *p = packet;
        int pid = (p[1] & 31) << 8 | p[2], at = 4;
        bool start = p[1] & 0x40;
        if ((p[1] & 0x80) || !(p[3] & 0x10))
            return;
        if (p[3] & 0x20)
            at += 1 + p[4];
        if (at >= 188)
            return;
        if (pid == audio) {
            if (start) {
                if (at + 9 > 188 || p[at] || p[at + 1] || p[at + 2] != 1)
                    return;
                at += 9 + p[at + 8];
            }
            if (at < 188)
                sink(p + at, 188 - at);
            return;
        }
        if (!start || (pid && pid != table))
            return;
        at += 1 + p[at]; // pointer field
        if (at + 12 > 188)
            return;
        // The tables of a radio stream fit in one packet; the CRC is last.
        int end = std::min(188, at + 3 + ((p[at + 1] & 15) << 8 | p[at + 2]) - 4);
        if (!pid && p[at] == 0) {
            for (int i = at + 8; i + 4 <= end; i += 4)
                if (p[i] || p[i + 1]) {
                    table = (p[i + 2] & 31) << 8 | p[i + 3];
                    return;
                }
        } else if (pid && p[at] == 2) {
            int i = at + 12 + ((p[at + 10] & 15) << 8 | p[at + 11]);
            for (; i + 5 <= end; i += 5 + ((p[i + 3] & 15) << 8 | p[i + 4]))
                if (p[i] == 0x0f || p[i] == 3 || p[i] == 4) {
                    layer3 = p[i] != 0x0f;
                    audio = (p[i + 1] & 31) << 8 | p[i + 2];
                    return;
                }
        }
    }

  public:
    // Call at the start of each segment; a cut segment may leave a part.
    void restart() { have = 0; }
    // Known by the time `sink` is called.
    bool mp3() const { return layer3; }
    template <class Sink> void feed(const uint8_t *p, int n, Sink &&sink) {
        while (n > 0) {
            if (!have && *p != 0x47) { // look for the sync byte
                ++p, --n;
                continue;
            }
            int k = std::min(n, 188 - have);
            memcpy(packet + have, p, k);
            have += k, p += k, n -= k;
            if (have == 188) {
                have = 0;
                take(sink);
            }
        }
    }
};

// Low-pass filter and rate change to 16 kHz mono in one step: a windowed
// sinc centred on each output sample.
class Resampler {
    static constexpr int taps = 64, phases = 64;
    float table[phases + 1][taps];
    float line[taps * 2]{};
    int at = 0, rate = 0, channels = 1;
    double step = 1, wait = 0;

  public:
    void set(int inputRate, int inputChannels) {
        channels = std::max(1, inputChannels);
        if (inputRate == rate)
            return;
        rate = inputRate;
        step = rate / 16000.0;
        wait = 0;
        memset(line, 0, sizeof line);
        const double pi = 3.14159265358979, cut = 0.45 * std::min(1.0, 16000.0 / rate);
        for (int f = 0; f <= phases; f++) {
            double sum = 0;
            for (int k = 0; k < taps; k++) {
                double d = (taps - 1) / 2.0 + double(f) / phases - k;
                double sinc = std::fabs(d) < 1e-9 ? 2 * cut : std::sin(2 * pi * cut * d) / (pi * d);
                double w = std::fabs(d) >= taps / 2.0 ? 0 : 0.5 + 0.5 * std::cos(2 * pi * d / taps);
                sum += table[f][k] = float(sinc * w);
            }
            for (int k = 0; k < taps; k++)
                table[f][k] /= float(sum);
        }
    }
    int inputRate() const { return rate; }
    // `frames` samples per channel, interleaved.
    template <class Sink> void feed(const int16_t *pcm, int frames, Sink &&sink) {
        for (int i = 0; i < frames; i++, pcm += channels) {
            float x = channels > 1 ? (pcm[0] + pcm[1]) * 0.5f : pcm[0];
            at = (at + taps - 1) % taps; // line[at] is the newest sample
            line[at] = line[at + taps] = x;
            wait -= 1;
            while (wait <= 0) {
                const float *h = table[std::clamp(int(-wait * phases + 0.5), 0, phases)], *v = line + at;
                float y = 0;
                for (int k = 0; k < taps; k++)
                    y += h[k] * v[k];
                sink(int16_t(std::clamp(y, -32768.f, 32767.f)));
                wait += step;
            }
        }
    }
};
} // namespace stream
