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

// "2048": slide every tile on a wide 5 x 4 board; equal neighbours merge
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

// Shikaku: cut the square into rectangles, each around one number that equals
// its area. Areas are kept as cells, sizes at least one.
struct Area {
    uint8_t x{}, y{}, w{}, h{};
    bool has(int cx, int cy) const { return cx >= x && cy >= y && cx < x + w && cy < y + h; }
    bool meets(const Area &o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
    int size() const { return w * h; }
};
// Counts solutions up to `limit` without recursion, always placing the number
// with the fewest rectangles left.
class Cutter {
    static constexpr int most = 50, room = 400; // numbers are 2 or more, on at most 100 cells
    Area cut[room];
    uint16_t first[most + 1], at[most], placed[most], full, taken[10];
    uint8_t order[most];
    bool used[most];

    static int line(const Area &a) { return ((1 << a.w) - 1) << a.x; }
    bool free(const Area &a) const {
        for (int y = a.y; y < a.y + a.h; y++)
            if (taken[y] & line(a))
                return false;
        return true;
    }
    void flip(const Area &a) {
        for (int y = a.y; y < a.y + a.h; y++)
            taken[y] ^= line(a);
    }

  public:
    // Returns limit when the search is cut short, so callers stay safe.
    int solve(const uint8_t *clue, int n, int limit, int steps) {
        int count = 0, cuts = 0;
        for (int i = 0; i < n * n; i++) {
            const int area = clue[i], cx = i % n, cy = i / n;
            if (!area)
                continue;
            if (count == most)
                return limit;
            first[count++] = uint16_t(cuts);
            for (int w = 1; w <= n; w++) {
                const int h = area / w;
                if (area % w || h > n)
                    continue;
                for (int y = std::max(0, cy - h + 1); y <= std::min(cy, n - h); y++)
                    for (int x = std::max(0, cx - w + 1); x <= std::min(cx, n - w); x++) {
                        int inside = 0;
                        for (int j = y; j < y + h; j++)
                            for (int k = x; k < x + w; k++)
                                inside += clue[j * n + k] != 0;
                        if (inside != 1)
                            continue;
                        if (cuts == room)
                            return limit;
                        cut[cuts++] = {uint8_t(x), uint8_t(y), uint8_t(w), uint8_t(h)};
                    }
            }
        }
        first[count] = uint16_t(cuts);
        full = uint16_t((1 << n) - 1);
        memset(taken, 0, sizeof taken);
        memset(used, 0, sizeof used);
        int depth = 0, found = 0;
        bool down = true;
        for (;;) {
            if (!steps--)
                return limit;
            if (down && depth == count) {
                if (++found >= limit)
                    return found;
                down = false;
            } else if (down) {
                uint16_t reach[10];
                memcpy(reach, taken, sizeof reach);
                int best = -1, fewest = room + 1;
                for (int i = 0; i < count && fewest; i++) {
                    if (used[i])
                        continue;
                    int live = 0;
                    for (int k = first[i]; k < first[i + 1]; k++)
                        if (free(cut[k])) {
                            ++live;
                            for (int y = cut[k].y; y < cut[k].y + cut[k].h; y++)
                                reach[y] |= line(cut[k]);
                        }
                    if (live < fewest)
                        fewest = live, best = i;
                }
                down = fewest > 0;
                for (int y = 0; y < n; y++)
                    down = down && reach[y] == full; // no cell is out of reach
                if (down) {
                    order[depth] = uint8_t(best);
                    at[depth] = first[best];
                    placed[depth++] = room;
                    used[best] = true;
                }
            }
            if (!depth)
                return found;
            const int d = depth - 1, i = order[d];
            if (placed[d] != room)
                flip(cut[placed[d]]);
            while (at[d] < first[i + 1] && !free(cut[at[d]]))
                ++at[d];
            down = at[d] < first[i + 1];
            if (down) {
                placed[d] = at[d]++;
                flip(cut[placed[d]]);
            } else {
                used[i] = false;
                --depth;
            }
        }
    }
};

struct Shikaku {
    static constexpr int levels = 3, most = 50;
    static constexpr int sizes[levels] = {6, 8, 10};
    uint8_t clue[100]{}, n = 6;
    Area drawn[most]{}, trial{}; // `trial` follows the finger, w is 0 when there is none
    uint8_t count{}, level{}, startX{}, startY{};
    bool started{}, solved{};

    // Cuts the square at random. False when a single cell is left over.
    bool split(Random &r) {
        uint16_t taken[10]{};
        const int largest = n == 6 ? 6 : n == 8 ? 9 : 12;
        memset(clue, 0, sizeof clue);
        count = 0;
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                if (taken[y] >> x & 1)
                    continue;
                int wide = 1, shapes = 0;
                while (x + wide < n && !(taken[y] >> (x + wide) & 1))
                    ++wide;
                auto fits = [&](int w, int h) { return w * h > 1 && w * h <= largest; };
                for (int w = 1; w <= wide; w++)
                    for (int h = 1; h <= n - y; h++)
                        shapes += fits(w, h);
                if (!shapes || count == most)
                    return false;
                int pick = r.below(shapes);
                for (int w = 1; w <= wide; w++)
                    for (int h = 1; h <= n - y; h++)
                        if (fits(w, h) && !pick--) {
                            drawn[count++] = {uint8_t(x), uint8_t(y), uint8_t(w), uint8_t(h)};
                            for (int j = y; j < y + h; j++)
                                taken[j] |= ((1 << w) - 1) << x;
                        }
            }
        return true;
    }
    // Returns the number of puzzles tried; the one kept has one solution.
    int begin(uint32_t seed) {
        static Cutter cutter; // about 2 KB, kept off the task stack
        Random r(seed);
        n = uint8_t(sizes[level]);
        for (int tried = 1;; tried++) {
            while (!split(r))
                ;
            for (int i = 0; i < count; i++) {
                const Area &a = drawn[i];
                clue[(a.y + r.below(a.h)) * n + a.x + r.below(a.w)] = uint8_t(a.size());
            }
            if (cutter.solve(clue, n, 2, 400) != 1)
                continue;
            clear();
            started = true;
            return tried;
        }
    }
    void clear() {
        count = 0;
        trial = {};
        solved = false;
    }
    // One number inside, and it is the area.
    bool fits(const Area &a) const {
        int found = 0, value = 0;
        for (int y = a.y; y < a.y + a.h; y++)
            for (int x = a.x; x < a.x + a.w; x++)
                if (clue[y * n + x])
                    ++found, value = clue[y * n + x];
        return found == 1 && value == a.size();
    }
    int at(int x, int y) const { // the drawn rectangle over a cell, or -1
        for (int i = 0; i < count; i++)
            if (drawn[i].has(x, y))
                return i;
        return -1;
    }
    // The finger goes down, moves and lifts. Cells outside are brought inside.
    void press(int x, int y) {
        if (solved || !started)
            return;
        startX = uint8_t(std::clamp(x, 0, n - 1)), startY = uint8_t(std::clamp(y, 0, n - 1));
        trial = {startX, startY, 1, 1};
    }
    bool drag(int x, int y) { // true when the rectangle changed
        if (!trial.w)
            return false;
        x = std::clamp(x, 0, n - 1), y = std::clamp(y, 0, n - 1);
        const Area was = trial;
        trial = {uint8_t(std::min<int>(x, startX)), uint8_t(std::min<int>(y, startY)),
                 uint8_t(std::abs(x - startX) + 1), uint8_t(std::abs(y - startY) + 1)};
        return memcmp(&was, &trial, sizeof was) != 0;
    }
    void lift() {
        if (!trial.w)
            return;
        const Area a = trial;
        trial = {};
        int kept = 0;
        for (int i = 0; i < count; i++) // a new one replaces what it touches; a tap only removes
            if (!drawn[i].meets(a))
                drawn[kept++] = drawn[i];
        count = uint8_t(kept);
        if (a.size() > 1 && count < most)
            drawn[count++] = a;
        int covered = 0;
        solved = true;
        for (int i = 0; i < count; i++) {
            covered += drawn[i].size();
            solved = solved && fits(drawn[i]);
        }
        solved = solved && covered == n * n;
    }
};
} // namespace games
