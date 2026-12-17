# ARAM visualizer

The compact Player map and dedicated ARAM page each have two modes. Tap either map to switch
between **Activity** and **Data**. Both modes display the complete 64 KiB SPC700 address space.
Address `$HHLL` maps to pixel `(LL, HH)`, placing each 256-byte page on one horizontal row. The
compact map returns to Activity mode when another screen is opened.

| Activity | Data |
| --- | --- |
| ![ARAM Activity view](images/aram-activity.png) | ![ARAM Data heatmap](images/aram-data.png) |

![Compact ARAM Data heatmap on the Player dashboard](images/player-data.png)

## Activity mode

The emulator is built with `SPC_ENABLE_ARAM_VISUALIZER=1`. Optional hooks mark:

- SPC700 opcode fetches, data reads/writes, direct-page accesses, and stack accesses;
- S-DSP sample-directory and BRR reads;
- S-DSP echo-buffer reads and enabled echo writes.

Each source sets one bit for the corresponding 16-bit address. The current publication uses blue
for reads, green for writes, yellow for execution, and combined colors for overlaps. An address
with no new event retains a dim history color for one publication before returning to inactive.

Core 0 writes one of two 24 KiB activity banks. It publishes only when the other bank is free,
then immediately attaches the emulator hooks to the cleared replacement bank. Core 1 acquires a
ready bank, converts it into its persistent packed view, and releases it. Neither core waits.

Conversion reads the three activity bitmaps by byte, producing eight address pixels at a
time with the same overlap colors and fade history. Activity recording is disabled while
Data mode is requested. Switching back starts fresh tracking without clearing a bank held
by Core 1. Both mode requests and playback generations tag the published banks so that a
late result cannot overwrite the current view.

## Data mode

Data mode copies the current ARAM byte values into a separate 32 KiB packed image. Zero is black.
All nonzero values receive an obvious color using this palette-index mapping:

```text
0       -> 0
1..255  -> 1 + (value - 1) / 17
```

This creates 15 evenly sized nonzero ranges while keeping empty/zero-filled areas visually
distinct. The display uses a separate 16-entry RGB565 heatmap palette for the map and scale; UI
text and buttons continue using the normal palette.

A 32 KiB ARAM copy requires at least four queued audio blocks. A
mode-request token and playback generation travel with the copy. Core 1 rejects a result after
a mode change or track load.

## Timing and safety

The selected 30 or 60 Hz rate is driven by rendered audio frames rather than wall-clock delay.
Publication is skipped when a consumer still holds the relevant buffer or when audio headroom
falls below four blocks (32 ms). After a low-buffer pause, publication resumes at six blocks (48 ms). UART diagnostics count these skips separately from DSP/voice snapshot
queue drops. The hooks and copy functions do not modify emulated RAM, registers, DSP state,
or PCM output.

Core 1 polls ARAM publications independently of the general UI model timer. The scaler
copies repeated rows when enlarging a map or standard history. High-Res Full histories
use a native 600 × 250 circular buffer and bypass the scaler. Framebuffer drawing waits
for the preceding display transfer to finish.

With **ARAM Backdrop** enabled, the display core blends a dim byte snapshot into idle
positions. Active markers and their fade take priority. The snapshot updates about four
times per second when audio headroom allows. It can lag behind the activity markers.

## Voice Map, Waterfall, and Spectrum

| Voice Map | Waterfall | Spectrum |
| --- | --- | --- |
| ![Voice Map](images/voice-map.png) | ![Waterfall](images/waterfall.png) | ![Spectrum](images/spectrum.png) |

- **Voice Map** colors the memory locations fetched as BRR sample data. In the overview, each
  group represents 16 bytes or 8 with High-Res. White marks multiple voices in one group. Tap a voice number to
  isolate that voice at byte resolution. Tap additional voices to hear them together
  and see their grouped reads. Clearing the selection or leaving Voice Map restores all
  voices. Auditioning gates each voice's direct and echo contributions while decoding
  and envelopes continue running.
- **Waterfall** shows ARAM accesses from newest to oldest. Each row covers 25, 50, 100 or 200 ms on average.
  Addresses increase from left to right in 256-byte pages by default. High-Res assigns a separate address range to each column. White marks more than one access type.
- **Spectrum** shows post-volume stereo output in 32 ms windows with a selectable history speed. It combines channel power to
  preserve signals with opposite phase. Choose Mel, Log or Linear frequency spacing
  and a color palette in [Settings](user-guide.md#visualizer-settings).

The history views compute only new rows. They retain a circular buffer of packed pixels and
send the moving plot when it changes. Spectrum may skip analysis when audio has low headroom.
