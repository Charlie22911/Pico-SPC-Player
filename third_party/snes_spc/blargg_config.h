// snes_spc 0.9.0 user configuration file. Don't replace when updating library.

// snes_spc 0.9.0
#ifndef BLARGG_CONFIG_H
#define BLARGG_CONFIG_H

// Uncomment to disable debugging checks
//#define NDEBUG 1

// Uncomment to enable platform-specific (and possibly non-portable) optimizations
//#define BLARGG_NONPORTABLE 1

// Uncomment if automatic byte-order determination doesn't work
//#define BLARGG_BIG_ENDIAN 1

// Uncomment if you get errors in the bool section of blargg_common.h
//#define BLARGG_COMPILER_HAS_BOOL 1

// Use standard config.h if present
#ifdef HAVE_CONFIG_H
	#include "config.h"
#endif

// Pico firmware only: the SDK copies .time_critical.* sections to SRAM at boot.
// Host builds keep the normal placement; emulation calculations are unchanged.
#if defined(PICO_SPC_EMULATOR_IN_SRAM) && PICO_SPC_EMULATOR_IN_SRAM
    #define SPC_HOT_DATA __attribute__((section(".time_critical.spc_tables")))
    #define SPC_HOT_CODE __attribute__((section(".time_critical.spc"), noinline))
#else
    #define SPC_HOT_CODE
    #define SPC_HOT_DATA
#endif

#endif
