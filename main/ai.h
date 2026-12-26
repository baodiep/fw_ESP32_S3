#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Parts of the OpenAI-style assistant that do not touch hardware, so they run
// in the host tests: settings, addresses, the remembered conversation, request
// bodies and the sound readers.
namespace ai {
enum Field { Url, Key, Chat, Voice, VoiceUrl, VoiceKey, Stt, Tts, fields };
// Saved as is, so only append. An empty voice address means the chat address
// and key also serve speech.
struct Config {
    char url[192]{}, key[256]{}, chat[64]{"gpt-4o-mini"}, voice[32]{"alloy"};
    char voiceUrl[192]{}, voiceKey[256]{}, stt[64]{"whisper-1"}, tts[64]{"tts-1"};
    char *text(int i) {
        char *all[] = {url, key, chat, voice, voiceUrl, voiceKey, stt, tts};
        return all[i];
    }
    const char *text(int i) const { return const_cast<Config *>(this)->text(i); }
};
constexpr int room[fields] = {191, 255, 63, 31, 191, 255, 63, 63}; // characters
// Voices to pick instead of typing the speech model, named as 9router does.
struct Preset {
    const char *model, *name, *about;
};
constexpr Preset presets[] = {{"edge-tts/vi-VN-HoaiMyNeural", "Hoài My", "Edge • nữ"},
                              {"edge-tts/vi-VN-NamMinhNeural", "Nam Minh", "Edge • nam"},
                              {"google-tts/vi", "Google Dịch", "Google"},
                              {"selfhosted-tts/vieneu-v4/nho-ngot-ngao", "Ngọt Ngào", "VieNeu Bắc"},
                              {"selfhosted-tts/vieneu-v4/tuong-vy", "Tưởng Vy", "VieNeu Nam"},
                              {"selfhosted-tts/vieneu-v4/dang-quan", "Đăng Quân", "VieNeu Nam"},
                              {"gemini/gemini-2.5-flash-preview-tts/Leda", "Leda", "Gemini • nữ"},
                              {"gemini/gemini-2.5-flash-preview-tts/Puck", "Puck", "Gemini • nam"}};
constexpr int presetCount = sizeof presets / sizeof *presets;
inline int preset(const char *model) { // -1 when typed by hand
    for (int i = 0; i < presetCount; i++)
        if (!strcmp(model, presets[i].model))
            return i;
    return -1;
}
constexpr bool secret(int i) {
    return i == Key || i == VoiceKey;
}
constexpr bool isUrl(int i) {
    return i == Url || i == VoiceUrl;
}

// 10.x, 172.16-31.x, 192.168.x and 127.x, written as four numbers.
inline bool local(const std::string &host) {
    unsigned p[4];
    char rest;
    if (host.find_first_not_of("0123456789.") != std::string::npos ||
        sscanf(host.c_str(), "%3u.%3u.%3u.%3u%c", &p[0], &p[1], &p[2], &p[3], &rest) != 4 || p[0] > 255 ||
        p[1] > 255 || p[2] > 255 || p[3] > 255)
        return false;
    return p[0] == 10 || p[0] == 127 || (p[0] == 172 && p[1] >= 16 && p[1] < 32) || (p[0] == 192 && p[1] == 168);
}
// The base address as typed, tidied: "api.openai.com" and
// "https://api.openai.com/v1/chat/completions" both become
// "https://api.openai.com/v1". Empty when it cannot be used. The key would be
// readable on the way over plain HTTP, so that is only for the local network.
inline std::string address(std::string t) {
    while (!t.empty() && t.back() == ' ')
        t.pop_back();
    t.erase(0, std::min(t.find_first_not_of(' '), t.size()));
    for (unsigned char ch : t)
        if (ch <= 32 || ch > 126 || strchr("@#?\"\\<>", ch))
            return {};
    if (t.find("://") == std::string::npos)
        t = "https://" + t;
    const bool tls = !t.compare(0, 8, "https://");
    if (!tls && t.compare(0, 7, "http://"))
        return {};
    const size_t from = tls ? 8 : 7;
    auto trim = [&] {
        while (t.size() > from && t.back() == '/')
            t.pop_back();
    };
    trim();
    for (const char *tail : {"/chat/completions", "/audio/transcriptions", "/audio/speech"}) {
        size_t n = strlen(tail);
        if (t.size() > from + n && !t.compare(t.size() - n, n, tail))
            t.resize(t.size() - n);
    }
    trim();
    const size_t slash = t.find('/', from);
    std::string host = t.substr(from, slash == std::string::npos ? slash : slash - from);
    host = host.substr(0, host.find(':'));
    if (host.empty() || (!tls && !local(host)))
        return {};
    if (slash == std::string::npos)
        t += "/v1";
    return t.size() <= size_t(room[Url]) ? t : std::string{};
}
// Stores a typed value. Empty clears it. False leaves the setting unchanged.
inline bool assign(Config &c, int i, const char *text) {
    if (i < 0 || i >= fields)
        return false;
    std::string t = text;
    if (isUrl(i)) {
        if (t.empty() || t == "https://" || t == "http://")
            t.clear();
        else if ((t = address(t)).empty())
            return false;
    } else {
        while (!t.empty() && t.back() == ' ')
            t.pop_back();
        t.erase(0, std::min(t.find_first_not_of(' '), t.size()));
        for (unsigned char ch : t)
            if (ch < 32 || ch > 126 || (secret(i) && ch == 32))
                return false;
    }
    if (t.size() > size_t(room[i]))
        return false;
    memset(c.text(i), 0, room[i] + 1);
    memcpy(c.text(i), t.data(), t.size());
    return true;
}
inline bool ready(const Config &c) {
    return c.url[0] && c.chat[0];
}

// Cuts to `most` bytes without splitting a character.
inline std::string clip(std::string t, size_t most) {
    if (t.size() > most) {
        while (most && (t[most] & 0xc0) == 0x80)
            --most;
        t.resize(most);
    }
    return t;
}
// Keeps text the packed font can draw: drops emoji (4-byte UTF-8), the
// variation selector and zero-width joiner that come with them.
inline void clean(const char *in, char *out, size_t cap) {
    size_t n = 0;
    for (auto p = reinterpret_cast<const unsigned char *>(in); *p && n + 4 < cap;) {
        int len = *p < 0x80 ? 1 : *p >= 0xf0 ? 4 : *p >= 0xe0 ? 3 : 2;
        bool skip = len == 4 || (len == 3 && ((p[0] == 0xef && p[1] == 0xb8 && p[2] == 0x8f) ||
                                              (p[0] == 0xe2 && p[1] == 0x80 && p[2] == 0x8d)));
        for (int i = 0; i < len && *p; ++i, ++p)
            if (!skip)
                out[n++] = char(*p);
    }
    out[n] = 0;
}
// Drops the sources a web search adds: "([vnexpress.net](https://...))" and
// the marks between U+E200 and U+E201. Other links keep their words.
inline std::string unlinked(std::string t) {
    auto drop = [&](size_t from, size_t to) { // and the space before a full stop
        while (from && t[from - 1] == ' ' && (to >= t.size() || strchr(" .,;:!?)\n", t[to])))
            --from;
        t.erase(from, to - from);
        return from;
    };
    for (size_t at; (at = t.find("\xee\x88\x80")) != std::string::npos;) {
        const size_t end = t.find("\xee\x88\x81", at);
        drop(at, end == std::string::npos ? t.size() : end + 3);
    }
    for (size_t at = 0; (at = t.find("](http", at)) != std::string::npos;) {
        const size_t open = at ? t.rfind('[', at - 1) : std::string::npos, end = t.find(')', at);
        if (open == std::string::npos || end == std::string::npos) {
            ++at;
            continue;
        }
        const std::string words = t.substr(open + 1, at - open - 1);
        const bool source = words.find(' ') == std::string::npos && words.find('.') != std::string::npos;
        if (!source && !(open && t[open - 1] == '(')) {
            t.replace(open, end + 1 - open, words);
            at = open + words.size();
            continue;
        }
        t.erase(open, end + 1 - open);
        at = open;
        // The brackets go with the last source inside them.
        const size_t left = t.find_last_not_of(" ,;", open ? open - 1 : 0), right = t.find_first_not_of(" ,;", open);
        if (open && left != std::string::npos && right != std::string::npos && t[left] == '(' && t[right] == ')')
            at = drop(left, right + 1);
        else if (!open || t[open - 1] == ' ')
            at = drop(open, open);
    }
    return t;
}
// An answer ready to show and to read aloud: no reasoning block, Markdown
// marks or line breaks.
inline std::string plain(std::string t) {
    for (size_t at; (at = t.find("<think>")) != std::string::npos;) {
        size_t end = t.find("</think>", at);
        t.erase(at, end == std::string::npos ? end : end + 8 - at);
    }
    t = unlinked(std::move(t));
    std::string out;
    for (char ch : t) {
        if (ch == '*' || ch == '#' || ch == '`')
            continue;
        if ((unsigned char)ch <= 32)
            ch = ' ';
        if (ch != ' ' || (!out.empty() && out.back() != ' '))
            out += ch;
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}
inline std::string quote(const std::string &t) {
    std::string out = "\"";
    for (unsigned char ch : t) {
        if (ch == '"' || ch == '\\')
            out += '\\', out += char(ch);
        else if (ch < 32) {
            char hex[8];
            snprintf(hex, sizeof hex, "\\u%04x", unsigned(ch));
            out += hex;
        } else
            out += char(ch);
    }
    return out + "\"";
}

// What was said so far. The oldest exchanges go first when it gets long, so a
// request stays small and cheap. Held in RAM only.
class Memory {
    struct Turn {
        std::string asked, answered;
    };
    std::vector<Turn> turns;

  public:
    static constexpr size_t most = 10, bytes = 8000;
    int size() const { return int(turns.size()); }
    void clear() { turns.clear(); }
    void add(const std::string &asked, const std::string &answered) {
        turns.push_back({clip(asked, 800), clip(answered, 1600)});
        size_t sum = 0;
        for (const auto &t : turns)
            sum += t.asked.size() + t.answered.size();
        while (turns.size() > most || sum > bytes) {
            sum -= turns[0].asked.size() + turns[0].answered.size();
            turns.erase(turns.begin());
        }
    }
    // The body of a chat request: instructions, the earlier exchanges in
    // order, then the new question. With `search` the service may look on the
    // web by itself before it answers, as Codex does behind 9router.
    std::string request(const char *model, const std::string &rules, const std::string &question,
                        bool search = false) const {
        std::string out = "{\"model\":" + quote(model) + ",\"stream\":false,\"messages\":[";
        auto say = [&](const char *role, const std::string &text) {
            if (out.back() == '}')
                out += ',';
            out += std::string("{\"role\":\"") + role + "\",\"content\":" + quote(text) + "}";
        };
        say("system", rules);
        for (const auto &t : turns) {
            say("user", t.asked);
            say("assistant", t.answered);
        }
        say("user", question);
        return out + (search ? "],\"tools\":[{\"type\":\"web_search\"}]}" : "]}");
    }
};

// 9router's transcription through a Codex account answers 400 to any hint.
inline bool takesLanguage(const std::string &model) {
    return model != "cx/transcribe" && model != "codex/transcribe";
}
// Some speech services put the text into XML as it is, where these break it.
// Nobody wants an address spelled out either.
inline std::string spoken(std::string t) {
    for (const char *scheme : {"https://", "http://"})
        for (size_t at; (at = t.find(scheme)) != std::string::npos;)
            t.erase(at, std::min(t.find(' ', at), t.size()) - at);
    std::string out;
    for (char ch : t)
        if (ch == '&')
            out += " và ";
        else
            out += ch == '<' || ch == '>' ? ' ' : ch;
    return out;
}

// How many bytes to read aloud per request. Bing, behind Edge TTS, answers 413
// to a few sentences at once; other services take the whole answer.
constexpr size_t shortest = 40;
inline size_t portion(const std::string &model) {
    return model.compare(0, 8, "edge-tts") ? 4000 : 160;
}
// Takes the next part of at most `most` bytes off `text`: up to the end of a
// sentence if one fits, else a comma, else a space, never inside a letter.
inline std::string piece(std::string &text, size_t most) {
    text.erase(0, std::min(text.find_first_not_of(' '), text.size()));
    size_t cut = text.size();
    if (cut > most) {
        cut = 0;
        for (const char *marks : {".!?", ",;:", ""}) {
            for (size_t i = 1; i <= most && !cut; i++) {
                const size_t at = most + 1 - i; // text[at] is the space after it
                if (text[at] == ' ' && (!*marks || strchr(marks, text[at - 1])))
                    cut = at;
            }
            if (cut)
                break;
        }
        if (!cut)
            cut = clip(text, most).size();
    }
    std::string out = text.substr(0, cut);
    text.erase(0, cut);
    text.erase(0, std::min(text.find_first_not_of(' '), text.size()));
    return out;
}
// Some routers wrap the refusal: "502: Bing TTS failed: 413".
inline bool tooLong(int status, const std::string &answer) {
    return status == 413 || (status >= 400 && (answer.find("failed: 413") != std::string::npos ||
                                               answer.find("too long") != std::string::npos));
}

// Form around a 16 kHz mono recording: `head`, the samples, then `tail`.
struct Form {
    static constexpr const char *type = "multipart/form-data; boundary=desk7f3a91c2e5b8";
    std::string head, tail;
    Form(const char *model, uint32_t bytes) {
        const std::string edge = "--desk7f3a91c2e5b8";
        auto field = [&](const char *name, const char *value) {
            head += edge + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + value + "\r\n";
        };
        field("model", model);
        if (takesLanguage(model))
            field("language", "vi");
        field("response_format", "json");
        head += edge + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"question.wav\"\r\n"
                       "Content-Type: audio/wav\r\n\r\n";
        auto number = [&](uint32_t v, int n) {
            for (; n--; v >>= 8)
                head += char(v & 255);
        };
        head += "RIFF";
        number(36 + bytes, 4);
        head += "WAVEfmt ";
        number(16, 4), number(1, 2), number(1, 2), number(16000, 4), number(32000, 4), number(2, 2), number(16, 2);
        head += "data";
        number(bytes, 4);
        tail = "\r\n" + edge + "--\r\n";
    }
};

// Tells WAV from MP3 by the first bytes, since services answer with either
// whatever was asked, and passes the sound on without an ID3 tag.
class Sound {
    std::string head;
    uint32_t skip = 0;

  public:
    enum Kind { Unknown, Wave, Mp3, Other } kind = Unknown;
    // Both sinks: bool(const char *, int). False when there is no use in more.
    template <class W, class M> bool feed(const char *p, int n, W &&wave, M &&mp3) {
        auto pass = [&](const char *q, int m) {
            if (kind == Wave)
                return bool(wave(q, m));
            const int drop = int(std::min<uint32_t>(skip, uint32_t(m)));
            skip -= drop;
            return m == drop || bool(mp3(q + drop, m - drop));
        };
        if (kind == Unknown) {
            const int take = std::min(n, 10 - int(head.size()));
            head.append(p, take);
            p += take, n -= take;
            if (head.size() < 10)
                return true;
            auto b = [&](int i) { return uint8_t(head[i]); };
            if (!head.compare(0, 4, "RIFF"))
                kind = Wave;
            else if (!head.compare(0, 3, "ID3")) {
                kind = Mp3; // seven bits a byte, and maybe a footer
                skip = 10 + ((b(6) & 127u) << 21 | (b(7) & 127u) << 14 | (b(8) & 127u) << 7 | (b(9) & 127u)) +
                       (b(5) & 16 ? 10 : 0);
            } else
                kind = b(0) == 255 && (b(1) & 0xe0) == 0xe0 && (b(1) & 6) ? Mp3 : Other;
            if (kind == Other || !pass(head.data(), 10))
                return false;
        }
        return kind != Other && (!n || pass(p, n));
    }
};

// Reads a WAV as it arrives, in pieces of any size. Streamed files carry a
// wrong length, so the sound simply runs to the end.
class Wav {
    std::string head;
    uint8_t part[4];
    int have = 0;
    uint32_t left = 0;
    static uint32_t number(const char *p, int n) {
        uint32_t v = 0;
        while (n--)
            v = v << 8 | uint8_t(p[n]);
        return v;
    }

  public:
    int rate = 0, channels = 0;
    bool bad = false, sound = false;
    // sink(const int16_t *frame, int frames) gets one frame at a time.
    template <class Sink> bool feed(const char *p, int n, Sink &&sink) {
        while (n > 0 && !sound && !bad) {
            head += *p++, --n;
            if (head.size() == 12 && (head.compare(0, 4, "RIFF") || head.compare(8, 4, "WAVE")))
                bad = true;
            // Chunks after the first 12 bytes: name, length, content.
            for (size_t at = 12; !bad && at + 8 <= head.size();) {
                uint32_t size = number(&head[at + 4], 4);
                if (!head.compare(at, 4, "data")) {
                    sound = rate > 0;
                    bad = !sound;
                    left = size && size < 0x7fffffff ? size : UINT32_MAX;
                    break;
                }
                if (size > 4096) {
                    bad = true;
                    break;
                }
                if (at + 8 + size > head.size())
                    break;
                if (!head.compare(at, 4, "fmt ") && size >= 16) {
                    const char *f = &head[at + 8];
                    const uint32_t kind = number(f, 2);
                    channels = int(number(f + 2, 2)), rate = int(number(f + 4, 4));
                    bad = (kind != 1 && kind != 0xfffe) || channels < 1 || channels > 2 || rate < 8000 ||
                          rate > 48000 || number(f + 14, 2) != 16;
                }
                at += 8 + size + (size & 1);
            }
            bad |= head.size() > 8192;
        }
        for (; n > 0 && sound && !bad && left; --n, --left) {
            part[have++] = uint8_t(*p++);
            if (have == channels * 2) {
                int16_t frame[2];
                memcpy(frame, part, have);
                have = 0;
                sink(frame, 1);
            }
        }
        return !bad;
    }
};
} // namespace ai
