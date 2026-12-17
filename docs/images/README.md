# Interface previews

The [user guide](../user-guide.md#interface-gallery) shows previews rendered by the firmware UI.
To regenerate them with a local SPC file:

```sh
cmake -S tests -B build-host -G Ninja
cmake --build build-host --target gui_preview
python3 tools/render_doc_images.py --spc /path/to/track.spc
```

The SPC supplies metadata, ARAM and DSP state, voice traces, and PCM for Spectrum. The
file stays local. Library and playlist screens use sample entries. Omit `--spc`
to render with sample data.
