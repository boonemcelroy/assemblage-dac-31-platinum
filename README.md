# wavRely Assemblage DAC 3.1 Platinum: plugin emulation

![The plugin's front panel, a render of the black Assemblage DAC 3.1 Platinum faceplate](docs/images/faceplate.png)

**[User manual](docs/MANUAL.md)** · **[Downloads](../../releases)** · [Design notes](docs/DESIGN.md) · [Component models](docs/COMPONENTS.md)

This is an emulation of the Sonic Frontiers / Parts Connection Assemblage DAC 3.1 Platinum, available as VST3 (all platforms), AU and AAX (macOS), LV2 (Linux) and a standalone app. Insert it as the last plugin in a chain, or put it on a file you want to hear through the unit. It has two controls: the PHASE button compares two sets of digital filters, and the MUTE button turns the unit's background noise on or off.

The plugin models the PMD-200 HDCD decoder and 8x filter, four hand-selected PCM1704U-K R-2R converters in true differential, OPA627BP op amps throughout (I/V, servo, output with BUF634), Caddock resistors, a power supply simulated from the mains (HEXFRED bridges, Black Gate and OS-CON rail network) and the dual-PLL clock. See [docs/DESIGN.md](docs/DESIGN.md) for the signal path and measurements, and [docs/COMPONENTS.md](docs/COMPONENTS.md) for the model of every named part (Caddock, Black Gate, OS-CON, HEXFRED, PCM1704-K, OPA627BP, BUF634, regulators, dual PLL) with its sources and assumptions.

## Tips

* HDCD is decoded only when the plugin receives the untouched 16-bit stream. Feed it the file directly, with no gain, dither or other plugins before it. The HDCD LED shows when decoding is active.
* Audio is never rounded inside the plugin. Processing is 64-bit, and the output is 32-bit float, or 64-bit where the host supports it. Choose the bit depth of the final file in the host's export settings.
* Latency is 183 samples. Hosts that compensate plugin delay handle it automatically.
* Peak-extended HDCD can reach +6 dBFS, just as the real unit's output rises above its normal level. Leave headroom after it.
* The standalone app only processes live input and cannot play files. Its input starts muted to prevent feedback: untick **Options > Audio/MIDI Settings > Mute audio input** to hear it.

## Comparing the filters

Click **PHASE** on the panel. The caption under it and the 180° light show which PMD-200 filters are playing:

* **FILTERS: OLD** (light off, the default): the filters used up to version 1.2.0.
* **FILTERS: NEW** (light on): a gentler filter at 88.2 and 96 kHz, and a redesigned HDCD transient filter.

The change is click-free, works during playback, is saved with the session and can be automated ("New PMD-200 Filters"). At 44.1, 48, 176.4 and 192 kHz the two are identical, except on HDCD material that uses the transient filter.

## Turning the noise off

Click **MUTE** on the panel. It mutes the unit's background noise, not the music:

* **NOISE: ON** (light off, the default): the unit as it is, with about -112 dBFS of hiss (20 kHz bandwidth).
* **NOISE: OFF** (light on): no hiss and no mains hum. Silence in gives silence out.

The filters, converter and op-amp distortion, power-supply sag and clock jitter stay exactly as they are. The change fades over 10 ms, is saved with the session and can be automated ("Noise").

## Install

The [user manual](docs/MANUAL.md#3-install) has the full steps. The 1.4.0 release is named `wavRely Assemblage DAC 3.1 Platinum PMD200 Test`, so it installs next to an earlier version; its files carry that name in place of the one below.

* **macOS:** copy `wavRely Assemblage DAC 3.1 Platinum.vst3` to `~/Library/Audio/Plug-Ins/VST3/` and the `.component` to `~/Library/Audio/Plug-Ins/Components/`. The builds are unsigned, so run `xattr -dr com.apple.quarantine <file>` on each one once.
* **Pro Tools (macOS, testing only):** copy the `.aaxplugin` to `/Library/Application Support/Avid/Audio/Plug-Ins/` and run `sudo xattr -dr com.apple.quarantine <file>` on it once. It has no PACE signature, so it is only for Pro Tools Developer, which comes with an [Avid AAX developer account](https://developer.avid.com/aax/); regular Pro Tools will not load it. It is listed under **Harmonic**.
* **Windows:** run the `Setup.exe`. It installs the VST3 to `C:\Program Files\Common Files\VST3\` and, optionally, the standalone app. The installer is unsigned, so Windows SmartScreen may warn: choose **More info**, then **Run anyway**. From the zip instead, copy the `.vst3` folder to that same location yourself.
* **Linux:** copy the `.vst3` to `~/.vst3/` and the `.lv2` to `~/.lv2/`.

## Build

```
cmake -S . -B build -DASSEMBLAGE_BUILD_PLUGIN=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

On macOS, add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` for a universal binary. JUCE 9.0.7 is downloaded automatically. `.github/workflows/build.yml` builds all three platforms on GitHub Actions.

## Front panel

The panel is a Blender render of the real unit's black faceplate. The PHASE button switches the filters and the MUTE button switches the noise; the other buttons are part of the picture. The LOCK, HDCD, 180° and MUTE lights are live. To change the panel, edit the scripts in `art/` and render it again:

```
node art/make_artwork.js artwork.png            # white lettering (needs Playwright)
pip install bpy pillow
python art/render_faceplate.py artwork.png art/panel
```

## Measure

```
cmake -S . -B build && cmake --build build      # DSP core + offline renderer
python3 tools/measure.py build/assemblage_render
build/assemblage_render in.wav out.wav          # render a file through the unit
```

## License

Copyright (C) 2026 wavRely. This program is free software under the [GNU Affero General Public License, version 3](LICENSE) only, and comes with no warranty. The software it is built with has its own terms, listed in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).

This is an independent emulation, not made or endorsed by the makers of the original hardware. Product names and trademarks belong to their owners.
