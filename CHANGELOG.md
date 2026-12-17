# Changelog

## 0.2.0 - 2026-12-17

- Added FAT32 and exFAT playlist saves, on-screen naming, batch selection, and manual track
  navigation.
- Added UTF-8 filesystem paths, GPT support, and PSRAM-backed catalogs for up to 4,096 games
  and 2,048 tracks per game. Added A–Z navigation and the optional `/Soundtracks` layout.
- Added per-voice BRR tracing, ARAM Waterfall, and a stereo spectrogram.
- Added the landscape interface, a 180° flip option, saved settings, and full-screen visualizers.
- Added independent Waterfall and Spectrum speeds, spectrum palettes and scales, and High-Res views.
- Synchronized plot transfers automatically to the panel scan. Moved additional SPC and DSP hot paths
  into SRAM and reduced Spectrum polling during display waits to improve audio headroom.

## Earlier releases

See the tagged release notes for [0.1.2](https://github.com/Charlie22911/Pico-SPC-Player/releases/tag/v0.1.2),
[0.1.1](https://github.com/Charlie22911/Pico-SPC-Player/releases/tag/v0.1.1), and
[0.1.0](https://github.com/Charlie22911/Pico-SPC-Player/releases/tag/v0.1.0).
