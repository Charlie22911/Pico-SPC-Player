#include "display.h"
#include "display_palette.h"
#include "map_scan.h"

#include <stddef.h>
#include <string.h>

#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

#include "AMOLED_2in41.h"
#include "DEV_Config.h"
#include "qspi_pio.h"

#define DISPLAY_STAGE_ROWS 8u
#define DISPLAY_PAIRS_PER_ROW (AMOLED_2IN41_WIDTH / 2u)
#define DISPLAY_DMA_TIMEOUT_US 50000u
#define DISPLAY_FIFO_TIMEOUT_US 20000u

typedef enum {
    DISPLAY_PHASE_IDLE = 0,
    DISPLAY_PHASE_PENDING,
    DISPLAY_PHASE_DMA,
    DISPLAY_PHASE_FIFO,
} display_phase_t;

typedef struct {
    const uint8_t *pixels;
    const uint8_t *const *history_rows;
    uint16_t stride_bytes;
    uint16_t width;
    uint16_t height;
    bool flipped;
    uint16_t next_row;
    uint16_t completed_rows;
    uint16_t buffer_rows[2];
    bool buffer_ready[2];
    int8_t in_flight;
    display_phase_t phase;
    absolute_time_t deadline;
    uint32_t started_us;
    bool aram_map, native_map;
    uint32_t ready_us, delay_us;
    uint16_t origin_x;
    uint16_t origin_y;
    display_palette_region_t secondary_regions[DISPLAY_PALETTE_REGION_CAPACITY];
    uint8_t secondary_region_count;
    display_palette_mode_t palette_mode;
} display_transfer_t;

static uint32_t pair_lut[256];
static uint32_t secondary_pair_lut[256];
static uint32_t stage[2][DISPLAY_PAIRS_PER_ROW * DISPLAY_STAGE_ROWS];
static display_transfer_t transfer;
static map_scan_t map_scan;
static unsigned slow_map_bursts;

bool display_native_map_enabled(void) {
    return slow_map_bursts < 2u;
}
static display_stats_t stats;
static uint32_t aram_window_started_us;
static uint32_t aram_window_maps;
static uint32_t previous_map_us, shortest_us = UINT32_MAX, longest_us;

/* GPIO16 carries the panel TE output. Both the IRQ and the consumer run
 * on Core 1. Ignore glitches and require several consistent frame periods. */
#define DISPLAY_TE_PIN 16u
#define TE_SCAN_LINE 465u  /* AMOLED_2IN41_InitReg register 0x44 */
static volatile uint32_t edge_us, period_us, stable_edges;
static uint32_t plot_pixels, expected_us;

static void panel_edge(uint gpio, uint32_t events) {
    if (gpio != DISPLAY_TE_PIN || !(events & GPIO_IRQ_EDGE_RISE))
        return;
    const uint32_t now = time_us_32();
    const uint32_t dt = now - edge_us;
    if (dt < 7000u)
        return;
    edge_us = now;
    if (dt > 25000u) {
        stable_edges = period_us = 0u;
    } else if (dt + 400u < period_us || dt > period_us + 400u) {
        period_us = dt;
        stable_edges = 1u;
    } else {
        period_us = (7u * period_us + dt + 4u) / 8u;
        if (stable_edges < 6u)
            ++stable_edges;
    }
}

void display_init_scan_clock(void) {
    map_scan_init(&map_scan);
    gpio_init(DISPLAY_TE_PIN);
    gpio_pull_down(DISPLAY_TE_PIN);
    gpio_set_irq_enabled_with_callback(DISPLAY_TE_PIN, GPIO_IRQ_EDGE_RISE, true, panel_edge);
}

static uint32_t scan_period(uint32_t *edge) {
    const uint32_t irq = save_and_disable_interrupts();
    *edge = edge_us;
    const uint32_t period = stable_edges >= 6u ? period_us : 0u;
    restore_interrupts(irq);
    return time_us_32() - *edge <= period * 2u ? period : 0u;
}

/* Scan and write move in native row order. A collision is possible when
 * start time equals scan(row) - write_offset(row). For uniform rates the
 * endpoints bound that interval, including windows crossing the TE edge. */
static uint32_t plot_delay(unsigned row, unsigned rows) {
    uint32_t edge;
    const uint32_t period = scan_period(&edge);
    if (!period || !expected_us || expected_us >= period)
        return 0u;
    const uint32_t lines = AMOLED_2IN41_HEIGHT;
    const uint32_t phase = (time_us_32() - edge) % period;
    const uint32_t scan_start = (row + lines - TE_SCAN_LINE) * period / lines;
    const uint32_t span = rows * period / lines;
    const uint32_t margin = 850u;
    if (span + expected_us + 2u * margin < period) {
        /* Fit the burst between the end of this scan and the next scan. */
        const uint32_t open = (scan_start + span + margin) % period;
        const uint32_t available = period - span - expected_us - 2u * margin;
        const uint32_t since_open = (phase + period - open) % period;
        return since_open <= available ? 0u : period - since_open;
    }
    /* Use the moving scan boundary for plots too large for the gap. */
    const uint32_t first = scan_start;
    const uint32_t last = first + period + span - expected_us;
    const uint32_t begin = first + period;
    const uint32_t guard = 450u;
    const uint32_t low = (begin < last ? begin : last) - guard;
    const uint32_t high = (begin > last ? begin : last) + guard;
    const uint32_t offset = (phase + period - low % period) % period;
    if (high - low >= period || offset >= high - low)
        return 0u;
    /* Never stall the GUI for a refresh. Prefer an occasional seam. */
    const uint32_t delay = high - low - offset;
    return delay <= period / 2u ? delay : 0u;
}

static uint16_t wire_color(uint16_t color) {
    return (uint16_t)(color >> 8u | color << 8u);
}

static void build_pair_lut(uint32_t lut[256], const uint16_t palette[16]) {
    if (palette == NULL)
        return;
    uint16_t wire[16];
    for (uint32_t i = 0u; i < 16u; ++i)
        wire[i] = wire_color(palette[i]);
    for (uint32_t packed = 0u; packed < 256u; ++packed) {
        const uint16_t left = wire[packed >> 4u];
        const uint16_t right = wire[packed & 0x0fu];
        lut[packed] = (uint32_t)left | (uint32_t)right << 16u;
    }
}

void display_set_palette(const uint16_t palette[16]) {
    build_pair_lut(pair_lut, palette);
}

void display_set_secondary_palette(const uint16_t palette[16]) {
    build_pair_lut(secondary_pair_lut, palette);
}

static void recover_transport(void) {
    dma_channel_abort(g_dma_tx_channel);
    pio_sm_set_enabled(g_qspi.pio, g_qspi.sm, false);
    pio_sm_clear_fifos(g_qspi.pio, g_qspi.sm);
    pio_sm_restart(g_qspi.pio, g_qspi.sm);
    pio_sm_set_enabled(g_qspi.pio, g_qspi.sm, true);
    gpio_put(g_qspi.pin_cs, 1);
    transfer = (display_transfer_t){0};
    transfer.in_flight = -1;
}

/* Keep this loop small and resident in SRAM. Repeated instruction fetches
 * from external flash compete with the emulator and backdrop accesses. */
static void __no_inline_not_in_flash_func(prepare_map_rows)(uint32_t buffer, unsigned rows) {
    const uint32_t *lut = transfer.palette_mode == DISPLAY_PALETTE_SECONDARY
                              ? secondary_pair_lut : pair_lut;
    map_scan_rows(&map_scan, transfer.pixels, transfer.stride_bytes, lut, transfer.flipped,
                  transfer.next_row, rows, stage[buffer]);
}

static void __no_inline_not_in_flash_func(prepare_ui_rows)(uint32_t buffer, unsigned rows) {
    /* The panel scans portrait rows. Each pair of landscape rows supplies
     * one column of RGB565 pairs across an eight-row DMA stripe. Read each
     * packed byte once and transpose directly into the idle stage. */
    const unsigned pairs = transfer.width / 2u;
    const bool flip = transfer.flipped;
    const unsigned first =
        flip ? (unsigned)transfer.height - transfer.next_row - rows : transfer.next_row;
    const unsigned stride = transfer.stride_bytes;
    for (unsigned col = 0; col < pairs; ++col) {
        const unsigned top = flip ? 2u * col : transfer.width - 2u - 2u * col;
        const uint8_t *a, *b;
        if (transfer.history_rows) {
            a = transfer.history_rows[top] + first / 2u;
            b = transfer.history_rows[top + 1u] + first / 2u;
        } else {
            a = transfer.pixels + top * stride + first / 2u;
            b = a + stride;
        }
        const uint8_t *left = flip ? a : b;
        const uint8_t *right = flip ? b : a;
        const uint32_t *lut =
            transfer.palette_mode == DISPLAY_PALETTE_SECONDARY ? secondary_pair_lut : pair_lut;
        for (unsigned row = 0; row < rows; row += 2u) {
            if (transfer.palette_mode == DISPLAY_PALETTE_MIXED) {
                const unsigned x = transfer.origin_x + first + row;
                const unsigned y = transfer.origin_y + top;
                lut = pair_lut;
                for (unsigned i = 0; i < transfer.secondary_region_count; ++i) {
                    const display_palette_region_t region = transfer.secondary_regions[i];
                    if (x - region.x < region.width && y - region.y < region.height) {
                        lut = secondary_pair_lut;
                        break;
                    }
                }
            }
            const unsigned y = flip ? rows - 1u - row : row;
            display_palette_pair(&stage[buffer][y * pairs + col],
                                 &stage[buffer][(y ^ 1u) * pairs + col], lut, *left++, *right++);
        }
    }
}

static bool prepare_buffer(uint32_t buffer) {
    if (transfer.next_row >= transfer.height || transfer.buffer_ready[buffer] ||
        transfer.in_flight == (int8_t)buffer) {
        return false;
    }
    uint16_t rows = (uint16_t)(transfer.height - transfer.next_row);
    if (rows > DISPLAY_STAGE_ROWS)
        rows = DISPLAY_STAGE_ROWS;
    if (transfer.native_map)
        prepare_map_rows(buffer, rows);
    else
        prepare_ui_rows(buffer, rows);
    transfer.buffer_rows[buffer] = rows;
    transfer.buffer_ready[buffer] = true;
    transfer.next_row = (uint16_t)(transfer.next_row + rows);
    return true;
}

static void start_buffer(uint32_t buffer) {
    transfer.buffer_ready[buffer] = false;
    transfer.in_flight = (int8_t)buffer;
    dma_channel_configure(
        g_dma_tx_channel, &g_dma_tx_config, &g_qspi.pio->txf[g_qspi.sm], stage[buffer],
        (uint32_t)transfer.buffer_rows[buffer] * transfer.width * sizeof(uint16_t), true);
    transfer.phase = DISPLAY_PHASE_DMA;
    transfer.deadline = make_timeout_time_us(DISPLAY_DMA_TIMEOUT_US);
}

static void launch_transfer(void) {
    const unsigned px = transfer.flipped ? transfer.origin_y :
        AMOLED_2IN41_WIDTH - transfer.origin_y - transfer.width;
    const unsigned py = transfer.flipped ?
        AMOLED_2IN41_HEIGHT - transfer.origin_x - transfer.height : transfer.origin_x;
    if (transfer.aram_map) {
        uint32_t edge;
        const uint32_t period = scan_period(&edge);
        stats.plot_phase_us = period ? (time_us_32() - edge) % period : 0u;
    }
    transfer.started_us = time_us_32();
    AMOLED_2IN41_SetWindows(px, py, px + transfer.width, py + transfer.height);
    QSPI_Select(g_qspi);
    QSPI_Pixel_Write(g_qspi, 0x2c);
    channel_config_set_transfer_data_size(&g_dma_tx_config, DMA_SIZE_8);
    channel_config_set_read_increment(&g_dma_tx_config, true);
    channel_config_set_write_increment(&g_dma_tx_config, false);
    channel_config_set_high_priority(&g_dma_tx_config, false);
    channel_config_set_dreq(&g_dma_tx_config, pio_get_dreq(g_qspi.pio, g_qspi.sm, true));
    start_buffer(0u);
    (void)prepare_buffer(1u);
}

bool display_begin_indexed4(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                            const uint8_t *pixels, uint16_t stride_bytes,
                            const display_palette_region_t *secondary_regions,
                            uint8_t secondary_region_count, bool flipped, bool plot,
                            bool native_map, const uint8_t *const *history_rows) {
    if (get_core_num() != 1u || transfer.phase != DISPLAY_PHASE_IDLE ||
        dma_channel_is_busy(g_dma_tx_channel) || pixels == NULL || width == 0u || height == 0u ||
        ((x | y | width | height) & 1u) != 0u || stride_bytes < width / 2u ||
        (uint32_t)x + width > AMOLED_2IN41_HEIGHT || (uint32_t)y + height > AMOLED_2IN41_WIDTH ||
        (native_map && (!plot || width != 450u || height != 450u)) ||
        secondary_region_count > DISPLAY_PALETTE_REGION_CAPACITY ||
        (secondary_region_count != 0u && secondary_regions == NULL)) {
        return false;
    }
    for (uint8_t i = 0u; i < secondary_region_count; ++i) {
        if (((secondary_regions[i].x | secondary_regions[i].width | secondary_regions[i].y |
              secondary_regions[i].height) &
             1u) != 0u)
            return false;
    }

    transfer = (display_transfer_t){
        .native_map = native_map,
        .history_rows = history_rows,
        .pixels = pixels,
        .stride_bytes = stride_bytes,
        .width = height,
        .height = width,
        .flipped = flipped,
        .in_flight = -1,
        .started_us = time_us_32(),
        .origin_x = x,
        .origin_y = y,
        .secondary_region_count = secondary_region_count,
        .palette_mode = display_palette_classify(x, y, width, height, secondary_regions,
                                                 secondary_region_count),
    };
    for (uint8_t i = 0u; i < secondary_region_count; ++i)
        transfer.secondary_regions[i] = secondary_regions[i];
    (void)prepare_buffer(0u);
    transfer.aram_map = plot;
    /* Navigation must not count time spent on another page as a slow frame.
     * Preserve the last complete sample while diagnostics are visible. */
    if (!plot && width == AMOLED_2IN41_HEIGHT && height == AMOLED_2IN41_WIDTH)
        aram_window_started_us = 0u;
    if (plot && plot_pixels != (unsigned)width * height) {
        aram_window_started_us = 0u;
        plot_pixels = (unsigned)width * height;
        expected_us = 0u;
    }
    const unsigned row = flipped ? AMOLED_2IN41_HEIGHT - x - width : x;
    transfer.delay_us = plot ? plot_delay(row, width) : 0u;
    transfer.ready_us = time_us_32();
    if (transfer.delay_us)
        transfer.phase = DISPLAY_PHASE_PENDING;
    else
        launch_transfer();
    return true;
}

display_transfer_status_t display_poll(void) {
    if (transfer.phase == DISPLAY_PHASE_IDLE)
        return DISPLAY_TRANSFER_IDLE;
    if (transfer.phase == DISPLAY_PHASE_PENDING) {
        if (time_us_32() - transfer.ready_us >= transfer.delay_us)
            launch_transfer();
        return DISPLAY_TRANSFER_ACTIVE;
    }
    if (transfer.phase == DISPLAY_PHASE_DMA) {
        if (dma_channel_is_busy(g_dma_tx_channel)) {
            const uint32_t available = transfer.in_flight == 0 ? 1u : 0u;
            (void)prepare_buffer(available);
            if (time_reached(transfer.deadline)) {
                recover_transport();
                return DISPLAY_TRANSFER_ERROR;
            }
            return DISPLAY_TRANSFER_ACTIVE;
        }

        const uint32_t finished = (uint32_t)transfer.in_flight;
        transfer.completed_rows =
            (uint16_t)(transfer.completed_rows + transfer.buffer_rows[finished]);
        transfer.in_flight = -1;
        const uint32_t next = finished ^ 1u;
        if (transfer.buffer_ready[next]) {
            start_buffer(next);
            (void)prepare_buffer(finished);
            return DISPLAY_TRANSFER_ACTIVE;
        }
        if (transfer.next_row < transfer.height) {
            (void)prepare_buffer(finished);
            start_buffer(finished);
            return DISPLAY_TRANSFER_ACTIVE;
        }
        transfer.phase = DISPLAY_PHASE_FIFO;
        transfer.deadline = make_timeout_time_us(DISPLAY_FIFO_TIMEOUT_US);
    }

    if (transfer.phase == DISPLAY_PHASE_FIFO) {
        if (!pio_sm_is_tx_fifo_empty(g_qspi.pio, g_qspi.sm)) {
            if (time_reached(transfer.deadline)) {
                recover_transport();
                return DISPLAY_TRANSFER_ERROR;
            }
            return DISPLAY_TRANSFER_ACTIVE;
        }
        busy_wait_us_32(2u);
        gpio_put(g_qspi.pin_cs, 1);
        const uint32_t now = time_us_32();
        const uint32_t elapsed = now - transfer.started_us;
        stats.last_transfer_us = elapsed;
        if (elapsed > stats.max_transfer_us)
            stats.max_transfer_us = elapsed;
        ++stats.completed_transfers;
        if (transfer.aram_map) {
            /* Two consecutive long bursts switch back to the landscape
             * renderer until reboot. Do not carry slow timing into that path. */
            if (transfer.native_map) {
                slow_map_bursts = elapsed > 12000u ? slow_map_bursts + 1u : 0u;
                if (!display_native_map_enabled())
                    plot_pixels = 0u;
            }
            stats.plot_width = transfer.height; /* Native rows are landscape columns. */
            stats.plot_native = transfer.native_map;
            stats.plot_tx_us = elapsed;
            stats.plot_wait_us = transfer.started_us - transfer.ready_us;
            expected_us = expected_us ? (7u * expected_us + elapsed) / 8u : elapsed;
            const uint32_t gap = now - previous_map_us;
            stats.plot_gap_us = aram_window_started_us && gap <= 250000u ? gap : 0u;
            previous_map_us = now;
            ++stats.completed_aram_maps;
            const uint32_t window_us = now - aram_window_started_us;
            if (aram_window_started_us == 0u || gap > 250000u) {
                aram_window_started_us = now;
                aram_window_maps = 0u;
                shortest_us = UINT32_MAX;
                longest_us = 0u;
            } else {
                if (gap < shortest_us)
                    shortest_us = gap;
                if (gap > longest_us)
                    longest_us = gap;
                ++aram_window_maps;
                if (window_us >= 1000000u) {
                    stats.map_min_us = shortest_us;
                    stats.map_max_us = longest_us;
                    shortest_us = UINT32_MAX;
                    longest_us = 0u;
                    const uint32_t rate_x10 = aram_window_maps * 10000000u / window_us;
                    stats.measured_aram_hz_x10 =
                        rate_x10 > UINT16_MAX ? UINT16_MAX : (uint16_t)rate_x10;
                    aram_window_maps = 0u;
                    aram_window_started_us = now;
                }
            }
        }
        transfer = (display_transfer_t){0};
        transfer.in_flight = -1;
        return DISPLAY_TRANSFER_COMPLETE;
    }

    recover_transport();
    return DISPLAY_TRANSFER_ERROR;
}

/* Do not run the entire UI loop continuously while waiting for the safe
 * scan window. The last millisecond and all active DMA stripes stay polled. */
void __no_inline_not_in_flash_func(display_idle_until_poll)(void) {
    if (transfer.phase != DISPLAY_PHASE_PENDING)
        return;
    const uint32_t start = time_us_32();
    if (start - transfer.ready_us + 1500u >= transfer.delay_us)
        return;
    while (time_us_32() - start < 500u)
        tight_loop_contents();
}

bool display_plot_needs_service(void) {
    if (!transfer.aram_map)
        return false;
    if (transfer.phase != DISPLAY_PHASE_PENDING)
        return true;
    /* Reserve the final millisecond to start DMA close to the target. */
    return time_us_32() - transfer.ready_us + 1000u >= transfer.delay_us;
}

bool display_transfer_active(void) {
    return transfer.phase != DISPLAY_PHASE_IDLE;
}

display_stats_t display_get_stats(void) {
    uint32_t edge;
    stats.panel_period_us = scan_period(&edge);
    return stats;
}
