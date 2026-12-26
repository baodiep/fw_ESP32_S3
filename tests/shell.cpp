// A scripted finger taps, drags and swipes through the whole interface.
#include "shell.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>
using namespace desk;
struct Fake : Host {
    int64_t clock = 1000;
    int frames = 0, turn = 0;
    std::vector<uint16_t> panel = std::vector<uint16_t>(480 * 320);
    int64_t ms() override { return clock; }
    void show(const uint16_t *frame, int t, bool all) override {
        assert(all || t == turn); // a turn repaints everything
        turn = t;
        memcpy(panel.data(), frame, panel.size() * 2);
    }
    void present(const Motion &m, int t) override {
        assert(t == turn && m.W * m.H == 480 * 320);
        for (int y = 0; y < m.H; y++)
            composeRow(m, y, &panel[y * m.W]);
        clock += 25;
        ++frames;
    }
};
int main() {
    std::ifstream f("main/deskfont.bin", std::ios::binary);
    std::vector<unsigned char> font(std::istreambuf_iterator<char>(f), {});
    assert(!font.empty());
    std::vector<uint16_t> a(480 * 320), b(480 * 320), wall(480 * 320), truth(480 * 320);
    static Screen v{};
    static Schedule s{};
    Fake host;
    v.now.tm_year = 126, v.now.tm_mon = 11, v.now.tm_mday = 25, v.now.tm_wday = 5, v.now.tm_hour = 9;
    v.clockReady = v.online = true;
    snprintf(v.wifi.current, sizeof v.wifi.current, "Nha Tang 2");
    snprintf(v.update.running, sizeof v.update.running, "0.7.0");
    const int64_t epoch = 1798164000;
    Shell shell(v, s, host, a.data(), b.data(), wall.data(), font.data(), font.size());
    shell.begin();
    auto loop = [&](bool down, int x, int y) {
        host.clock += 12;
        shell.update(shell.touch(down, x, y, host.clock, epoch));
    };
    // What is on the display is exactly the current page drawn from scratch.
    auto same = [&] {
        if (v.page == Page::About)
            shell.update(true); // it shows the speed of the transition that just ended
        draw(v, wall.data(), truth.data(), font.data(), font.size());
        if (truth != host.panel) {
            int i = 0;
            while (truth[i] == host.panel[i])
                i++;
            fprintf(stderr, "turn %d page %d home %d sheet %d: picture differs at %d,%d\n", v.extras.turn, int(v.page), v.home,
                   v.sheet, i % v.width(), i / v.width());
            assert(false);
        }
    };
    auto rest = [&] {
        for (int i = 0; i < 6; i++)
            loop(false, 0, 0);
        assert(!shell.dragging() && v.pressed == Key::None);
        same();
    };
    auto tap = [&](Key key) {
        Zone z;
        assert(spot(v, key, z));
        for (int i = 0; i < 4; i++)
            loop(true, z.x + z.w / 2 + i, z.y + z.h / 2 - i); // a slightly shaky finger
        rest();
    };
    auto drag = [&](int x0, int y0, int x1, int y1, int steps = 12, bool lift = true) {
        for (int i = 0; i <= steps; i++)
            loop(true, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps);
        if (lift)
            rest();
    };
    for (int turn = 0; turn < 4; turn++) {
        assert(v.extras.turn == turn && v.page == Page::Home && v.home == 0);
        const int W = v.width(), H = v.height();
        same();
        // Pages follow the finger; a short drag returns, a long or quick one turns.
        drag(W / 2, 100, W / 2 - 60, 104, 30);
        assert(v.home == 0);
        drag(W * 3 / 4, 100, W / 4, 110);
        assert(v.home == 1);
        drag(W * 3 / 4, 100, W / 4, 110); // there is no third page
        assert(v.home == 1);
        drag(W / 3, 100, W / 3 + 90, 100, 4);
        assert(v.home == 0);
        drag(W * 3 / 4, 100, W / 4, 110);
        // Every app opens from its icon, and closes by Back or by a swipe up.
        for (Page p : {Page::Timer, Page::Calendar, Page::Merge, Page::Shikaku, Page::Weather, Page::Money, Page::Calc, Page::Wifi, Page::Rest, Page::Update,
                       Page::Talk, Page::Alarms, Page::Radio, Page::Settings}) {
            int before = host.frames;
            tap(launch(p));
            assert(v.page == p && host.frames > before + 3);
            tap(Key::Back);
            assert(v.page == Page::Home && v.home == 1);
            tap(launch(p));
            const int x = p == Page::Merge && W > H ? 400 : W / 2;
            drag(x, H - 4, x, H - 40, 20); // too short
            assert(v.page == p || p == Page::Shikaku);
            if (v.page == p)
                drag(x, H - 4, x, H / 3);
            assert(v.page == Page::Home);
        }
        // The control centre over the home page and over an app.
        drag(W / 2, 3, W / 2, H - 60);
        assert(v.sheet && v.visible() == Page::Sheet);
        const auto was = s.data.options;
        Zone z;
        assert(spot(v, Key::Volume, z));
        drag(z.x + 20, z.y + 20, z.x + z.w - 2, z.y + 30);
        assert(s.data.options.volume == 100 && v.sheet && s.dirty);
        assert(spot(v, Key::Light, z));
        drag(z.x + z.w / 2, z.y + 20, z.x - 60, z.y + 20);
        assert(s.data.options.brightness == 10 && s.data.valid());
        s.data.options = was;
        tap(Key::Theme);
        assert(s.data.options.light && v.sheet);
        tap(Key::Theme);
        drag(W / 2, H - 20, W / 2, 60);
        assert(!v.sheet && v.page == Page::Home);
        tap(launch(Page::Settings));
        tap(launch(Page::Display));
        drag(W / 2, 3, W / 2, H - 60);
        tap(launch(Page::Wifi));
        assert(v.page == Page::Wifi && !v.sheet && v.from == Page::Home);
        tap(Key::Hidden);
        assert(v.page == Page::Keys);
        for (int cell : {0, 9, 15, 25})
            tap(plus(Key::Char0, cell));
        assert(!strcmp(v.entry.text, "qphb"));
        tap(Key::Erase);
        assert(!strcmp(v.entry.text, "qph"));
        tap(Key::Back);
        tap(Key::Back);
        // Holding a button repeats it.
        tap(launch(Page::Settings));
        tap(Key::Back);
        tap(launch(Page::Alarms));
        tap(plus(Key::Edit0, 0));
        assert(spot(v, Key::More, z));
        const int minute = v.edit.minute;
        for (int i = 0; i < 100; i++)
            loop(true, z.x + 20, z.y + 20);
        rest();
        assert(v.edit.minute - minute > 6 && v.edit.minute - minute < 12);
        tap(Key::Back);
        tap(Key::Back);
        // A drag on the Shikaku board draws, also from the top edge; a tap removes.
        drag(W / 2, H - 4, W / 2, H / 3);
        assert(v.page == Page::Home);
        tap(launch(Page::Shikaku));
        {
            const Square q = shikakuBoard(v);
            drag(q.x + 5, q.y + 5, q.x + q.size + 5, q.y + 2 * q.size + 5);
            assert(v.page == Page::Shikaku && !v.sheet && v.shikaku.count == 1 && v.shikaku.drawn[0].w == 2 &&
                   v.shikaku.drawn[0].h == 3);
            drag(q.x + 5, q.y + 5, q.x + 6, q.y + 6);
            assert(!v.shikaku.count);
            drag(q.x + q.size * 5 + 5, q.y + 5, W + 40, -20); // off the board
            assert(v.shikaku.count <= 1 && v.page == Page::Shikaku);
        }
        tap(Key::Back);
        // Swipes on the merge board play; they never leave the game.
        if (v.home == 0)
            drag(W * 3 / 4, 100, W / 4, 110);
        tap(launch(Page::Merge));
        const Board board = mergeBoard(v);
        const int cx = board.x + board.dx * 2, cy = board.y + board.dy * 2;
        for (int i = 0; i < 12; i++) {
            const uint32_t seed = v.seed = v.seed * 48271 % 2147483647;
            (void)seed;
            const int dx[] = {-90, 0, 90, 0}, dy[] = {0, 90, 0, -90};
            drag(cx, cy, cx + dx[i % 4], cy + dy[i % 4]);
            assert(v.page == Page::Merge && !v.sheet);
        }
        drag(cx, board.y + 4, cx, cy);
        assert(!v.sheet);
        tap(Key::Back);
        // The calendar turns months by a sideways swipe.
        tap(launch(Page::Calendar));
        drag(W * 3 / 4, 200, W / 4, 200);
        assert(v.month == 1);
        tap(Key::Prev);
        tap(Key::Back);
        // The Ask button works while held, and only then.
        tap(launch(Page::Talk));
        assert(spot(v, Key::Ask, z));
        loop(true, z.x + 50, z.y + 20);
        assert(shell.asking);
        loop(true, z.x + 50, z.y - 90); // sliding off does not cut a question
        assert(shell.asking);
        rest();
        assert(!shell.asking);
        // An alarm in the middle of a drag takes over at once.
        drag(W / 2, H - 4, W / 2, H / 2, 6, false);
        assert(shell.dragging());
        v.ringing = s.data.ringing = 2;
        loop(true, W / 2, H / 2 + 1);
        assert(!shell.dragging());
        same();
        loop(true, W / 2, H / 2 + 60);
        for (int i = 0; i < 6; i++)
            loop(false, 0, 0);
        assert(v.visible() == Page::Alert);
        loop(true, 50, 50);
        v.ringing = s.data.ringing;
        assert(!v.ringing);
        rest();
        assert(v.page == Page::Talk);
        // The resting screen: one touch wakes it and does nothing else.
        v.resting = true;
        shell.update(true);
        same();
        loop(true, z.x + 50, z.y + 20);
        assert(!v.resting && !shell.asking);
        rest();
        assert(v.page == Page::Talk);
        tap(Key::Back);
        drag(W / 4, 100, W * 3 / 4, 110);
        // Turn the screen from the control centre, then close it there.
        drag(W / 2, 3, W / 2, H - 60);
        tap(Key::Turn);
        drag(v.width() / 2, v.height() - 30, v.width() / 2, 40);
    }
    assert(v.extras.turn == 0 && !shell.clipped);
    // Random touches never leave the picture out of step with the state.
    uint32_t r = 12345;
    auto roll = [&](int n) { return int((r = r * 1664525 + 1013904223) >> 8) % n; };
    for (int i = 0; i < 3000; i++) {
        const int W = v.width(), H = v.height(), x = roll(W), y = roll(4) ? roll(H) : roll(2) ? 2 : H - 3;
        v.seed = r;
        drag(x, y, roll(3) ? x : roll(W), roll(3) ? y : roll(H), 1 + roll(9), false);
        for (int j = 0; j < 5; j++)
            loop(false, 0, 0);
        v.update.state = Upgrade::Idle;
        v.action = Action::None;
        same();
        assert(s.data.valid() && v.extras.valid() && v.home < homePages && !shell.asking);
    }
    assert(!shell.clipped);
    printf("Taps, drags, transitions and random touches passed (%d frames)\n", host.frames);
}
