#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

// Two number games. Pure logic: the host tests play them.
namespace games {
struct Random {
    uint32_t state = 1;
    explicit Random(uint32_t seed) : state(seed ? seed : 1) {}
    uint32_t next() {
        state ^= state << 13;
        state ^= state >> 17;
        return state ^= state << 5;
    }
    int below(int n) { return int((uint64_t(next()) * n) >> 32); }
};

// "Gộp số": slide every tile on a wide 5 x 4 board; equal neighbours merge
// and double. Each move adds a tile. One move can be taken back.
enum class Way : uint8_t { Left, Right, Up, Down };
struct Merge {
    static constexpr int cols = 5, rows = 4;
    uint8_t cell[rows][cols]{}; // 0 is empty, n shows 2^n
    uint32_t score{};
    bool over{}, started{}, canUndo{};
    uint8_t before[rows][cols]{};
    uint32_t beforeScore{};

    void spawn(Random &r) {
        int empty = 0;
        for (auto &line : cell)
            for (auto c : line)
                empty += !c;
        if (!empty)
            return;
        int pick = r.below(empty);
        for (auto &line : cell)
            for (auto &c : line)
                if (!c && !pick--) {
                    c = r.below(10) ? 1 : 2;
                    return;
                }
    }
    bool stuck() const {
        for (int y = 0; y < rows; y++)
            for (int x = 0; x < cols; x++)
                if (!cell[y][x] || (x + 1 < cols && cell[y][x] == cell[y][x + 1]) ||
                    (y + 1 < rows && cell[y][x] == cell[y + 1][x]))
                    return false;
        return true;
    }
    void begin(uint32_t seed) {
        *this = Merge{};
        Random r(seed);
        spawn(r);
        spawn(r);
        started = true;
    }
    bool move(Way way, uint32_t seed) {
        if (!started || over)
            return false;
        Merge old = *this;
        bool across = way == Way::Left || way == Way::Right;
        bool back = way == Way::Right || way == Way::Down;
        int length = across ? cols : rows;
        for (int i = 0; i < (across ? rows : cols); i++) {
            auto at = [&](int k) -> uint8_t & {
                int j = back ? length - 1 - k : k;
                return across ? cell[i][j] : cell[j][i];
            };
            int out = 0;
            bool open = false; // the tile at out - 1 may still merge
            for (int k = 0; k < length; k++) {
                uint8_t v = at(k);
                if (!v)
                    continue;
                at(k) = 0;
                if (open && at(out - 1) == v) {
                    score += 1u << ++at(out - 1);
                    open = false;
                } else {
                    at(out++) = v;
                    open = true;
                }
            }
        }
        if (!memcmp(cell, old.cell, sizeof cell))
            return false;
        memcpy(before, old.cell, sizeof before);
        beforeScore = old.score;
        canUndo = true;
        Random r(seed);
        spawn(r);
        over = stuck();
        return true;
    }
    void undo() {
        if (!canUndo)
            return;
        memcpy(cell, before, sizeof cell);
        score = beforeScore;
        over = canUndo = false;
    }
};

// Counts solutions up to `limit` without recursion, always filling the cell
// with the fewest candidates. The first solution stays in `grid`.
class Solver {
    uint16_t row[9], col[9], box[9], left[81];
    uint8_t order[81], work[81];

    int candidates(int i) const { return 511 & ~(row[i / 9] | col[i % 9] | box[i / 27 * 3 + i % 9 / 3]); }
    void flip(int i, int bit) {
        row[i / 9] ^= bit;
        col[i % 9] ^= bit;
        box[i / 27 * 3 + i % 9 / 3] ^= bit;
    }

  public:
    // Returns limit when the search is cut short, so callers stay safe.
    int solve(uint8_t *grid, int limit, Random *shuffle = nullptr, int steps = 20000) {
        memset(row, 0, sizeof row);
        memset(col, 0, sizeof col);
        memset(box, 0, sizeof box);
        memcpy(work, grid, 81);
        for (int i = 0; i < 81; i++)
            if (work[i]) {
                int bit = 1 << (work[i] - 1);
                if (!(candidates(i) & bit))
                    return 0;
                flip(i, bit);
            }
        int depth = 0, found = 0;
        bool down = true;
        for (;;) {
            if (!steps--)
                return limit;
            if (down) {
                int best = -1, fewest = 10;
                for (int i = 0; i < 81 && fewest > 1; i++)
                    if (!work[i])
                        if (int n = __builtin_popcount(candidates(i)); n < fewest)
                            fewest = n, best = i;
                if (best < 0) {
                    if (!found++)
                        memcpy(grid, work, 81);
                    if (found >= limit)
                        return found;
                    down = false;
                    continue;
                }
                order[depth] = uint8_t(best);
                left[depth++] = uint16_t(candidates(best));
            }
            if (!depth)
                return found;
            int i = order[depth - 1];
            if (work[i]) {
                flip(i, 1 << (work[i] - 1));
                work[i] = 0;
            }
            int mask = left[depth - 1];
            if (!mask) {
                --depth;
                down = false;
                continue;
            }
            int skip = shuffle ? shuffle->below(__builtin_popcount(mask)) : 0;
            int pick = mask;
            while (skip--)
                pick &= pick - 1;
            pick &= -pick;
            left[depth - 1] = uint16_t(mask ^ pick);
            work[i] = uint8_t(__builtin_ctz(pick) + 1);
            flip(i, pick);
            down = true;
        }
    }
};

struct Sudoku {
    static constexpr int levels = 3;
    uint8_t given[81]{}, value[81]{};
    int8_t selected = -1;
    uint8_t level{}; // for the next puzzle: easy, medium, hard
    bool started{}, solved{};

    void begin(uint32_t seed) {
        static Solver solver; // about 370 bytes, kept off the task stack
        static constexpr int clues[levels] = {42, 34, 28};
        Random r(seed);
        uint8_t full[81]{}, order[81];
        while (!solver.solve(full, 1, &r) || !full[80])
            memset(full, 0, sizeof full);
        memcpy(given, full, 81);
        for (int i = 0; i < 81; i++)
            order[i] = uint8_t(i);
        for (int i = 80; i > 0; i--)
            std::swap(order[i], order[r.below(i + 1)]);
        int left = 81;
        for (int i = 0; i < 81 && left > clues[level]; i++) {
            uint8_t kept = given[order[i]], probe[81];
            given[order[i]] = 0;
            memcpy(probe, given, 81);
            if (solver.solve(probe, 2, nullptr, 3000) == 1)
                --left;
            else
                given[order[i]] = kept; // the puzzle needs this clue
        }
        memcpy(value, given, 81);
        selected = -1;
        started = true;
        solved = false;
    }
    // The same digit twice in a row, column or box.
    bool conflict(int i) const {
        if (!value[i])
            return false;
        for (int j = 0; j < 81; j++)
            if (j != i && value[j] == value[i] &&
                (j / 9 == i / 9 || j % 9 == i % 9 || (j / 27 == i / 27 && j % 9 / 3 == i % 9 / 3)))
                return true;
        return false;
    }
    void put(int digit) {
        if (solved || selected < 0 || given[selected])
            return;
        value[selected] = value[selected] == digit ? 0 : uint8_t(digit);
        solved = true;
        for (int i = 0; i < 81; i++)
            solved = solved && value[i] && !conflict(i);
    }
};
} // namespace games
