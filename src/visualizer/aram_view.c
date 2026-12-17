#include "aram_view.h"
#include "visual_request.h"

#include <stddef.h>
#include <string.h>
#if PICO_SPC_UART_PERFORMANCE
#include "pico/time.h"
static uint32_t scale_max_us;
#endif

static uint8_t pair_colors[64], pair_keep[64], pair_fade[256];
static bool activity_tables_ready;

static uint8_t activity_color(uint8_t activity) {
    static const uint8_t colors[8] = {
        UI_COLOR_INACTIVE, UI_COLOR_READ, UI_COLOR_WRITE, 11u, UI_COLOR_EXECUTE, 12u, 13u, 14u,
    };
    return colors[activity & 7u];
}

static uint8_t fade_color(uint8_t color) {
    if (color == UI_COLOR_INACTIVE)
        return UI_COLOR_INACTIVE;
    return color == 15u ? UI_COLOR_INACTIVE : 15u;
}

static void prepare_activity_tables(void) {
    if (activity_tables_ready)
        return;
    for (unsigned code = 0u; code < 64u; ++code) {
        const unsigned left = (code & 1u) | ((code >> 1u) & 2u) | ((code >> 2u) & 4u);
        const unsigned right = ((code >> 1u) & 1u) | ((code >> 2u) & 2u) | ((code >> 3u) & 4u);
        pair_colors[code] = (uint8_t)((left ? (unsigned)activity_color((uint8_t)left) << 4u : 0u) |
                                      (right ? (unsigned)activity_color((uint8_t)right) : 0u));
        pair_keep[code] = (uint8_t)((left ? 0u : 0xf0u) | (right ? 0u : 0x0fu));
    }
    for (unsigned old = 0u; old < 256u; ++old)
        pair_fade[old] =
            (uint8_t)(fade_color((uint8_t)(old >> 4u)) << 4u | fade_color((uint8_t)(old & 15u)));
    activity_tables_ready = true;
}

void aram_view_init(aram_view_t *view) {
    if (view == NULL)
        return;
    memset(view, 0, sizeof(*view));
    memset(view->pixels, 0xaa, sizeof(view->pixels));
}

void aram_view_apply(aram_view_t *view, const aram_activity_snapshot_t *snapshot) {
    if (view == NULL || snapshot == NULL || !snapshot->held)
        return;
    if (!view->valid || view->kind != ARAM_VIEW_ACTIVITY ||
        view->generation != snapshot->generation) {
        memset(view->pixels, 0xaa, sizeof(view->pixels));
    }
    prepare_activity_tables();
    const uint8_t *read = snapshot->read, *write = snapshot->write, *execute = snapshot->execute;
    uint8_t *destination = view->pixels;
    for (uint32_t byte = 0u; byte < ARAM_ACTIVITY_BITMAP_BYTES; ++byte, destination += 4u) {
        unsigned r = read[byte], w = write[byte], e = execute[byte];
        if ((r | w | e) == 0u) {
            uint32_t old;
            memcpy(&old, destination, sizeof(old));
            if (old != 0xaaaaaaaau)
                for (unsigned pair = 0u; pair < 4u; ++pair)
                    destination[pair] = pair_fade[destination[pair]];
            continue;
        }
        for (unsigned pair = 0u; pair < 4u; ++pair) {
            const unsigned code = (r & 3u) | ((w & 3u) << 2u) | ((e & 3u) << 4u);
            destination[pair] =
                (uint8_t)((pair_fade[destination[pair]] & pair_keep[code]) | pair_colors[code]);
            r >>= 2u;
            w >>= 2u;
            e >>= 2u;
        }
    }
    view->generation = snapshot->generation;
    view->sequence = snapshot->sequence;
    view->request = snapshot->request;
    view->kind = ARAM_VIEW_ACTIVITY;
    view->valid = true;
}

uint8_t aram_voice_color(uint8_t mask) {
    static const uint8_t colors[8] = {6u, 7u, 8u, 9u, 12u, 11u, 13u, 4u};
    if (mask == 0u)
        return UI_COLOR_BACKGROUND;
    if ((mask & (mask - 1u)) != 0u)
        return 14u; /* White indicates multiple voices in the same group. */
    unsigned index = 0u;
    while ((mask >>= 1u) != 0u)
        ++index;
    return colors[index];
}

void aram_view_apply_voices(aram_view_t *view, const aram_activity_snapshot_t *snapshot) {
    const uint8_t filter = visual_voice_filter(snapshot->request);
    if (filter == 0u || (filter & (filter - 1u))) {
        const unsigned bytes = (snapshot->request & VISUAL_FINE) ? 8u : 16u;
        for (unsigned group = 0u; group < ARAM_ACTIVITY_ADDRESS_COUNT / bytes; ++group) {
            const uint8_t color =
                aram_voice_color((uint8_t)(snapshot->read[group] & (filter ? filter : 255u)));
            memset(view->pixels + group * (bytes / 2u), color * 17, bytes / 2u);
        }
    } else {
        const uint8_t color = aram_voice_color(filter);
        const uint8_t pairs[4] = {0u, (uint8_t)(color << 4u), color, (uint8_t)(color * 17u)};
        for (unsigned i = 0u; i < ARAM_ACTIVITY_BITMAP_BYTES; ++i) {
            const unsigned bits = snapshot->read[i];
            uint8_t *out = view->pixels + 4u * i;
            out[0] = pairs[bits & 3u];
            out[1] = pairs[(bits >> 2u) & 3u];
            out[2] = pairs[(bits >> 4u) & 3u];
            out[3] = pairs[bits >> 6u];
        }
    }
    view->generation = snapshot->generation;
    view->request = snapshot->request;
    view->kind = ARAM_VIEW_VOICES;
    view->valid = true;
}

/* History and the 256x256 map are mutually exclusive. Keep the circular
 * history here so DMA can finish reading the previous canvas undisturbed. */
_Static_assert(HISTORY_STRIDE *HISTORY_HEIGHT <= ARAM_VIEW_STRIDE * ARAM_VIEW_HEIGHT,
               "History must fit the existing ARAM image");

uint8_t *aram_history_push(aram_view_t *view, aram_view_kind_t kind, uint32_t request,
                           uint32_t generation, uint32_t interval) {
    const unsigned height = view->wide ? HISTORY_FULL_HEIGHT : HISTORY_HEIGHT;
    const unsigned stride = view->wide ? HISTORY_FULL_WIDTH / 2u : HISTORY_STRIDE;
    uint8_t *pixels = view->wide ? view->workspace : view->pixels;
    uint32_t advance = interval - view->interval;
    if (!view->valid || view->kind != kind || view->generation != generation ||
        view->request != request || advance >= height) {
        memset(pixels, 0, stride * height);
        view->newest_row = 0u;
    } else {
        while (advance != 0u) {
            view->newest_row =
                (uint16_t)(view->newest_row == 0u ? height - 1u : view->newest_row - 1u);
            if (--advance != 0u)
                memset(pixels + view->newest_row * stride, 0, stride);
        }
    }
    view->interval = interval;
    view->generation = generation;
    view->request = request;
    view->kind = kind;
    view->valid = true;
    return pixels + view->newest_row * stride;
}

static bool page_touched(const uint8_t *map, unsigned page) {
    /* Each 256-byte ARAM page occupies 32 bytes of the access bitmap. */
    for (unsigned i = 0u; i < 32u; i += 4u) {
        uint32_t word;
        memcpy(&word, map + page * 32u + i, sizeof(word));
        if (word != 0u)
            return true;
    }
    return false;
}

/* Half-open intervals keep adjacent columns disjoint, even when their
 * shared boundary falls inside one bitmap byte. */
static bool range_touched(const uint8_t *bits, unsigned first, unsigned end) {
    unsigned i = first >> 3u;
    if (bits[i++] & (0xffu << (first & 7u)))
        return true;
    for (; i < end / 8u; ++i)
        if (bits[i])
            return true;
    return (end & 7u) && (bits[i] & ((1u << (end & 7u)) - 1u));
}

void aram_view_apply_waterfall(aram_view_t *view, const aram_activity_snapshot_t *snapshot) {
    static const uint8_t colors[8] = {
        UI_COLOR_BACKGROUND, UI_COLOR_READ, UI_COLOR_WRITE, 14u, UI_COLOR_EXECUTE, 14u, 14u, 14u,
    };
    uint8_t *row = aram_history_push(view, ARAM_VIEW_WATERFALL, snapshot->request,
                                     snapshot->generation, snapshot->interval);
    if (snapshot->request & VISUAL_FINE) {
        const unsigned width = view->wide ? HISTORY_FULL_WIDTH : HISTORY_WIDTH;
        unsigned first = 0u;
        for (unsigned x = 0; x < width; ++x) {
            const unsigned end = (x + 1u) * ARAM_ACTIVITY_ADDRESS_COUNT / width;
            const unsigned flags = (range_touched(snapshot->read, first, end) ? 1u : 0u) |
                                   (range_touched(snapshot->write, first, end) ? 2u : 0u) |
                                   (range_touched(snapshot->execute, first, end) ? 4u : 0u);
            if (x & 1u)
                row[x / 2u] |= colors[flags];
            else
                row[x / 2u] = (uint8_t)(colors[flags] << 4u);
            first = end;
        }
        return;
    }
    for (unsigned page = 0u; page < 256u; ++page) {
        const uint8_t flags = (uint8_t)((page_touched(snapshot->read, page) ? 1u : 0u) |
                                        (page_touched(snapshot->write, page) ? 2u : 0u) |
                                        (page_touched(snapshot->execute, page) ? 4u : 0u));
        /* Expand 256 pages to 384 pixels, preserving both outer pages. */
        const uint8_t color = colors[flags];
        const unsigned first = (page * 3u + 1u) / 2u;
        const unsigned end = ((page + 1u) * 3u + 1u) / 2u;
        for (unsigned x = first; x < end; ++x) {
            if ((x & 1u) == 0u)
                row[x / 2u] = (uint8_t)(color << 4u);
            else
                row[x / 2u] |= color;
        }
    }
}

void aram_view_backdrop(aram_view_t *view, const aram_data_snapshot_t *snapshot) {
    /* Indices unused by both activity and BRR markers. Zero stays black. */
    static const uint8_t dim[16] = {0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 5, 5, 5};
    for (unsigned i = 0; i < ARAM_DATA_PIXELS_BYTES; ++i) {
        const unsigned pair = snapshot->pixels[i];
        view->workspace[i] = (uint8_t)((dim[pair >> 4u] << 4u) | dim[pair & 15u]);
    }
    view->backdrop_generation = snapshot->generation;
    view->backdrop_request = snapshot->request;
    view->backdrop_valid = true;
}

static const uint8_t *backdrop(const aram_view_t *view) {
    return view->backdrop_valid && (view->request & VISUAL_BACKDROP) &&
                   view->generation == view->backdrop_generation &&
                   view->request == view->backdrop_request
               ? view->workspace
               : NULL;
}

static uint8_t composite(unsigned ink, unsigned bg, unsigned empty) {
    return (uint8_t)(((ink >> 4u) == empty ? bg : ink) & 0xf0u) |
           (uint8_t)(((ink & 15u) == empty ? bg : ink) & 15u);
}

void aram_view_apply_data(aram_view_t *view, const aram_data_snapshot_t *snapshot) {
    if (view == NULL || snapshot == NULL || !snapshot->held || snapshot->pixels == NULL)
        return;
    memcpy(view->pixels, snapshot->pixels, sizeof(view->pixels));
    view->generation = snapshot->generation;
    view->sequence = snapshot->sequence;
    view->request = snapshot->request;
    view->kind = ARAM_VIEW_DATA;
    view->valid = true;
}

void aram_view_invalidate(aram_view_t *view) {
    if (view != NULL) {
        view->valid = false;
        view->backdrop_valid = false;
    }
}

uint8_t aram_view_pixel(const aram_view_t *view, uint16_t address) {
    if (view == NULL)
        return UI_COLOR_INACTIVE;
    const uint8_t packed = view->pixels[address >> 1u];
    return (address & 1u) == 0u ? (uint8_t)(packed >> 4u) : (uint8_t)(packed & 0x0fu);
}

static void blit_packed(const aram_view_t *view, ui_canvas_t *canvas, int16_t x, int16_t y,
                        int32_t width, int32_t height, uint16_t first_row) {
    if (view == NULL || canvas == NULL || canvas->pixels == NULL || !view->valid ||
        canvas->clip.width < 0 || canvas->clip.height < 0 || x < 0 || y < 0 || (x & 1) != 0) {
        return;
    }
    int32_t x0 = x;
    int32_t y0 = y;
    int32_t x1 = x + width;
    int32_t y1 = y + height;
    if (canvas->clip.width > 0 && canvas->clip.height > 0) {
        if (x0 < canvas->clip.x)
            x0 = canvas->clip.x;
        if (y0 < canvas->clip.y)
            y0 = canvas->clip.y;
        const int32_t clip_x1 = canvas->clip.x + canvas->clip.width;
        const int32_t clip_y1 = canvas->clip.y + canvas->clip.height;
        if (x1 > clip_x1)
            x1 = clip_x1;
        if (y1 > clip_y1)
            y1 = clip_y1;
    }
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > canvas->width)
        x1 = canvas->width;
    if (y1 > canvas->height)
        y1 = canvas->height;
    x0 = (x0 + 1) & ~1;
    x1 &= ~1;
    if (x1 <= x0 || y1 <= y0)
        return;

    const size_t bytes = (size_t)(x1 - x0) / 2u;
    const size_t source_x = (size_t)(x0 - x) / 2u;
    const uint8_t *bg = backdrop(view);
    const unsigned empty = view->kind == ARAM_VIEW_ACTIVITY ? UI_COLOR_INACTIVE : 0u;
    const uint8_t *pixels = view->wide ? view->workspace : view->pixels;
    int32_t source_row = first_row + y0 - y;
    for (int32_t row = y0; row < y1; ++row, ++source_row) {
        if (source_row >= height)
            source_row -= height;
        const size_t offset = (size_t)source_row * (size_t)width / 2u + source_x;
        uint8_t *dst = canvas->pixels + (size_t)row * canvas->stride_bytes + (size_t)x0 / 2u;
        if (!bg)
            memcpy(dst, pixels + offset, bytes);
        else
            for (size_t j = 0; j < bytes; ++j)
                dst[j] = composite(pixels[offset + j], bg[offset + j], empty);
    }
}

void aram_view_blit(const aram_view_t *view, ui_canvas_t *canvas, int16_t x, int16_t y) {
    blit_packed(view, canvas, x, y, ARAM_VIEW_WIDTH, ARAM_VIEW_HEIGHT, 0u);
}

/* Expand a standard Full row once on insertion. Each 16 source pixels
 * cover exactly 25 display pixels, with the same rounding as a page redraw. */
static void expand_history_row(uint8_t *dst, const uint8_t *src) {
    for (unsigned x = 0u; x < HISTORY_FULL_WIDTH; x += 2u) {
        const unsigned a = x * HISTORY_WIDTH / HISTORY_FULL_WIDTH;
        const unsigned b = (x + 1u) * HISTORY_WIDTH / HISTORY_FULL_WIDTH;
        const unsigned hi = src[a / 2u] >> ((a & 1u) ? 0u : 4u);
        const unsigned lo = src[b / 2u] >> ((b & 1u) ? 0u : 4u);
        dst[x / 2u] = (uint8_t)((hi << 4u) | (lo & 15u));
    }
}

void aram_history_prepare(history_scan_t *scan, const aram_view_t *view, ui_canvas_t *canvas,
                          ui_rect_t plot) {
    const unsigned height = view->wide ? HISTORY_FULL_HEIGHT : HISTORY_HEIGHT;
    const unsigned stride = view->wide ? HISTORY_FULL_WIDTH / 2u : HISTORY_STRIDE;
    const uint8_t *src = view->wide ? view->workspace : view->pixels;
    uint8_t *base = canvas->pixels + (unsigned)plot.y * canvas->stride_bytes + (unsigned)plot.x / 2u;
    uint32_t changed = view->interval - scan->interval;
    if (!scan->valid || scan->generation != view->generation || scan->request != view->request ||
        scan->width != plot.width || scan->wide != view->wide || changed >= height)
        changed = height;
    if (!changed)
        changed = 1u;
    unsigned row = view->newest_row;
    for (unsigned i = 0u; i < changed; ++i) {
        uint8_t *dst = base + row * canvas->stride_bytes;
        if (!view->wide && plot.width == HISTORY_FULL_WIDTH)
            expand_history_row(dst, src + row * stride);
        else
            memcpy(dst, src + row * stride, stride);
        if (++row == height)
            row = 0u;
    }
    /* Repeat pointers for vertical scaling, never rows of packed pixels. */
    for (unsigned y = 0u; y < (unsigned)plot.height; ++y) {
        row = view->newest_row + y * height / (unsigned)plot.height;
        if (row >= height)
            row -= height;
        scan->rows[y] = base + row * canvas->stride_bytes;
    }
    scan->generation = view->generation;
    scan->request = view->request;
    scan->interval = view->interval;
    scan->width = (uint16_t)plot.width;
    scan->wide = view->wide;
    scan->valid = true;
}

void aram_history_blit(const aram_view_t *view, ui_canvas_t *canvas, int16_t x, int16_t y) {
    if (view != NULL)
        blit_packed(view, canvas, x, y, view->wide ? HISTORY_FULL_WIDTH : HISTORY_WIDTH,
                    view->wide ? HISTORY_FULL_HEIGHT : HISTORY_HEIGHT, view->newest_row);
}

void aram_view_blit_scaled(const aram_view_t *view, ui_canvas_t *canvas, ui_rect_t destination) {
    if (view == NULL || canvas == NULL || canvas->pixels == NULL || !view->valid ||
        canvas->clip.width < 0 || canvas->clip.height < 0 || destination.width <= 0 ||
        destination.height <= 0 || (destination.x & 1) != 0 || (destination.width & 1) != 0)
        return;

#if PICO_SPC_UART_PERFORMANCE
    const uint32_t started_us = time_us_32();
#endif
    /* Only one plot is visible. Cache its nearest-neighbour sample positions,
     * leaving circular history in place even at full display width. */
    static uint16_t columns[UI_WIDTH];
    static uint8_t rows[UI_WIDTH];
    static int cached_width, cached_height, cached_source;
    const bool history = view->kind == ARAM_VIEW_SPECTRUM || view->kind == ARAM_VIEW_WATERFALL;
    const unsigned width = history ? HISTORY_WIDTH : ARAM_VIEW_WIDTH;
    const unsigned height = history ? HISTORY_HEIGHT : ARAM_VIEW_HEIGHT;
    if (destination.width > UI_WIDTH || destination.height > UI_WIDTH)
        return;
    if (cached_width != destination.width || cached_height != destination.height ||
        cached_source != (int)width) {
        cached_width = destination.width;
        cached_height = destination.height;
        cached_source = (int)width;
        for (int i = 0; i < cached_width; ++i)
            columns[i] = (uint16_t)((unsigned)i * width / (unsigned)cached_width);
        for (int i = 0; i < cached_height; ++i)
            rows[i] = (uint8_t)((unsigned)i * height / (unsigned)cached_height);
    }

    int32_t x0 = destination.x;
    int32_t y0 = destination.y;
    int32_t x1 = (int32_t)destination.x + destination.width;
    int32_t y1 = (int32_t)destination.y + destination.height;
    if (canvas->clip.width > 0 && canvas->clip.height > 0) {
        if (x0 < canvas->clip.x)
            x0 = canvas->clip.x;
        if (y0 < canvas->clip.y)
            y0 = canvas->clip.y;
        const int32_t clip_x1 = (int32_t)canvas->clip.x + canvas->clip.width;
        const int32_t clip_y1 = (int32_t)canvas->clip.y + canvas->clip.height;
        if (x1 > clip_x1)
            x1 = clip_x1;
        if (y1 > clip_y1)
            y1 = clip_y1;
    }
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > canvas->width)
        x1 = canvas->width;
    if (y1 > canvas->height)
        y1 = canvas->height;
    x0 = (x0 + 1) & ~1;
    x1 &= ~1;
    if (x1 <= x0 || y1 <= y0)
        return;

    const unsigned pairs = (unsigned)(x1 - x0) / 2u;
    const uint16_t *xs = columns + (x0 - destination.x);
    const uint8_t *bg = backdrop(view);
    const unsigned empty = view->kind == ARAM_VIEW_ACTIVITY ? UI_COLOR_INACTIVE : 0u;
    uint8_t blended[ARAM_VIEW_STRIDE];
    unsigned previous = UINT32_MAX;
    for (int32_t y = y0; y < y1; ++y) {
        unsigned sy = rows[y - destination.y];
        if (history) {
            sy += view->newest_row;
            if (sy >= height)
                sy -= height;
        }
        uint8_t *row = canvas->pixels + (size_t)y * canvas->stride_bytes + (unsigned)x0 / 2u;
        if (sy == previous) {
            memcpy(row, row - canvas->stride_bytes, pairs);
        } else {
            const uint8_t *source = view->pixels + sy * (width / 2u);
            if (bg) {
                for (unsigned i = 0; i < ARAM_VIEW_STRIDE; ++i)
                    blended[i] = composite(source[i], bg[sy * ARAM_VIEW_STRIDE + i], empty);
                source = blended;
            }
            for (unsigned pair = 0; pair < pairs; ++pair) {
                const unsigned a = xs[2u * pair], b = xs[2u * pair + 1u];
                const unsigned left = source[a / 2u] >> ((a & 1u) ? 0u : 4u);
                const unsigned right = source[b / 2u] >> ((b & 1u) ? 0u : 4u);
                row[pair] = (uint8_t)((left << 4u) | (right & 15u));
            }
        }
        previous = sy;
    }
#if PICO_SPC_UART_PERFORMANCE
    const uint32_t elapsed = time_us_32() - started_us;
    if (elapsed > scale_max_us)
        scale_max_us = elapsed;
#endif
}

uint32_t aram_view_scale_max_us(void) {
#if PICO_SPC_UART_PERFORMANCE
    return scale_max_us;
#else
    return 0u;
#endif
}

void aram_view_reset_scale_max(void) {
#if PICO_SPC_UART_PERFORMANCE
    scale_max_us = 0u;
#endif
}
