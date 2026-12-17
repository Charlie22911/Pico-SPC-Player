#include "display/display_palette.h"

#include <assert.h>
#include <stdio.h>
#include <stddef.h>

int main(void) {
    const display_palette_region_t regions[] = {{14, 388, 256, 12}, {14, 126, 256, 256}};
    assert(display_palette_classify(14, 126, 256, 256, regions, 2) == DISPLAY_PALETTE_SECONDARY);
    assert(display_palette_classify(12, 124, 260, 260, regions, 2) == DISPLAY_PALETTE_MIXED);
    assert(display_palette_classify(280, 124, 170, 256, regions, 2) == DISPLAY_PALETTE_PRIMARY);
    assert(display_palette_classify(14, 382, 256, 6, regions, 2) == DISPLAY_PALETTE_PRIMARY);
    assert(display_palette_classify(14, 388, 256, 12, regions, 2) == DISPLAY_PALETTE_SECONDARY);
    assert(display_palette_classify(0, 0, 450, 600, regions, 2) == DISPLAY_PALETTE_MIXED);
    assert(display_palette_classify(14, 126, 256, 256, NULL, 0) == DISPLAY_PALETTE_PRIMARY);

    uint32_t primary[256];
    uint32_t secondary[256];
    for (uint32_t i = 0; i < 256; ++i) {
        primary[i] = 0x10000000u + i;
        secondary[i] = 0x20000000u + i;
    }
    uint32_t even, odd;
    display_palette_pair(&even, &odd, primary, 0x12, 0x34);
    assert(even == 0x10000013u && odd == 0x10000024u);
    display_palette_pair(&odd, &even, secondary, 0x34, 0x12);
    assert(even == 0x20000042u && odd == 0x20000031u);
    puts("Display palette regions and landscape pairs OK");
    return 0;
}
