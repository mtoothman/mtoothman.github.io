/* Falling-sand simulation, compiled to WebAssembly without libc.
 *
 * A cell is one byte:
 *   bits 0-2  material
 *   bits 3-6  shade, fixed when the grain is created
 *   bit  7    flow direction (water only)
 *
 * To add a material: extend the enum, add a row to BASE, add a case in step(),
 * and add a button in index.html.
 */
#include <stdint.h>

#define EXPORT(name) __attribute__((export_name(#name)))
#define MAX_CELLS (512 * 512)
#define WATER_REACH 5 /* cells that water can flow sideways per step */

enum { EMPTY, SAND, WATER, STONE, MATERIALS };

/* red, green, blue, brightness variation */
static const uint8_t BASE[MATERIALS][4] = {
    [EMPTY] = {207, 227, 232, 0},
    [SAND] = {217, 160, 60, 34},
    [WATER] = {43, 111, 158, 10},
    [STONE] = {77, 70, 80, 14},
};

static uint8_t cells[MAX_CELLS];
static uint8_t moved[MAX_CELLS]; /* tick in which the cell last moved */
static uint32_t pixels[MAX_CELLS];
static uint32_t palette[MATERIALS][16];
static int width, height;
static uint8_t tick;
static uint32_t seed = 2463534242u;

static uint32_t rnd(void) { /* xorshift32 */
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

static int material(uint8_t cell) { return cell & 7; }
static int inside(int x, int y) { return x >= 0 && x < width && y >= 0 && y < height; }

EXPORT(cells_ptr) uint8_t *cells_ptr(void) { return cells; }
EXPORT(pixels_ptr) uint32_t *pixels_ptr(void) { return pixels; }

/* Sets the grid size and clears it. Returns 0 if the size is not supported. */
EXPORT(init) int init(int w, int h) {
    if (w < 1 || h < 1 || w > MAX_CELLS || h > MAX_CELLS / w) return 0;
    width = w;
    height = h;
    for (int i = 0; i < MAX_CELLS; i++) cells[i] = EMPTY;

    for (int m = 0; m < MATERIALS; m++) {
        for (int s = 0; s < 16; s++) {
            uint32_t color = 0xff000000u; /* opaque; canvas pixels are RGBA bytes */
            for (int c = 0; c < 3; c++) {
                int v = BASE[m][c] + (s - 8) * BASE[m][3] / 8;
                v = v < 0 ? 0 : v > 255 ? 255 : v;
                color |= (uint32_t)v << (8 * c);
            }
            palette[m][s] = color;
        }
    }
    return 1;
}

/* Sand sinks through water. Everything else moves only into empty cells. */
static int can_enter(int mover, int x, int y) {
    if (!inside(x, y)) return 0;
    int target = material(cells[y * width + x]);
    return target == EMPTY || (mover == SAND && target == WATER);
}

static void swap(int a, int b) {
    uint8_t t = cells[a];
    cells[a] = cells[b];
    cells[b] = t;
    moved[a] = moved[b] = tick;
}

/* Tries straight down, then the two diagonals in random order. */
static int fall(int mover, int x, int y) {
    int i = y * width + x;
    if (can_enter(mover, x, y + 1)) {
        swap(i, i + width);
        return 1;
    }
    int dir = rnd() & 1 ? 1 : -1;
    for (int k = 0; k < 2; k++, dir = -dir) {
        /* The side cell must also be open, or grains leak through corners. */
        if (can_enter(mover, x + dir, y) && can_enter(mover, x + dir, y + 1)) {
            swap(i, i + width + dir);
            return 1;
        }
    }
    return 0;
}

static void flow(int x, int y) {
    int i = y * width + x;
    int dir = cells[i] & 0x80 ? 1 : -1;
    int n = 0;
    while (n < WATER_REACH && can_enter(WATER, x + dir * (n + 1), y)) {
        n++;
        if (can_enter(WATER, x + dir * n, y + 1)) break; /* stop at a drop */
    }
    if (n) swap(i, i + dir * n);
    else cells[i] ^= 0x80; /* blocked: turn around */
}

/* Advances one step. Rows run bottom to top so a grain falls once per step. */
EXPORT(step) void step(void) {
    tick++;
    for (int y = height - 1; y >= 0; y--) {
        int reverse = rnd() & 1; /* alternate to avoid a sideways bias */
        for (int k = 0; k < width; k++) {
            int x = reverse ? width - 1 - k : k;
            int i = y * width + x;
            int m = material(cells[i]);
            if (m == EMPTY || moved[i] == tick) continue;
            switch (m) {
            case SAND: fall(SAND, x, y); break;
            case WATER: if (!fall(WATER, x, y)) flow(x, y); break;
            }
        }
    }
}

static void dab(int cx, int cy, int r, int m) {
    for (int y = cy - r; y <= cy + r; y++) {
        for (int x = cx - r; x <= cx + r; x++) {
            int dx = x - cx, dy = y - cy;
            if (!inside(x, y) || dx * dx + dy * dy > r * r) continue;
            uint8_t *cell = &cells[y * width + x];
            int loose = m == SAND || m == WATER;
            /* Loose materials are sprinkled into empty space only. */
            if (loose && (material(*cell) != EMPTY || rnd() % 8)) continue;
            *cell = m == EMPTY ? EMPTY : (uint8_t)(m | ((rnd() >> 8 & 31) << 3));
        }
    }
}

/* Paints a stroke from (x0, y0) to (x1, y1) with a round brush. */
EXPORT(paint) void paint(int x0, int y0, int x1, int y1, int r, int m) {
    if (m < 0 || m >= MATERIALS) return;
    int dx = x1 - x0, dy = y1 - y0;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int n = ax > ay ? ax : ay;
    for (int k = 0; k <= n; k++)
        dab(x0 + (n ? dx * k / n : 0), y0 + (n ? dy * k / n : 0), r, m);
}

EXPORT(render) void render(void) {
    for (int i = 0; i < width * height; i++)
        pixels[i] = palette[material(cells[i])][cells[i] >> 3 & 15];
}
