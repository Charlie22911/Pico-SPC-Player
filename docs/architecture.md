# Architecture

## Source map

| Path | Responsibility |
| --- | --- |
| `src/app/` | Core coordination and runtime services |
| `src/audio/` | PCM format, buffering, and I2S output |
| `src/board/` | RP2350 board initialization and hardware policy |
| `src/display/` | AMOLED transport and indexed-pixel expansion |
| `src/diagnostics/` | Nonblocking UART performance reports |
| `src/player/` | Playback state, fades, and commands |
| `src/spc/` | SPC parsing, metadata, emulator backend, and snapshots |
| `src/storage/` | FAT/exFAT mounting, catalog scanning, playlist persistence, and track staging |
| `src/ui/` | Touch state, layout, pages, drawing, and diagnostics |
| `src/visualizer/` | ARAM activity/data models and publication timing |
| `third_party/` | Vendored sources with their original formatting and licenses |
| `host/`, `tests/` | Host renderer and focused deterministic checks |

## Data flow and core ownership

```mermaid
flowchart LR
  SD[SD + FatFs] -->|staged SPC image| MB[Storage mailbox]
  MB --> C0[Core 0: player + snes_spc]
  C0 --> PCM[PCM block queue]
  PCM --> I2S[DMA + PIO1 I2S]
  C0 --> VIS[Copied visual snapshots]
  VIS --> C1[Core 1: UI + storage]
  C1 --> FB[4bpp SRAM framebuffer]
  FB --> DISP[palette expansion + DMA + PIO display]
```

The RP2350 runs at 250 MHz. The SPC interpreter, DSP hot paths, and interpolation and envelope tables reside in SRAM. Core 0 owns the mutable `snes_spc` backend, its 64 KiB ARAM, playback
state, and PCM production. It renders complete 256-frame blocks into a bounded single-producer,
single-consumer queue. The I2S DMA interrupt is the only consumer. When the queue is empty, the
interrupt supplies silence and records an underrun instead of waiting.

Core 1 owns FatFs, card scanning, touch input, UI state, the indexed framebuffer, and display
transfers. It reads an SPC into a fixed mailbox while the current song continues. Core 0 claims the
ready mailbox between audio blocks, validates and loads the image, and returns an accepted
generation. Core 1 changes the visible metadata only after audio reports that generation.

Validated PSRAM holds the filesystem workspace, game catalog, open game's track catalog, and open
playlist. Game folders are scanned at startup. Tracks are indexed when a game opens, and ID666
labels are fetched for visible rows. The SRAM fallback uses smaller catalogs. The cross-core
SPC mailbox and audio buffers reside in internal SRAM.

Playlist entries store UTF-8 paths from the card root. Each playlist has two versioned files
under `/Playlists`. A save streams the new copy to the alternate slot and syncs it. Opening the
playlist checks the entry count and CRC and can recover the previous copy. Playlist commands
run on the same core as the filesystem. The existing mailbox handles playlist playback.

Visualization is opportunistic. Core 0 publishes copied DSP snapshots and swaps caller-owned ARAM
activity banks without waiting. Core 1 may miss an update when busy. A Data heatmap copies 32 KiB
when the PCM queue has headroom. Request and playback-generation tags prevent a
late Activity/Data result or a previous track's result from being displayed.

Voice Map reuses the activity banks to record BRR fetches. Waterfall reduces activity to one row
per interval. Spectrum uses a bounded stereo PCM tap and analyzes it on Core 1. Both scrolling
views retain packed rows and transfer only the plot area on routine updates. Core 1
copies changed rows to a circular cache inside the idle framebuffer. A row pointer
table gives the display a stable newest-first view and repeats rows for vertical
scaling. The panel still receives the entire moving plot. The standard
384 × 160 ring shares SRAM with the byte map. High-Res Full uses a 600 × 250 ring in
75,000 bytes of validated PSRAM after the catalog. Core 1 reuses that space for the optional
dim ARAM backdrop. Core 0 publishes backdrop snapshots through the heatmap mailbox when
the PCM queue has sufficient headroom. The display core composites idle pixels only, leaving
the activity fade state and trace banks independent of the backdrop.

Spectrum uses a 1,024-frame FFT at every speed. At 2×, analysis reuses the last
512 stereo frames for the next window. At ½× and ¼× it combines peak levels across
two or four windows. Core 1 maps bins to columns using Mel, logarithmic, or linear spacing, then releases rows
against the played sample clock. Brief analysis gaps reuse the last measured row. Longer
gaps remain blank.

The UI framebuffer stores two 4-bit palette indexes per byte, requiring 135,000 bytes for
600×450 pixels. The display driver transposes pairs of landscape rows into the panel's
native 450×600 scan order while expanding the palette into two eight-row DMA buffers.
For live 450×450 ARAM and voice plots, the framebuffer holds a frozen 256×256
source inside the plot area. A compact SRAM loop uses a 450-byte position table
for both orientations, copying duplicate rows directly from the DMA buffers.
Two consecutive transfers over 12 ms select the landscape renderer until restart. Full-page redraws still use the
landscape renderer. Both axes of each transfer are aligned to pixel pairs. Each transfer captures its orientation,
so changing the flip setting cannot reverse a partially transmitted frame. DMA and PIO transmit one buffer while Core 1 prepares the next. Startup
checks detect and validate PSRAM. Audio, emulator state, and the framebuffer use internal SRAM.

Live plot transfers use the panel scan pulse to schedule writes outside the active
region when possible. Wide plots time the transfer against the moving scan boundary.
Core 1 services the UI during the early part of a scheduled plot wait.
It reserves the last millisecond and the live plot transfer for display polling
so touch and snapshot processing cannot interrupt stripe preparation. Playlist indexing enumerates the
directory once and opens only matching slots. Card work runs between display transfers.

Display preferences occupy two 4 KiB sectors immediately before the final UF2 sector. Core 1 appends
one page per settled change using the SDK multicore flash lockout. Core 0 reclaims a
full older sector during startup, before audio starts. If both sectors fill during a
session, saving resumes after restart.
