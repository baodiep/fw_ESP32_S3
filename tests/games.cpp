#include "desk.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <vector>
using namespace desk;
using games::Merge;
using games::Way;
static void set(Merge &m, int row, std::initializer_list<int> v) {
    int x = 0;
    for (int n : v)
        m.cell[row][x++] = uint8_t(n);
}
static int tiles(const Merge &m) {
    int n = 0;
    for (auto &line : m.cell)
        for (auto c : line)
            n += c != 0;
    return n;
}
int main() {
    // Merging: each tile joins once per move, nearest the wall first.
    Merge m;
    m.begin(7);
    assert(tiles(m) == 2);
    m = Merge{};
    m.started = true;
    set(m, 0, {1, 1, 1, 1, 2});
    assert(m.move(Way::Left, 5) && m.cell[0][0] == 2 && m.cell[0][1] == 2 && m.cell[0][2] == 2);
    assert(m.score == 8 && tiles(m) == 4);
    m.undo();
    assert(m.score == 0 && tiles(m) == 5 && !m.canUndo);
    assert(m.move(Way::Right, 5) && m.cell[0][4] == 2 && m.cell[0][3] == 2 && m.cell[0][2] == 2);
    m = Merge{};
    m.started = true;
    m.cell[0][3] = m.cell[2][3] = 4;
    assert(m.move(Way::Down, 5) && m.cell[3][3] == 5 && m.score == 32);
    m = Merge{};
    m.started = true;
    set(m, 0, {1, 2});
    assert(!m.move(Way::Left, 5) && !m.move(Way::Up, 5) && tiles(m) == 2); // nothing moved, no new tile
    // Random play always ends, and only when no move is left.
    for (uint32_t seed = 1; seed <= 200; seed++) {
        games::Random r(seed);
        m.begin(r.next());
        int moves = 0;
        while (!m.over) {
            assert(++moves < 20000);
            m.move(Way(r.below(4)), r.next());
        }
        assert(m.stuck() && tiles(m) == 20);
    }

    // Shikaku: one solution at every level; the test finds it on its own.
    games::Cutter cutter;
    for (uint32_t seed = 1; seed <= 150; seed++) {
        games::Shikaku g;
        g.level = uint8_t(seed % 3);
        g.begin(seed * 7919);
        const int n = g.n;
        assert(n == games::Shikaku::sizes[g.level] && g.started && !g.solved && !g.count);
        int sum = 0;
        for (int i = 0; i < n * n; i++)
            sum += g.clue[i], assert(g.clue[i] != 1);
        assert(sum == n * n && cutter.solve(g.clue, n, 2, 100000) == 1);
        // Fill from the first open cell; count every way to finish.
        int ways = 0;
        std::vector<games::Area> path, answer;
        std::function<void()> fill = [&] {
            int at = 0;
            auto covered = [&](int c) {
                for (auto &a : path)
                    if (a.has(c % n, c / n))
                        return true;
                return false;
            };
            while (at < n * n && covered(at))
                ++at;
            if (at == n * n) {
                ++ways, answer = path;
                return;
            }
            for (int w = 1; w <= n - at % n; w++)
                for (int h = 1; h <= n - at / n && w * h <= 12; h++) {
                    games::Area a{uint8_t(at % n), uint8_t(at / n), uint8_t(w), uint8_t(h)};
                    bool open = g.fits(a);
                    for (auto &o : path)
                        open = open && !a.meets(o);
                    if (open)
                        path.push_back(a), fill(), path.pop_back();
                }
        };
        if (n < 10 || seed < 40)
            fill(), assert(ways == 1);
        for (auto &a : answer) { // drawn from the far corner
            assert(!g.solved);
            g.press(a.x + a.w - 1, a.y + a.h - 1);
            g.drag(a.x, a.y);
            g.lift();
        }
        assert(answer.empty() || (g.solved && g.count == int(answer.size())));
        const int kept = g.count;
        g.press(0, 0), g.lift();
        assert(g.count == kept); // a finished puzzle stays put
    }
    const uint8_t loose[9] = {0, 0, 0, 0, 9, 0, 0, 0, 0}, wrong[9] = {5, 0, 0, 0, 0, 0, 0, 0, 4}, two[4] = {2, 0, 0, 2};
    assert(cutter.solve(loose, 3, 2, 1000) == 1 && cutter.solve(wrong, 3, 2, 1000) == 0 && cutter.solve(two, 2, 2, 1000) == 2);
    {
        games::Shikaku g;
        g.begin(3);
        g.press(0, 0), assert(g.drag(9, 1) && g.trial.w == 6 && g.trial.h == 2 && !g.drag(7, 1)); // stops at the edge
        g.lift();
        assert(g.count == 1 && g.at(5, 1) == 0 && g.at(0, 2) < 0);
        g.press(3, 1), g.drag(3, 3), g.lift(); // replaces what it touches
        assert(g.count == 1 && g.at(0, 0) < 0 && g.at(3, 3) == 0);
        g.press(3, 2), g.lift();
        assert(!g.count);
    }

    Screen v{};
    Schedule s{};
    auto go = [&](Key k) { navigate(v, s, k, 0, 0); };
    go(launch(Page::Radio));
    go(plus(Key::Station0, 4));
    assert(v.tuned == 4);
    go(plus(Key::Station0, 2));
    assert(v.tuned == 2);
    go(Key::Back);
    assert(v.page == Page::Home && v.tuned == 2); // keeps playing on other pages
    go(launch(Page::Radio));
    go(plus(Key::Station0, 2));
    assert(v.tuned == -1);
    go(Key::Back);
    go(launch(Page::Merge));
    assert(v.page == Page::Merge && v.merge.started);
    v.merge = Merge{};
    v.merge.started = true;
    set(v.merge, 0, {3, 3});
    go(Key::SlideLeft);
    assert(v.merge.score == 16 && v.extras.best == 0);
    go(Key::New); // asks first
    assert(v.sure && v.merge.score == 16 && v.extras.best == 16 && v.extrasDirty);
    go(Key::New);
    assert(!v.sure && v.merge.score == 0);
    go(Key::Back);
    go(launch(Page::Shikaku));
    assert(v.shikaku.started && v.shikaku.n == 6);
    go(Key::Level); // nothing drawn yet: the new size at once
    assert(v.shikaku.n == 8);
    v.shikaku.press(0, 0), v.shikaku.drag(1, 1), v.shikaku.lift();
    go(Key::Level);
    assert(v.shikaku.n == 8 && v.shikaku.level == 2 && v.shikaku.count == 1);
    go(Key::New);
    assert(v.sure && v.shikaku.count == 1);
    go(Key::Clear);
    assert(!v.sure && !v.shikaku.count);
    go(Key::New);
    assert(v.shikaku.n == 10);
    go(Key::Back);
    go(launch(Page::Rest));
    go(plus(Key::Rest0, 0));
    assert(v.extras.rest == 0 && v.extras.valid());
    go(Key::RestNow);
    assert(v.visible() == Page::Saver);
    v.ringing = 1;
    assert(v.visible() == Page::Alert); // an alarm shows over the resting screen
    puts("Games, radio page and resting screen tests passed");
}
