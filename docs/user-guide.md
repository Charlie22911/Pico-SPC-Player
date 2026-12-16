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
game. The SRAM fallback supports 96 games and 192 tracks per game. Games and tracks are
sorted by name. Tap **A-Z** to jump to a game by its first letter. **Back** returns to the
game page you were browsing.

## Startup and playback

With a readable SD card inserted, the player scans the game folders and waits for a selection. It
does not autoplay the first track. Open **View**, select **Library**, choose a game, and then choose
a track. The three visible track rows load their ID666 titles in the background. A long title
pauses at each end and scrolls back and forth.

Without a detected card, a privately embedded track appears only if the firmware was configured
with `PICO_SPC_EMBEDDED_FILE`. A normal public build instead asks for a card.

Playback continues indefinitely because SPC fade and duration tags are not used to stop tracks.

## Playlists

Open **Library → Playlists → New Playlist**. Tap **Save** to take the suggested name, or
tap **Clear** and type a name of up to 24 characters. The keyboard has an **SP** key for
spaces, **<** for backspace, and a **123** toggle for numbers and punctuation.

Open a playlist and tap **Add Songs**. Use the Library and **A-Z** to find games, and tap
tracks to mark them. Tap a newly marked track again to unmark it. **Done** shows how many
new songs will be saved. Close the picker to discard pending selections. From the current
song's **Track** view, **Add to Playlist** saves that song directly to a playlist you choose.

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
- **View/Close** opens the view selector or returns to the player dashboard.

A button activates when the touch is released inside the original target. Moving far enough away
from the initial touch cancels the tap.

## Views

- **Player** shows a compact ARAM map, eight voice meters, playback time, volume, and stereo
  levels. Tap the map to switch between Activity and byte-value Data modes. The compact map
  returns to Activity mode when another screen is opened.
- **ARAM** fills the main content area with all 65,536 addresses. Tap the map to switch between
  Activity and byte-value Data modes. Close returns to the Player view.
- **Voices** shows voices 1-4 or 5-8. Tap a voice card for pitch, envelope, BRR, volume, and DSP
  state details.
- **Voice Map** colors ARAM by the S-DSP voice fetching BRR sample data. Each group spans
  16 bytes. White means several voices read from the group during the same interval.
  Tap a numbered button to see that voice at one pixel per byte. Tap it again to show all
  eight voices. The DSP can fetch samples even when a voice is silent.
- **Waterfall** shows eight seconds of ARAM activity with the newest row at the top.
  Each row covers 50 ms on average. Addresses increase from left to right in 256-byte pages.
  White marks a page with more than one access type.
- **Spectrum** shows a spectrogram of the stereo output after volume adjustment. Each row
  covers 32 ms and the plot holds 5.12 seconds. The three equal sections cover 0–1, 1–4,
  and 4–16 kHz. Read the color scale from quiet on the left to loud on the right.
- **DSP** switches between decoded mix/echo state and the raw 128-register matrix.
- **Track** shows ID666 title, game, artist, dumper, comments, source file, and elapsed time.
- **Library** browses game folders and tracks with three finger-sized rows plus Back/Prev/Next.
- **Settings** shows clock, visualizer rate, and live diagnostics.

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
- **Volume, Pause/Play, and Restart** provide the primary transport controls. **View** opens the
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

## Visualizer rate

The firmware starts at 60 Hz. Tap the **Visualizer 30 Hz/60 Hz** row in Settings to switch rates.
The selected rate controls regular map snapshots and UI model updates. Waterfall and Spectrum
use their own audio-based time scales. The player can skip visual updates to preserve audio
when display transfers take longer or the audio buffer runs low.

## Settings diagnostics

- **Audio** reports whether I2S DMA started.
- **Silence frames** counts unintentional silent output.
- **Underrun blocks** counts DMA requests that found no queued PCM block.
- **DMA** counts late audio DMA service.
- **A-Drop** counts dropped audio-status snapshots.
- **V-Drop** counts dropped visual snapshots.
- **Buf Min** is the lowest observed number of queued stereo frames.
- **Render** is the longest measured SPC block rendering time in microseconds.
- **GUI** is the longest measured Core 1 work slice in microseconds.
- **Map** is the last measured display rate for a map or scrolling plot.
