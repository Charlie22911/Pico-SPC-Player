#ifndef ARAM_VIEW_H
#define ARAM_VIEW_H

#include <stdbool.h>
#include <stdint.h>

#include "aram_activity.h"
#include "aram_data.h"
#include "ui/ui_draw.h"

#define ARAM_VIEW_WIDTH 256u
#define ARAM_VIEW_HEIGHT 256u
#define ARAM_VIEW_STRIDE (ARAM_VIEW_WIDTH / 2u)
#define HISTORY_FULL_WIDTH 600u
#define HISTORY_FULL_HEIGHT 250u
#define HISTORY_FULL_BYTES (HISTORY_FULL_WIDTH * HISTORY_FULL_HEIGHT / 2u)

typedef enum { SCALE_MEL, SCALE_LOG, SCALE_LINEAR, SCALE_COUNT } spectrum_scale_t;

#define HISTORY_WIDTH 384u
#define HISTORY_HEIGHT 160u
#define HISTORY_STRIDE (HISTORY_WIDTH / 2u)

typedef enum {
    ARAM_VIEW_ACTIVITY = 0,
    ARAM_VIEW_DATA,
    ARAM_VIEW_VOICES,
    ARAM_VIEW_WATERFALL,
    ARAM_VIEW_SPECTRUM,
} aram_view_kind_t;

typedef struct {
    uint8_t pixels[ARAM_VIEW_STRIDE * ARAM_VIEW_HEIGHT];
    /* Core 1 reuses the same optional PSRAM for either history or dim bytes. */
    uint8_t *workspace;
    uint32_t backdrop_generation, backdrop_request;
    bool backdrop_valid;
    bool wide;
    spectrum_scale_t scale;
    uint32_t generation;
    uint32_t sequence;
    uint32_t request;
    uint32_t interval;
    uint16_t newest_row;
    aram_view_kind_t kind;
    bool valid;
} aram_view_t;

void aram_view_init(aram_view_t *view);
void aram_view_apply(aram_view_t *view, const aram_activity_snapshot_t *snapshot);
void aram_view_apply_voices(aram_view_t *view, const aram_activity_snapshot_t *snapshot);
uint8_t aram_voice_color(uint8_t mask);
void aram_view_apply_waterfall(aram_view_t *view, const aram_activity_snapshot_t *snapshot);
/* Core 1 fills the returned packed row before it queues a display update. */
uint8_t *aram_history_push(aram_view_t *view, aram_view_kind_t kind, uint32_t request,
                           uint32_t generation, uint32_t interval);
/* Mirrors the source ring inside the idle canvas. Rows remain immutable
 * until the display finishes, even if new analysis arrives meanwhile. */
typedef struct {
    const uint8_t *rows[HISTORY_FULL_HEIGHT];
    uint32_t request, generation, interval;
    uint16_t width;
    bool wide, valid;
} history_scan_t;

void aram_history_prepare(history_scan_t *scan, const aram_view_t *view, ui_canvas_t *canvas,
                          ui_rect_t plot);
void aram_history_blit(const aram_view_t *view, ui_canvas_t *canvas, int16_t x, int16_t y);
void aram_view_backdrop(aram_view_t *view, const aram_data_snapshot_t *snapshot);
void aram_view_apply_data(aram_view_t *view, const aram_data_snapshot_t *snapshot);
void aram_view_invalidate(aram_view_t *view);
uint8_t aram_view_pixel(const aram_view_t *view, uint16_t address);
void aram_view_blit(const aram_view_t *view, ui_canvas_t *canvas, int16_t x, int16_t y);
void aram_view_blit_scaled(const aram_view_t *view, ui_canvas_t *canvas, ui_rect_t destination);
/* Core 1 owns this maximum; reset after an accepted UART reporting window. */
uint32_t aram_view_scale_max_us(void);
void aram_view_reset_scale_max(void);

#endif
