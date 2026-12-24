#include "stream.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
using namespace stream;
using Bytes = std::vector<uint8_t>;
static Bytes packet(int pid, bool start, Bytes payload) {
    Bytes p{0x47, uint8_t((start ? 0x40 : 0) | pid >> 8), uint8_t(pid), 0x10};
    int pad = 184 - int(payload.size());
    assert(pad >= 0);
    if (pad) { // stuffing goes in the adaptation field
        p[3] = 0x30;
        p.push_back(uint8_t(pad - 1));
        if (pad > 1)
            p.push_back(0);
        p.resize(4 + pad, 0xff);
    }
    p.insert(p.end(), payload.begin(), payload.end());
    assert(p.size() == 188);
    return p;
}
static double level(int inRate, int channels, double hz) {
    Resampler r;
    r.set(inRate, channels);
    std::vector<int16_t> in, out;
    for (int i = 0; i < inRate; i++)
        for (int c = 0; c < channels; c++)
            in.push_back(int16_t(10000 * std::sin(2 * 3.14159265358979 * hz * i / inRate)));
    for (int i = 0; i < inRate; i += 1000) // in pieces, as decoded frames arrive
        r.feed(&in[i * channels], std::min(1000, inRate - i), [&](int16_t y) { out.push_back(y); });
    assert(std::abs(int(out.size()) - 16000) <= 1);
    double sum = 0;
    for (size_t i = 1000; i < 15000; i++)
        sum += double(out[i]) * out[i];
    return std::sqrt(2 * sum / 14000) / 10000;
}
int main(int argc, char **argv) {
    auto master = parse("#EXTM3U\r\n#EXT-X-STREAM-INF:BANDWIDTH=72000\r\nhttp://1.2.3.4/live/a.m3u8?x=1\r\n");
    assert(master.variant == "http://1.2.3.4/live/a.m3u8?x=1" && master.segments.empty());
    auto list = parse("#EXTM3U\n#EXT-X-TARGETDURATION:3\n#EXT-X-MEDIA-SEQUENCE:1797293533\n"
                      "#EXTINF:1.984,\nvov1/1.ts?s=a\n#EXTINF:1.984,\nvov1/2.ts?s=a");
    assert(list.variant.empty() && list.sequence == 1797293533LL && list.target == 3 &&
           list.segments.size() == 2 && list.segments[1] == "vov1/2.ts?s=a");
    assert(join("http://h/live/v.m3u8?a=b/c", "vov1/2.ts?s=a") == "http://h/live/vov1/2.ts?s=a");
    assert(join("https://h:81/a/b", "/x.ts") == "https://h:81/x.ts");
    assert(join("https://h/a", "//g/x") == "https://g/x" && join("http://h", "x") == "http://h/x");
    assert(join("http://h/a", "https://g/x") == "https://g/x");

    // PAT -> PMT -> audio, with a video stream in between, in odd chunks.
    Bytes pat{0, 0, 0xb0, 13, 0, 1, 0xc1, 0, 0, 0, 1, 0xef, 0xff, 1, 2, 3, 4};
    Bytes pmt{0, 2, 0xb0, 23, 0, 1, 0xc1, 0, 0, 0xe1, 1, 0xf0, 0, 0x1b, 0xe1, 0, 0xf0, 0, 0x0f, 0xe1, 1, 0xf0, 0, 1, 2, 3, 4};
    Bytes pes{0, 0, 1, 0xc0, 0, 0, 0x80, 0x80, 5, 1, 1, 1, 1, 1, 0xff, 0xf1, 42};
    Bytes ts, got;
    for (auto &p : {packet(0, true, pat), packet(0xfff, true, pmt), packet(0x100, true, Bytes(184, 9)),
                    packet(0x101, true, pes), packet(0x101, false, Bytes(184, 7)), packet(0x101, false, {5})})
        ts.insert(ts.end(), p.begin(), p.end());
    TsAudio demux;
    for (size_t i = 0; i < ts.size(); i += 61)
        demux.feed(&ts[i], int(std::min<size_t>(61, ts.size() - i)),
                   [&](const uint8_t *p, int n) { got.insert(got.end(), p, p + n); });
    assert(got.size() == 3 + 184 + 1 && got[0] == 0xff && got[2] == 42 && got[3] == 7 && got.back() == 5);

    assert(!demux.mp3());
    pmt[18] = 3; // the same stream announced as MP3
    TsAudio other;
    int bytes = 0;
    for (auto &p : {packet(0, true, pat), packet(0xfff, true, pmt), packet(0x101, true, pes)})
        other.feed(p.data(), 188, [&](const uint8_t *, int n) { bytes += n; });
    assert(other.mp3() && bytes == 3);

    // Speech passes, what 16 kHz cannot hold is removed instead of folding back.
    for (int rate : {48000, 44100, 32000, 16000})
        for (int ch : {1, 2}) {
            double pass = level(rate, ch, 1000), high = level(rate, ch, 5000);
            assert(pass > 0.98 && pass < 1.02 && high > 0.95);
            if (rate > 30000)
                assert(level(rate, ch, 11000) < 0.01);
        }
    if (argc > 1) { // a recorded segment: every ADTS frame must follow the last
        std::ifstream f(argv[1], std::ios::binary);
        Bytes file(std::istreambuf_iterator<char>(f), {});
        TsAudio real;
        Bytes aac;
        real.feed(file.data(), int(file.size()),
                  [&](const uint8_t *p, int n) { aac.insert(aac.end(), p, p + n); });
        size_t at = 0;
        int frames = 0;
        if (real.mp3()) {
            printf("%s: MP3, %zu bytes, starts %02x%02x\n", argv[1], aac.size(), aac[0], aac[1]);
            assert(aac.size() > 10000 && aac[0] == 0xff && (aac[1] & 0xe0) == 0xe0);
            return 0;
        }
        while (at + 7 <= aac.size() && aac[at] == 0xff && (aac[at + 1] & 0xf6) == 0xf0) {
            at += (aac[at + 3] & 3) << 11 | aac[at + 4] << 3 | aac[at + 5] >> 5;
            frames++;
        }
        printf("%s: %d frames, %zu of %zu bytes, rate index %d, %d channels\n", argv[1], frames, at, aac.size(),
               aac.size() > 3 ? aac[2] >> 2 & 15 : -1, aac.size() > 3 ? (aac[2] & 1) << 2 | aac[3] >> 6 : 0);
        assert(frames > 20 && at == aac.size());
    }
    puts("Radio stream tests passed");
}
