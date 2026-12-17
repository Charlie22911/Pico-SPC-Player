# User guide

## Preparing the card

Use FAT32 or exFAT with 512-byte sectors. Create one folder per game at the card root and
place SPC files directly in those folders:

```text
/Game Name/Track Name.spc
```

The player also accepts `/Soundtracks/Game Name/Track Name.spc`. If the root contains a
`Soundtracks` directory, the Library uses it as the starting point. Tracks must be directly
inside their game folder. The player skips hidden or system entries, non-SPC files, and files
too short to contain an SPC image.

With validated PSRAM, the Library holds up to 4,096 game folders and 2,048 tracks in the open
game. The SRAM fallback supports 96 games and up to 192 tracks per game, depending on available SRAM. Games and tracks are
sorted by name. Tap **A-Z** to jump to a game by its first letter. **Games** returns to the
game page you were browsing.

## Startup and playback

With a readable SD card inserted, the player scans the game folders and waits for a selection. It
does not autoplay the first track. Tap **Library**, choose a game, and then choose
a track. The four visible track rows load their ID666 titles in the background. A long title
pauses at each end and scrolls back and forth.

Without a detected card, a privately embedded track appears only if the firmware was configured
with `PICO_SPC_EMBEDDED_FILE`. A normal public build instead asks for a card.

Playback continues indefinitely because SPC fade and duration tags are not used to stop tracks.

## Playlists

Open **Library → Playlists → New List**. Tap **Save** to take the suggested name, or
tap **Clear** and type a name of up to 24 characters. The keyboard has an **SP** key for
spaces, **<** for backspace, and a **123** toggle for numbers and punctuation.

The progress bar shows playlist files checked during indexing and songs processed
during opening or saving. Wait for saving to finish before removing the card.

Open a playlist and tap **Add Songs**. Use the Library and **A-Z** to find games, and tap
tracks to mark them. Tap a newly marked track again to unmark it. **Done** shows how many
new songs will be saved. Use the top **Back** button to discard pending selections. From the current
song's **Track** view, **Add to List** saves that song directly to a playlist you choose.

Tap a song to play it. The small arrow buttons step through songs and **Prev** and **Next**
change pages. **Rename** edits the playlist name. **Remove** lets you tap a song to remove it
from the list. It leaves the track file on the card.

Playlists live in `/Playlists` and identify songs by their full paths on the card. Renamed or
moved tracks show as missing. The player can store 32 playlists, with up to 256 songs per
playlist when PSRAM is available. The SRAM fallback holds up to 24 songs per playlist.
Leave the card inserted until **Saved** appears. The player keeps the previous valid copy
and can recover it if the latest playlist file is incomplete.

| Saved playlists | Songs in a playlist | Naming keyboard |
| --- | --- | --- |
| ![Saved playlists](images/playlists.png) | ![Songs in a playlist](images/playlist-tracks.png) | ![Naming keyboard](images/playlist-name.png) |

## Transport controls

- **Volume** opens eight volume steps plus mute. Gain changes use a short ramp.
- **Pause/Play** fades to or from silence. With no track selected, Play opens the Library.
- **Restart** rereads the current SD file or reloads the private embedded image, then fades in.
- **Views** opens the view selector. **Back** returns to the parent screen.
- **Library** opens the game browser directly. Tap the track header for metadata or the meters for all eight voices.

## Landscape and full-screen plots

Hold the display horizontally. Tap **Views → Settings → Flip 180** to reverse the display
and touch coordinates together. The player restores your orientation at startup.

Tap **Full** on the dashboard, ARAM, Voice Map, Waterfall, or Spectrum. The square maps
fill the 450-pixel height. The history plots span the 600-pixel width and retain their
time and frequency or address scales. Tap the expanded ARAM map to switch between
Activity and Data. Use **Back** to restore the controls. Select a voice before expanding
Voice Map to keep that voice isolated.

A button activates when the touch is released inside the original target. Moving far enough away
from the initial touch cancels the tap.

## Views

- **Player** shows a compact ARAM map, eight voice meters, playback time, volume, and stereo
  levels. Tap the map to switch between Activity and byte-value Data modes. The compact map
  returns to Activity mode when another screen is opened.
- **ARAM** fills the main content area with all 65,536 addresses. Tap the map to switch between
  Activity and byte-value Data modes. Back returns to the Player view.
- **Voices** shows all eight voices together. Tap a voice card for pitch, envelope, BRR, volume, and DSP
  state details.
- **Voice Map** colors ARAM by the S-DSP voice fetching BRR sample data. Each group spans
  16 bytes by default or 8 with High-Res. White means several voices read from the group during the same interval.
  Tap a voice to hear it alone and trace its sample reads at byte resolution. Tap other
  voices to add them to the mix. Tap a selected voice to remove it. Clearing the last
  selection or leaving Voice Map restores the full mix. Existing echo can trail off.
- **Waterfall** shows ARAM activity with the newest row at the top.
  At 1×, each row covers 50 ms on average. Addresses increase from left to right in 256-byte pages.
  White marks a page with more than one access type.
- **Spectrum** shows a spectrogram of the stereo output after volume adjustment. At 1×,
  the standard plot holds 5.12 seconds in 32 ms rows. Color runs from quiet on the left
  of the legend to loud on the right.
- **DSP** switches between decoded mix/echo state and the raw 128-register matrix.
- **Track** shows ID666 title, game, artist, dumper, comments, source file, and elapsed time.
- **Library** browses game folders and tracks with four rows plus Games/Prev/Next.
- **Settings** controls the visualizers and orientation. Tap **Diagnostics** for audio
  and display counters, then **Visuals** to return.

## Reading the Player dashboard

- **Track header** shows the ID666 track title and game name. The cyan status line reports the
  playback state and whether the track came from the SD card or private embedded fallback.
- **ARAM map** represents all 65,536 audio-RAM addresses. Each horizontal row corresponds to one
  256-byte page. Tap the map to switch between recent Activity and byte-value Data modes.
- **Voices 1-8** represents the eight S-DSP sampled voices. In each meter, the green fill is the
  voice's current envelope level from `0x000` through `0x7FF`. The thin orange line is the voice's
  pitch-register value positioned across its `0x0000` through `0x3FFF` range. These meters expose
  synthesizer state; they are not eight conventional audio-volume meters.
- **Elapsed / INF** shows playback time. `INF` indicates that the player continues playback
  indefinitely rather than applying SPC duration or fade tags.
- **VOL** shows the selected master-volume step as a percentage.
- **L / R** bars show recent left and right PCM peak levels after the voices have been mixed.
- **Volume, Pause/Play, and Restart** provide the primary transport controls. **Views** opens the
  detailed visualizers, track information, library, and settings.

For background on the SPC700, S-DSP, ARAM, and SPC file format, see
[SNES audio and SPC files](snes-audio.md).

## Interface gallery

| Player dashboard | View selector |
| --- | --- |
| ![Player dashboard](images/player.png) | ![View selector](images/view-menu.png) |
| Player ARAM Data | Full-screen ARAM Data |
| ![Player ARAM Data](images/player-data.png) | ![Full-screen ARAM Data](images/aram-data.png) |
| Track library | Track metadata |
| ![Track library](images/library.png) | ![Track metadata](images/track.png) |
| Game initials | Per-voice BRR map |
| ![Game initials](images/library-jump.png) | ![Per-voice BRR map](images/voice-map.png) |
| ARAM Waterfall | Stereo spectrogram |
| ![ARAM Waterfall](images/waterfall.png) | ![Stereo spectrogram](images/spectrum.png) |
| Voice overview | Voice details |
| ![Voice overview](images/voices.png) | ![Voice details](images/voice-detail.png) |
| DSP summary | DSP register matrix |
| ![DSP summary](images/dsp.png) | ![DSP register matrix](images/dsp-registers.png) |
| Settings and diagnostics | ARAM Activity |
| ![Settings and diagnostics](images/settings.png) | ![ARAM Activity map](images/aram-activity.png) |

Full-screen previews include [ARAM Activity](images/aram-full.png), [ARAM Data](images/data-full.png),
[Voice Map](images/voice-map-full.png), [Waterfall](images/waterfall-full.png), and
[Spectrum](images/spectrum-full.png).

## Visualizer rate

The default rate is 60 Hz. Tap the **30 Hz/60 Hz** button in Settings to switch rates.
The selected rate controls regular map snapshots and UI model updates. Waterfall and Spectrum
use their own audio-based time scales. The player can skip visual updates to preserve audio
when display transfers take longer or the audio buffer runs low.

### Visualizer settings

Tap a tile in **Views → Settings** to change its value. Use **−** and **+** beside
Brightness to adjust the display from 10% to 100% in ten-point steps. The player saves
brightness, orientation, map rate, both history speeds, spectrum axis, palette, High-Res and ARAM Backdrop
to onboard flash after 1.2 seconds without further changes. Allow two seconds before
turning the player off. If **Save failed** appears, restart and change the setting again.

- **Spectrum Axis** cycles through Mel (default), Log and Linear. Mel gives lower notes
  more room. Log gives each octave equal space, starting at 31.25 Hz. Linear gives
  equal space to equal frequency intervals. All three end at 16 kHz.
- **Palette** cycles through Ember, Ocean, Rainbow and Mono. The sample strip previews
  the spectrogram colors. ARAM Data keeps its own color scale.
- **High-Res** reduces the Voice Map overview from 16 to 8 bytes per group. Waterfall
  divides ARAM across every column. In **Full**, Waterfall and Spectrum draw 600 × 250
  independent plot positions, covering 12.5 and 8 seconds respectively at 1×. Switching
  between compact and Full starts a fresh history in this mode. The FFT spacing stays
  at 31.25 Hz. Enlarged byte maps keep the same 256 × 256 address grid.
- **ARAM Backdrop** places a dim snapshot of byte values beneath Activity and Voice Map
  markers. Zero is black. The backdrop refreshes less often than the markers and
  can lag while audio buffers refill.

High-Res and ARAM Backdrop start off. Both require 75,000 bytes of validated PSRAM
beyond the Library workspace. **No RAM** means that space is unavailable.

### History speed

Tap **Waterfall** or **Spectrum** in **Views → Settings** to change that plot’s speed.
Both default to **1×**. Slower speeds show more history. Faster speeds spread short
events across more rows. Playback speed stays the same.

| Speed | Waterfall | Waterfall, High-Res Full | Spectrum | Spectrum, High-Res Full |
| --- | ---: | ---: | ---: | ---: |
| ¼× | 32 s | 50 s | 20.48 s | 32 s |
| ½× | 16 s | 25 s | 10.24 s | 16 s |
| 1× | 8 s | 12.5 s | 5.12 s | 8 s |
| 2× | 4 s | 6.25 s | 2.56 s | 4 s |

The standard times apply to the compact view and to Full with High-Res off.
At slower speeds, Spectrum keeps the strongest level in each frequency bin
during the row. At 2×, successive 32 ms windows overlap by 16 ms.

## Settings diagnostics

- **Map** shows completed plot updates per second. **TE** is the measured
  panel pulse period in microseconds. A zero period means the player is
  sending plots without synchronization. Live plots use automatic synchronization with the panel.
- **TX** is the most recent live plot transfer duration in microseconds.
  **Wait** is the time between preparing that plot and starting its transfer.
  A plot that is already clear of the predicted scan needs no deliberate delay.

- **Gap** shows the shortest and longest intervals between completed plot transfers
  in the last complete one-second sampling window. It excludes full-page redraws
  and starts a new window after a pause longer than 250 ms.
- **Audio** reports whether I2S DMA started.
- **Silence frames** counts unintentional silent output.
- **Underrun blocks** counts DMA requests that found no queued PCM block.
- **DMA** counts late audio DMA service.
- **A-Drop** counts dropped audio-status snapshots.
- **V-Drop** counts dropped visual snapshots.
- **Buf Min** is the lowest observed number of queued stereo frames.
- **Render** is the longest measured SPC block rendering time in microseconds.
- **GUI** is the longest measured Core 1 work slice in microseconds.
