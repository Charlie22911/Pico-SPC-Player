# Pico-SPC-Player

Pico-SPC-Player is a standalone, software-emulated SNES SPC music player for the Waveshare
RP2350 Touch AMOLED 2.41. It plays SPC files from a FAT32 or exFAT microSD card through an
external PCM5102A I2S DAC and presents a finger-operated interface with live ARAM, voice, and
DSP views.

<p align="center">
  <img src="docs/images/player.png" width="30%" alt="Pico-SPC-Player playback dashboard">
  <img src="docs/images/playlist-tracks.png" width="30%" alt="Pico-SPC-Player playlist tracks">
  <img src="docs/images/spectrum.png" width="30%" alt="Pico-SPC-Player stereo spectrogram">
</p>

## Get started

1. Connect a PCM5102A I2S DAC and powered audio output to the Waveshare RP2350 Touch AMOLED 2.41. See [wiring and hardware](docs/hardware.md).
2. Copy `Pico-SPC-Player.uf2` from the [latest release](https://github.com/Charlie22911/Pico-SPC-Player/releases/latest) to the board in BOOTSEL mode.
3. Put your SPC files on a FAT32 or exFAT microSD card, one folder per game. Insert the card, then open **Library** to choose a track. See [card layout and playback](docs/user-guide.md#preparing-the-card).

## Features

- 600 × 450 landscape touchscreen with a 180° flip option.
- 32 kHz stereo software emulation of the SPC700 and S-DSP.
- Game and track browsing with ID666 titles, alphabetical jumps, and on-card playlists.
- ARAM Activity and Data maps, per-voice BRR tracing and auditioning, Waterfall, Spectrum, and live DSP state.

## Documentation

| Topic | Guide |
| --- | --- |
| Playback, playlists, screen controls, and visualizers | [User guide](docs/user-guide.md) |
| Board, DAC, and connections | [Hardware](docs/hardware.md) |
| Firmware builds, flashing, and embedded SPC builds | [Building](docs/building.md) |
| Audio, SD card, and visualization issues | [Troubleshooting](docs/troubleshooting.md) |
| How the SNES plays audio and what SPC files store | [SNES audio](docs/snes-audio.md) |
| Firmware internals | [Architecture](docs/architecture.md), [visualizers](docs/aram-visualizer.md), [UART diagnostics](docs/uart-diagnostics.md) |
| Project changes and contributions | [Changelog](CHANGELOG.md), [Contributing](CONTRIBUTING.md) |

## Licensing

Project-owned code is MIT-licensed. The firmware also contains separately licensed third-party
components, including the LGPL-licensed `snes_spc` emulator. See [LICENSE](LICENSE),
[NOTICE.md](NOTICE.md), and [third_party/manifest.json](third_party/manifest.json). No SPC music
is included or downloaded by this repository.
