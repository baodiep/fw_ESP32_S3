// The custom assistant without a network: addresses, settings, the remembered
// conversation, request bodies and the sound readers.
#include "ui.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
using namespace ai;
int main() {
    // Addresses as people type or paste them.
    const std::string openai = "https://api.openai.com/v1";
    for (const char *t : {"api.openai.com", "https://api.openai.com", "https://api.openai.com/", " api.openai.com/v1 ",
                          "https://api.openai.com/v1/", "https://api.openai.com/v1/chat/completions",
                          "https://api.openai.com/v1/audio/speech/"})
        assert(address(t) == openai);
    assert(address("https://openrouter.ai/api/v1") == "https://openrouter.ai/api/v1");
    assert(address("http://192.168.1.10:20128/v1") == "http://192.168.1.10:20128/v1");
    assert(address("http://10.0.0.2:8000") == "http://10.0.0.2:8000/v1");
    // A key is never sent in the clear outside the local network.
    for (const char *t : {"http://api.openai.com/v1", "http://10.evil.com", "http://172.32.0.1", "http://192.168.1.1.nip.io",
                          "http://8.8.8.8/v1", "http://192.168.1.10@evil.com", "ftp://192.168.1.2", "https://", "", "a b",
                          "https://x.com/v1?key=1", "http://192.168.1.999"})
        assert(address(t).empty());
    assert(address("https://" + std::string(200, 'a')).empty());

    Config c;
    assert(!ready(c));
    assert(assign(c, Url, "api.openai.com") && c.url == openai && ready(c));
    assert(!assign(c, Url, "http://api.openai.com") && c.url == openai); // unchanged
    assert(assign(c, Key, " sk-abc ") && !strcmp(c.key, "sk-abc"));
    assert(!assign(c, Key, "sk\r\nX: 1") && !assign(c, Key, "a b") && !assign(c, Key, std::string(256, 'a').c_str()));
    assert(assign(c, Key, std::string(255, 'a').c_str()) && strlen(c.key) == 255);
    assert(assign(c, Key, "b") && !c.key[1] && !c.key[200]); // nothing of the old key stays
    assert(assign(c, Url, "https://") && !ready(c));
    assert(!assign(c, fields, "x") && !assign(c, -1, "x"));

    // Earlier exchanges go with the next question, in order.
    Memory m;
    assert(m.request("x", "R", "1") == "{\"model\":\"x\",\"stream\":false,\"messages\":[{\"role\":\"system\",\"content\":\"R\"},"
                                       "{\"role\":\"user\",\"content\":\"1\"}]}");
    m.add("Tôi tên \"An\"\n", "Chào An");
    std::string body = m.request("x", "R", "Tôi tên gì?");
    size_t a = body.find("{\"role\":\"user\",\"content\":\"Tôi tên \\\"An\\\"\\u000a\"}"),
           b = body.find("{\"role\":\"assistant\",\"content\":\"Chào An\"}"), q = body.find("Tôi tên gì?");
    assert(a != std::string::npos && a < b && b < q && q != std::string::npos);
    // The oldest go first, by count and by size.
    for (int i = 0; i < 30; i++)
        m.add("câu " + std::to_string(i), "ừ");
    assert(m.size() == 10);
    body = m.request("x", "R", "?");
    assert(body.find("câu 19\"") == std::string::npos && body.find("câu 20\"") < body.find("câu 29\""));
    std::string big;
    while (big.size() < 5000)
        big += "ế";
    for (int i = 0; i < 9; i++)
        m.add(big, big);
    assert(m.size() >= 3 && m.size() <= 4 && m.request("x", "R", "?").size() < 9000);
    m.clear();
    assert(!m.size());
    assert(clip("aế", 2) == "a" && clip("aế", 4) == "aế");
    assert(plain("<think>hmm\n</think>\n**Xin**  chào\n- `bạn` ") == "Xin chào - bạn");
    assert(plain("<think>dở dang") == "");

    // The recording inside the form is a WAV our own reader accepts, in
    // pieces of any size, with other chunks and a streamed length.
    Form form("whisper-1", 640);
    size_t riff = form.head.find("RIFF");
    std::string sound(640, 0);
    for (size_t i = 0; i < sound.size(); i++)
        sound[i] = char(i * 7);
    const std::string file = form.head.substr(riff) + sound;
    assert(file.size() == 44 + 640 && form.head.substr(riff - 4, 4) == "\r\n\r\n");
    auto check = [&](const std::string &data, int piece, bool good) {
        Wav w;
        std::string out;
        for (size_t i = 0; i < data.size(); i += piece)
            w.feed(data.data() + i, int(std::min<size_t>(piece, data.size() - i)),
                   [&](const int16_t *f, int n) { out.append((const char *)f, n * w.channels * 2); });
        assert(good == (w.sound && !w.bad));
        if (good)
            assert(w.rate == 16000 && w.channels == 1 && out == sound);
    };
    std::string extra = file.substr(0, 36) + std::string("LIST\3\0\0\0abc\0", 12) + "data" + "\xff\xff\xff\xff" + sound;
    for (int piece : {1, 3, 1000}) {
        check(file, piece, true);
        check(extra, piece, true);
        check(file + "LIST trailer", piece, true);
        check("ID3 this is an mp3 file, not a wav at all", piece, false);
        check("{\"error\":{\"message\":\"no\"}}", piece, false);
        std::string eight = file;
        eight[34] = 8; // bits per sample
        check(eight, piece, false);
    }

    // A Codex account behind 9router refuses a language, the others get it.
    for (const char *t : {"whisper-1", "groq/whisper-large-v3-turbo", "my/transcribe"})
        assert(Form(t, 2).head.find("\"language\"\r\n\r\nvi\r\n") != std::string::npos);
    for (const char *t : {"cx/transcribe", "codex/transcribe"})
        assert(Form(t, 2).head.find("language") == std::string::npos &&
               Form(t, 2).head.find(std::string("\r\n\r\n") + t + "\r\n") != std::string::npos);
    assert(spoken("A & B <c>") == "A  và  B  c ");

    // Long answers are read in parts that end where a speaker would pause.
    std::string text = "Một hai ba. Bốn năm, sáu bảy tám chín mười";
    assert(piece(text, 25) == "Một hai ba." && piece(text, 15) == "Bốn năm," && piece(text, 1000) == "sáu bảy tám chín mười" &&
           text.empty() && piece(text, 9).empty());
    text = "giá 3.5 triệu đồng";
    assert(piece(text, 12) == "giá 3.5" && text == "triệu đồng");
    text = "ếếếếếế";
    assert(piece(text, 4) == "ế" && text == "ếếếếế");
    text = "   ";
    assert(piece(text, 2).empty() && text.empty());
    const std::string whole = "Công ty Cổ phần Tin học Tân Dân là doanh nghiệp công nghệ thông tin, chuyên phát triển phần mềm. "
                              "Bạn muốn tìm hiểu về địa chỉ, ban lãnh đạo hay sản phẩm của công ty?";
    for (size_t most : {shortest, size_t(77), size_t(160), size_t(4000)}) {
        std::string rest = whole, joined;
        while (!rest.empty()) {
            const std::string part = piece(rest, most);
            assert(!part.empty() && part.size() <= most && (part[0] & 0xc0) != 0x80);
            joined += (joined.empty() ? "" : " ") + part;
        }
        assert(joined == whole);
    }
    assert(portion("edge-tts/vi-VN-HoaiMyNeural") == 160 && portion("tts-1") > 900);
    assert(tooLong(413, "") && tooLong(502, "{\"error\":{\"message\":\"Bing TTS failed: 413\"}}") && !tooLong(200, "failed: 413") &&
           !tooLong(502, "Bing TTS failed: 429"));

    // WAV and MP3 are told apart whatever was asked, in pieces of any size.
    auto sniff = [](const std::string &data, int piece, Sound::Kind kind, const std::string &expect) {
        Sound s;
        std::string wave, mp3;
        bool on = true;
        for (size_t i = 0; on && i < data.size(); i += piece)
            on = s.feed(data.data() + i, int(std::min<size_t>(piece, data.size() - i)),
                        [&](const char *p, int n) { return wave.append(p, n), true; },
                        [&](const char *p, int n) { return assert(n > 0), mp3.append(p, n), true; });
        assert(s.kind == kind && on == (kind != Sound::Other));
        assert(wave == (kind == Sound::Wave ? expect : "") && mp3 == (kind == Sound::Mp3 ? expect : ""));
    };
    const std::string frames = "\xff\xf3\x64\xc4" + std::string(700, 'x'), tag(300, '\xff');
    for (int piece : {1, 3, 10, 11, 1000}) {
        sniff(file, piece, Sound::Wave, file);
        sniff(frames, piece, Sound::Mp3, frames);
        sniff("\xff\xfb\x90\x64" + frames, piece, Sound::Mp3, "\xff\xfb\x90\x64" + frames);
        sniff(std::string("ID3\4\0\0\0\0\2\x2c", 10) + tag + frames, piece, Sound::Mp3, frames);
        sniff(std::string("ID3\4\0\x10\0\0\2\x2c", 10) + tag + "3DI       " + frames, piece, Sound::Mp3, frames);
        sniff("\xff\xf1\x50\x80 this is AAC", piece, Sound::Other, "");
        sniff("{\"error\":{\"message\":\"no\"}}", piece, Sound::Other, "");
    }
    sniff("RIFF", 1, Sound::Unknown, "");

    // Searching is a tool in the request; its sources are not shown or read.
    const std::string with = Memory{}.request("m", "r", "q", true), without = Memory{}.request("m", "r", "q");
    assert(with == without.substr(0, without.size() - 1) + ",\"tools\":[{\"type\":\"web_search\"}]}");
    assert(plain("Giá tăng ([a.vn](https://a.vn/x)).") == "Giá tăng.");
    assert(plain("Giá tăng ([a.vn](https://a.vn/x), [b.com](http://b.com)) hôm nay") == "Giá tăng hôm nay");
    assert(plain("Giá tăng [a.vn](https://a.vn).") == "Giá tăng.");
    assert(plain("Xem [trang chủ](https://a.vn) nhé") == "Xem trang chủ nhé");
    assert(plain("[a.vn](https://a.vn)") == "" && plain("[a.vn](https://a.vn) Có.") == "Có.");
    assert(plain("Tăng \xee\x88\x80" "cite\xee\x88\x82turn0\xee\x88\x81. Hết") == "Tăng. Hết");
    for (const char *t : {"](http", "[x](http", "([](http)", "\xee\x88\x80", "x](https://a.vn) [", "f(x) [1] (2)"})
        plain(t);
    assert(plain("f(x) [1] (2)") == "f(x) [1] (2)");
    assert(spoken("Xem https://a.vn/b nhé http://c") == "Xem  nhé ");
    for (const auto &p : presets) {
        Config one;
        assert(assign(one, Tts, p.model) && preset(one.tts) == &p - presets);
    }
    assert(preset("tts-1") == -1);

    // On the screen: open the settings, type an address, then a key.
    using namespace desk;
    Screen v;
    Schedule s;
    auto press = [&](desk::Key k) { navigate(v, s, k, 0, 0); };
    press(launch(Page::Talk));
    press(launch(Page::Api));
    assert(v.page == Page::Api && v.from == Page::Talk);
    press(desk::Key::Protocol);
    assert(!v.xiaozhi() || s.data.options.protocol == 1);
    press(plus(desk::Key::Field0, ai::Url));
    assert(v.page == Page::Keys && !strcmp(v.entry.text, "https://"));
    strcpy(v.entry.text, "http://evil.com");
    press(desk::Key::Connect);
    assert(v.entry.invalid && v.page == Page::Keys && v.action == Action::None);
    strcpy(v.entry.text, "https://api.openai.com");
    press(desk::Key::Connect);
    assert(v.page == Page::Api && v.action == Action::Set && v.entry.field == ai::Url);
    v.action = Action::None;
    strcpy(v.api.value[ai::Key], "••••1234");
    press(plus(desk::Key::Field0, ai::Key));
    assert(!v.entry.text[0] && !v.entry.hide); // the mask is not edited as if it were the key
    for (int i = 0; i < 300; i++)
        press(desk::Key::Char0);
    assert(strlen(v.entry.text) == 255);
    press(desk::Key::Back);
    assert(v.page == Page::Api && !v.entry.text[0] && v.action == Action::None);
    // The voices: pick one, or type a name and come back to the list.
    press(desk::Key::Web);
    assert(v.action == Action::Web);
    v.action = Action::None;
    press(plus(desk::Key::Field0, ai::Tts));
    assert(v.page == Page::Voices && v.action == Action::None);
    press(plus(desk::Key::Voice0, 1));
    assert(v.page == Page::Voices && v.action == Action::Set && v.entry.field == ai::Tts &&
           !strcmp(v.entry.text, ai::presets[1].model));
    v.action = Action::None;
    press(desk::Key::Sample);
    assert(v.action == Action::Sample);
    v.action = Action::None;
    for (int field : {int(ai::Tts), int(ai::Voice)}) {
        press(plus(desk::Key::Field0, field));
        assert(v.page == Page::Keys && v.entry.field == field);
        press(desk::Key::Back);
        assert(v.page == Page::Voices);
    }
    press(desk::Key::Back);
    assert(v.page == Page::Api);
    press(desk::Key::Back);
    assert(v.page == Page::Talk);
    press(desk::Key::Forget);
    assert(v.action == Action::Forget);
    puts("Addresses, conversation memory, request bodies, WAV and API settings passed");
}
