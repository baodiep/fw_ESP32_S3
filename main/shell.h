#pragma once
#include "stage.h"
#include "ui.h"
#include <cmath>
// Turns finger positions into taps, drags and page changes, and plays the
// transitions. No hardware here: tests drive it with a scripted finger.
struct Host {
    virtual int64_t ms() = 0;
    // Shows a finished picture; `all` when the display holds something else.
    virtual void show(const uint16_t *frame, int turn, bool all) = 0;
    virtual void present(const Motion &motion, int turn) = 0;
    virtual ~Host() = default;
};
class Shell {
  public:
    // Four pictures of 480 x 320 pixels: two frames, the wallpaper, a spare.
    Shell(desk::Screen &v, desk::Schedule &s, Host &host, uint16_t *a, uint16_t *b, uint16_t *wall,
          const unsigned char *font, size_t length)
        : v(v), s(s), host(host), now(a), next(b), wall(wall), font(font), length(length) {}

    bool asking{};    // the on-screen Ask button is held
    int clipped{};    // captions that did not fit, for the tests
    bool dragging() const { return mode == Mode::Drag; }
    bool touching() const { return down; }

    void begin() {
        v.info = s.data;
        repaintWall();
        paint(v, now);
        host.show(now, v.extras.turn, true);
        note();
    }
    // Call on every loop with the finger's state. True when something changed.
    bool touch(bool on, int x, int y, int64_t ms, int64_t epoch) {
        if (on) {
            seen = ms;
            if (!down)
                return press(x, y, ms, epoch);
            return move(x, y, ms, epoch);
        }
        // Contacts can drop out for one report; a lift lasts longer than that.
        if (!down || ms - seen < 30)
            return false;
        return lift(ms, epoch);
    }
    // Shows the current state: a transition when the page changed, otherwise
    // only the parts that differ.
    void update(bool dirty) {
        using namespace desk;
        const Page page = v.visible();
        if (mode == Mode::Drag) {
            if (page == shown.page)
                return; // drawn again when the finger lifts
            mode = Mode::Dead; // an alarm interrupts the drag
            v.info = s.data;
            paint(v, now);
            host.show(now, v.extras.turn, true);
            note();
            return;
        }
        const bool light = s.data.options.light;
        if (v.extras.turn != shown.turn) {
            v.info = s.data;
            repaintWall();
            paint(v, now);
            host.show(now, v.extras.turn, true);
            note();
            return;
        }
        if (light != shown.light) {
            v.info = s.data;
            repaintWall();
            run(Motion::Fade, 1);
            return;
        }
        if (page == shown.page && v.home == shown.home) {
            if (dirty) {
                v.info = s.data;
                paint(v, now);
                host.show(now, v.extras.turn, false);
            }
            return;
        }
        v.info = s.data;
        const Page was = shown.page;
        auto solo = [](Page p) { return p == Page::Alert || p == Page::Saver; };
        if (solo(page) || solo(was))
            run(Motion::Fade, 1);
        else if (page == Page::Sheet)
            run(Motion::Sheet, 1);
        else if (was == Page::Sheet)
            leave(Motion::Sheet);
        else if (page == Page::Home && was == Page::Home)
            run(Motion::Pager, v.home > shown.home ? 1 : -1);
        else if (was == Page::Home) {
            origin(page, v);
            run(Motion::Zoom, 1);
        } else if (page == Page::Home) {
            origin(was, v);
            leave(Motion::Zoom);
        } else
            run(Motion::Push, depth(page) >= depth(was) ? 1 : -1);
    }

  private:
    enum class Mode : uint8_t { Idle, Press, Drag, Hold, Repeat, Slide, Draw, Dead };
    desk::Screen &v;
    desk::Schedule &s;
    Host &host;
    uint16_t *now, *next, *wall;
    const unsigned char *font;
    size_t length;
    Motion motion{};
    Mode mode{};
    bool down{};
    int startX{}, startY{}, lastX{}, lastY{};
    int64_t seen{}, started{}, again{};
    Zone zone{};
    struct Sample {
        int64_t ms;
        int x, y;
    } trail[6]{};
    int trailed{};
    struct Shown {
        desk::Page page;
        uint8_t home, turn;
        bool light;
    } shown{};
    enum class Goal : uint8_t { Page, Open, Close, Home } goal{};
    float from{}; // motion.t when the drag began: 0 to open, 1 to close
    static inline desk::Screen ghost; // the state on the other side of a drag

    static int depth(desk::Page p) {
        using desk::Page;
        switch (p) {
        case Page::Home: return 0;
        case Page::Alarm: case Page::Display: case Page::Rest: case Page::Update: case Page::About: case Page::Wifi:
        case Page::Api: case Page::Cities: case Page::Kinds:
            return 2;
        case Page::Voices: return 3;
        case Page::Keys: return 4;
        default: return 1;
        }
    }
    void note() { shown = {v.visible(), v.home, v.extras.turn, bool(s.data.options.light)}; }
    void repaintWall() { paintWall(wall, v.width(), v.height(), s.data.options.light); }
    void paint(const desk::Screen &screen, uint16_t *to) { clipped += draw(screen, wall, to, font, length); }
    void prepare(Motion::Kind kind, int dir, const uint16_t *under, const uint16_t *over) {
        motion.kind = kind, motion.dir = dir;
        motion.W = v.width(), motion.H = v.height();
        motion.under = under, motion.over = over, motion.wall = wall;
        motion.top = 24, motion.bottom = v.height() - 90; // status bar, dots and dock stay
    }
    // The app's icon on the home page, or the middle when it has none there.
    void origin(desk::Page page, const desk::Screen &screen) {
        using namespace desk;
        ghost = screen;
        ghost.page = Page::Home;
        ghost.sheet = ghost.resting = false;
        ghost.ringing = ghost.missed = 0;
        if (page == Page::Alarm)
            page = Page::Alarms;
        if (page == Page::Display || (screen.from == Page::Settings && screen.page != Page::Home))
            page = Page::Settings;
        if (page == Page::Cities)
            page = Page::Weather;
        if (page == Page::Kinds)
            page = Page::Money;
        if (page == Page::Keys)
            page = screen.entry.field >= 0 ? Page::Api : Page::Wifi;
        if (page == Page::Api || page == Page::Voices)
            page = screen.from == Page::Settings ? Page::Settings : Page::Talk;
        Zone z;
        motion.iw = tileSize;
        if (spot(ghost, launch(page), z))
            motion.ix = z.x + (z.w - tileSize) / 2, motion.iy = z.y + 2;
        else
            motion.ix = (v.width() - tileSize) / 2, motion.iy = (v.height() - tileSize) / 2;
    }
    void settle(float to) {
        const float a = motion.t, span = std::fabs(to - a);
        const int64_t t0 = host.ms();
        const float duration = 90 + (motion.kind == Motion::Zoom ? 190 : 150) * span;
        int frames = 0;
        for (;;) {
            const int64_t past = host.ms() - t0;
            const float p = std::min(1.f, past / duration), q = 1 - p;
            motion.t = p >= 1 ? to : a + (to - a) * (1 - q * q * q);
            host.present(motion, v.extras.turn);
            ++frames;
            if (p >= 1) {
                if (past > 0 && frames > 2)
                    v.fps = int(frames * 1000 / past);
                return;
            }
        }
    }
    // Forward: the new picture comes over the current one.
    void run(Motion::Kind kind, int dir) {
        paint(v, next);
        prepare(kind, dir, now, next);
        motion.t = 0;
        settle(1);
        std::swap(now, next);
        host.show(now, v.extras.turn, true);
        note();
    }
    // Backward: the current picture goes away and uncovers the new one.
    void leave(Motion::Kind kind) {
        paint(v, next);
        prepare(kind, 1, next, now);
        motion.t = 1;
        settle(0);
        std::swap(now, next);
        host.show(now, v.extras.turn, true);
        note();
    }
    bool slide(int x) {
        int percent = std::clamp((x - zone.x - 6) * 100 / std::max(1, zone.w - 12), 0, 100);
        auto &o = s.data.options;
        const auto before = o;
        if (zone.key == desk::Key::Volume)
            o.volume = uint8_t(percent);
        else
            o.brightness = uint8_t(std::max(10, percent));
        return !(o == before);
    }
    bool press(int x, int y, int64_t ms, int64_t epoch) {
        using namespace desk;
        down = true;
        startX = lastX = x, startY = lastY = y;
        started = ms;
        trailed = 0;
        const Page page = v.visible();
        if (page == Page::Alert || page == Page::Saver) {
            mode = Mode::Dead;
            if (page == Page::Alert)
                s.dismiss();
            v.resting = false; // this touch only wakes the screen
            return true;
        }
        if (page == Page::Shikaku && !v.shikaku.solved && shikakuBoard(v).has(x, y)) {
            const Square b = shikakuBoard(v);
            mode = Mode::Draw;
            v.shikaku.press((x - b.x) / b.size, (y - b.y) / b.size);
            return true;
        }
        zone = find(v, x, y);
        const Key key = zone.key;
        mode = Mode::Press;
        if (key == Key::Ask) {
            mode = Mode::Hold;
            asking = true;
        } else if (slides(key)) {
            mode = Mode::Slide;
            return slide(x);
        } else if (repeats(key)) {
            mode = Mode::Repeat;
            again = ms + 450;
            navigate(v, s, key, ms, epoch);
        } else if (page == Page::Keys && (within(key, Key::Char0, 30) >= 0 || key == Key::Erase)) {
            mode = Mode::Repeat;
            again = key == Key::Erase ? ms + 450 : INT64_MAX;
            navigate(v, s, key, ms, epoch);
        }
        v.pressed = key;
        return key != Key::None;
    }
    void begin(Goal what, Motion::Kind kind, int dir, float at) {
        using namespace desk;
        goal = what;
        from = motion.t = at;
        v.pressed = Key::None;
        v.info = s.data;
        ghost = v;
        if (what == Goal::Page)
            ghost.home = uint8_t(v.home + dir);
        if (what == Goal::Open)
            ghost.sheet = true;
        if (what == Goal::Close)
            ghost.sheet = false;
        if (what == Goal::Home)
            ghost.page = Page::Home;
        paint(ghost, next);
        if (what == Goal::Home)
            origin(v.page, v);
        if (at > 0)
            prepare(kind, dir, next, now);
        else
            prepare(kind, dir, now, next);
        mode = Mode::Drag;
    }
    bool move(int x, int y, int64_t ms, int64_t epoch) {
        using namespace desk;
        const bool moved = x != lastX || y != lastY;
        lastX = x, lastY = y;
        if (!trailed || ms - trail[(trailed - 1) % 6].ms >= 12)
            trail[trailed++ % 6] = {ms, x, y};
        const int dx = x - startX, dy = y - startY, far = std::max(std::abs(dx), std::abs(dy));
        const bool across = std::abs(dx) > std::abs(dy);
        switch (mode) {
        case Mode::Slide:
            return moved && slide(x);
        case Mode::Draw: {
            const Square b = shikakuBoard(v);
            return moved && v.shikaku.drag(std::max(0, x - b.x) / b.size, std::max(0, y - b.y) / b.size);
        }
        case Mode::Repeat:
            if (ms < again)
                return false;
            again = ms + 90;
            navigate(v, s, zone.key, ms, epoch);
            return true;
        case Mode::Press: {
            if (far < 12)
                return false;
            const int W = v.width(), H = v.height();
            const Page page = v.visible();
            if (page == Page::Merge && mergeBoard(v).has(startX, startY)) {
                if (far < 30)
                    return false;
                mode = Mode::Dead;
                navigate(v, s, across ? (dx < 0 ? Key::SlideLeft : Key::SlideRight)
                                      : (dy < 0 ? Key::SlideUp : Key::SlideDown), ms, epoch);
                return true;
            }
            const bool busy = page == Page::Update && v.update.busy();
            if (page == Page::Sheet && !across && dy < 0)
                begin(Goal::Close, Motion::Sheet, 1, 1);
            else if (page != Page::Sheet && !busy && !across && dy > 0 && startY < 30)
                begin(Goal::Open, Motion::Sheet, 1, 0);
            else if (page != Page::Sheet && page != Page::Home && !busy && !across && dy < 0 && startY >= H - 26)
                begin(Goal::Home, Motion::Zoom, 1, 1);
            else if (page == Page::Home && across && v.home + (dx < 0 ? 1 : -1) >= 0 &&
                     v.home + (dx < 0 ? 1 : -1) < homePages)
                begin(Goal::Page, Motion::Pager, dx < 0 ? 1 : -1, 0);
            else {
                if (far < 24)
                    return false; // a shaky tap is still a tap
                mode = Mode::Dead;
                v.pressed = Key::None;
                const Key key = page == Page::Calendar && across ? (dx < 0 ? Key::Next : Key::Prev)
                                : page == Page::Wifi && !across  ? (dy < 0 ? Key::Down : Key::Up)
                                                                 : Key::None;
                navigate(v, s, key, ms, epoch);
                return true;
            }
            (void)W;
            return follow(true);
        }
        case Mode::Drag:
            return follow(moved);
        default:
            return false;
        }
    }
    // Moves the picture with the finger.
    bool follow(bool moved) {
        if (!moved)
            return false;
        const float w = v.width(), h = v.height();
        const int dx = lastX - startX, dy = lastY - startY;
        float t = 0;
        switch (goal) {
        case Goal::Page: t = -dx * motion.dir / w; break;
        case Goal::Open: t = dy / (h * .8f); break;
        case Goal::Close: t = 1 + dy / (h * .8f); break;
        case Goal::Home: t = 1 + dy / (h * .9f); break;
        }
        motion.t = std::clamp(t, 0.f, 1.f);
        host.present(motion, v.extras.turn);
        return false; // already on screen
    }
    bool lift(int64_t ms, int64_t epoch) {
        using namespace desk;
        down = false;
        const Mode was = mode;
        mode = Mode::Idle;
        const Key key = v.pressed;
        v.pressed = Key::None;
        if (was == Mode::Hold) {
            asking = false;
            return true;
        }
        if (was == Mode::Draw) {
            v.shikaku.lift();
            v.sure = false;
            return true;
        }
        if (was == Mode::Slide) {
            s.dirty = true; // written once, when the finger lifts
            return true;
        }
        if (was == Mode::Press) {
            navigate(v, s, key, ms, epoch);
            return true;
        }
        if (was != Mode::Drag)
            return true;
        // Speed over the last samples, in pixels per millisecond.
        const int count = std::min(trailed, 6);
        float speed = 0;
        if (count > 1) {
            const auto &a = trail[(trailed - count) % 6], &b = trail[(trailed - 1) % 6];
            const float dt = std::max<int64_t>(1, b.ms - a.ms);
            speed = goal == Goal::Page ? -(b.x - a.x) * motion.dir / dt : (b.y - a.y) / dt;
        }
        // Forward is towards the other picture, whichever way that is.
        const bool closing = from > 0;
        const float done = closing ? 1 - motion.t : motion.t, pace = closing ? -speed : speed;
        const bool commit = pace > .35f || (done > .3f && pace > -.2f);
        settle(commit ? 1 - from : from);
        if (!commit) {
            host.show(now, v.extras.turn, true);
            return true;
        }
        std::swap(now, next);
        host.show(now, v.extras.turn, true);
        if (goal == Goal::Page)
            v.home = ghost.home;
        if (goal == Goal::Open)
            v.sheet = true;
        if (goal == Goal::Close)
            v.sheet = false;
        if (goal == Goal::Home)
            navigate(v, s, Key::Home, ms, epoch);
        note();
        return true;
    }
};
