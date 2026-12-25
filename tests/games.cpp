#include "desk.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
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

    // Sudoku: valid, one solution, solvable to the end at every level.
    games::Solver solver;
    for (uint32_t seed = 1; seed <= 60; seed++) {
        games::Sudoku g;
        g.level = uint8_t(seed % 3);
        g.begin(seed * 7919);
        int clues = 0;
        for (int i = 0; i < 81; i++) {
            clues += g.given[i] != 0;
            assert(!g.conflict(i));
        }
        assert(clues >= (g.level == 0 ? 42 : g.level == 1 ? 34 : 28) && clues <= 45);
        uint8_t answer[81];
        memcpy(answer, g.given, 81);
        assert(solver.solve(answer, 2) == 1);
        for (int i = 0; i < 81; i++)
            if (!g.given[i]) {
                assert(!g.solved);
                g.selected = int8_t(i);
                g.put(answer[i]);
            }
        assert(g.solved);
        g.put(1);
        assert(!memcmp(g.value, answer, 81)); // a finished puzzle stays put
    }
    uint8_t empty[81]{};
    assert(solver.solve(empty, 2) == 2);
    uint8_t bad[81]{5, 5};
    assert(solver.solve(bad, 2) == 0);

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
    go(launch(Page::Sudoku));
    assert(v.sudoku.started);
    int cell = 0;
    while (v.sudoku.given[cell])
        cell++;
    go(plus(Key::Cell0, cell));
    go(plus(Key::Digit1, 6));
    assert(v.sudoku.value[cell] == 7);
    go(Key::New);
    assert(v.sure && v.sudoku.value[cell] == 7);
    go(Key::Erase);
    assert(!v.sure && !v.sudoku.value[cell]);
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
