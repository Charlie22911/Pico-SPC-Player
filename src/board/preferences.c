#include "preferences.h"
#include "ui/ui_aram.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/flash.h"
#include "pico/stdlib.h"
#include <stdatomic.h>
#include <string.h>

/* Leave the last sector for the RP2350 UF2 absolute block. A record occupies
 * one page and its complement rejects partial writes after power loss. */
#define END_OFFSET (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
#define BASE (END_OFFSET - 2u * FLASH_SECTOR_SIZE)
#define PAGES (FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE)
#define SIGNATURE 0x31504353u

typedef struct {
    uint32_t magic, sequence, options, inverse, inverse_sequence;
} record_t;

extern char __flash_binary_end;
static _Atomic bool ready;
static uint32_t next_offset, latest, saved, pending;
static uint64_t deadline;
static uint32_t page[FLASH_PAGE_SIZE / sizeof(uint32_t)];

static const record_t *record_at(uint32_t offset) {
    return (const record_t *)(uintptr_t)(XIP_BASE + offset);
}

static bool blank(uint32_t offset) {
    const uint8_t *p = (const uint8_t *)record_at(offset);
    for (unsigned i = 0; i < FLASH_PAGE_SIZE; ++i)
        if (p[i] != 0xffu)
            return false;
    return true;
}

void preferences_prepare(void) {
    if ((uintptr_t)&__flash_binary_end > XIP_BASE + BASE)
        return;
    unsigned active = 0;
    for (unsigned i = 0; i < 2u * PAGES; ++i) {
        const record_t *r = record_at(BASE + i * FLASH_PAGE_SIZE);
        if (r->magic == SIGNATURE && r->inverse == ~r->options &&
            r->inverse_sequence == ~r->sequence && r->sequence > latest) {
            latest = r->sequence;
            saved = r->options;
            active = i / PAGES;
        }
    }
    /* Recycle the older sector only at boot. Never erase unknown data. */
    for (unsigned pass = 0; pass < 2; ++pass) {
        const uint32_t start = BASE + (active ^ pass) * FLASH_SECTOR_SIZE;
        bool owned = true;
        for (unsigned i = 0; i < PAGES; ++i) {
            const uint32_t offset = start + i * FLASH_PAGE_SIZE;
            if (blank(offset)) {
                if (owned)
                    next_offset = offset;
                return;
            }
            if (record_at(offset)->magic != SIGNATURE)
                owned = false;
        }
        if (!owned)
            return;
        if (pass && latest) {
            const uint32_t irq = save_and_disable_interrupts();
            flash_range_erase(start, FLASH_SECTOR_SIZE);
            restore_interrupts(irq);
            if (blank(start))
                next_offset = start;
        }
    }
}

void preferences_enable_writes(bool enabled) {
    atomic_store_explicit(&ready, enabled, memory_order_release);
}

static uint32_t pack(const ui_t *ui) {
    return ui->brightness | (uint32_t)ui->flipped << 8 | (uint32_t)ui->high_res << 9 |
           (uint32_t)ui->show_data << 10 | (uint32_t)(ui->model.visualizer_hz == 30u) << 11 |
           (uint32_t)ui->scale << 12 | (uint32_t)ui->spectrum_palette << 16 |
           (uint32_t)ui->waterfall_speed << 20 | (uint32_t)ui->spectrum_speed << 22;
}

void preferences_restore(ui_t *ui) {
    if (latest && (saved & 255u) >= 10u && (saved & 255u) <= 100u &&
        ((saved >> 12) & 15u) < SCALE_COUNT && ((saved >> 16) & 15u) < UI_SPECTRUM_PALETTES) {
        ui->brightness = (uint8_t)saved;
        ui->flipped = (saved & 256u) != 0u;
        ui->high_res = ui->model.aram_view->workspace && (saved & 512u);
        ui->show_data = ui->model.aram_view->workspace && (saved & 1024u);
        ui->model.visualizer_hz = (saved & 2048u) ? 30u : 60u;
        ui->scale = (spectrum_scale_t)((saved >> 12) & 15u);
        ui->spectrum_palette = (uint8_t)((saved >> 16) & 15u);
        ui->waterfall_speed = (uint8_t)((saved >> 20) & 3u);
        ui->spectrum_speed = (uint8_t)((saved >> 22) & 3u);
    }
    pending = saved = pack(ui);
}

static void program_page(void *unused) {
    (void)unused;
    flash_range_program(next_offset, (const uint8_t *)page, FLASH_PAGE_SIZE);
}

void preferences_poll(ui_t *ui) {
    const uint32_t options = pack(ui);
    if (options != pending) {
        pending = options;
        deadline = time_us_64() + 1200000u;
        ui->settings_error = false;
    }
    if (pending == saved || ui->settings_error || time_us_64() < deadline)
        return;
    const record_t r = {SIGNATURE, latest + 1u, pending, ~pending, ~(latest + 1u)};
    memset(page, 0xff, sizeof(page));
    memcpy(page, &r, sizeof(r));
    if (!next_offset || !blank(next_offset) ||
        !atomic_load_explicit(&ready, memory_order_acquire) ||
        flash_safe_execute(program_page, NULL, 10u) != PICO_OK ||
        memcmp(record_at(next_offset), &r, sizeof(r))) {
        ui->settings_error = true;
        return;
    }
    latest = r.sequence;
    saved = pending;
    next_offset += FLASH_PAGE_SIZE;
    if (next_offset == END_OFFSET)
        next_offset = BASE;
}
