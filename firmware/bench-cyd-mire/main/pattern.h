#include <stdint.h>
static inline uint16_t pixel(int x, int y) {
    static const uint16_t bands[] = {0xf800, 0x07e0, 0x001f};
    static const uint8_t letters[][5] = {{6,5,6,5,5}, {5,5,5,5,2}, {6,5,6,5,6}};
    if (x < 2 || x >= 318 || y < 2 || y >= 238) return 0xffff;
    if (x >= 8 && y >= 8 && x + y < 32) return 0xffff;
    int b = x < 107 ? 0 : x < 213 ? 1 : 2;
    int dx = x - (45 + 106*b), dy = y - 108;
    if (dx >= 0 && dx < 18 && dy >= 0 && dy < 30 &&
        (letters[b][dy/6] & (4 >> (dx/6)))) return 0;
    return bands[b];
}