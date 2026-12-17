#pragma once

#include "ui/ui.h"

/* Core 0 prepares the journal before audio starts. Core 1 owns subsequent writes. */
void preferences_prepare(void);
void preferences_enable_writes(bool ready);
void preferences_restore(ui_t *ui);
void preferences_poll(ui_t *ui);
