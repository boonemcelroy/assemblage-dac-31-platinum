# User manual

wavRely Assemblage DAC 3.1 Platinum, version 1.4.0

![Front panel](images/faceplate.png)

## Contents

1. [What the plugin is](#1-what-the-plugin-is)
2. [Requirements](#2-requirements)
3. [Install](#3-install)
4. [Quick start](#4-quick-start)
5. [The front panel](#5-the-front-panel)
6. [The filter switch (PHASE)](#6-the-filter-switch-phase)
7. [The noise switch (MUTE)](#7-the-noise-switch-mute)
8. [Playing HDCD](#8-playing-hdcd)
9. [Levels, bit depth and sample rates](#9-levels-bit-depth-and-sample-rates)
10. [Automation, sessions and latency](#10-automation-sessions-and-latency)
11. [The standalone app](#11-the-standalone-app)
12. [Specifications](#12-specifications)
13. [How it differs from the hardware](#13-how-it-differs-from-the-hardware)
14. [Troubleshooting](#14-troubleshooting)
15. [Uninstall](#15-uninstall)
16. [License](#16-license)

## 1. What the plugin is

The plugin emulates one hardware D/A converter, the Assemblage DAC 3.1 Platinum by The Parts Connection / Sonic Frontiers. Audio goes in as the digital signal the unit would receive, and comes out as a perfect capture of its balanced XLR outputs would sound.

It models the unit part by part: the PMD-200 HDCD decoder and filter, four PCM1704U-K converters, the OPA627BP analog stages, the power supply and the dual-PLL clock. [DESIGN.md](DESIGN.md) explains the signal path, and [COMPONENTS.md](COMPONENTS.md) covers each part, with sources and assumptions.

Like the real unit, it has no tone controls. It has two switches, and both start in the position that matches the original emulation.

**About the name.** Version 1.4.0 is released as **wavRely Assemblage DAC 3.1 Platinum PMD200 Test**. It has its own plugin ID, so it installs next to an earlier version, such as 1.2.0, without replacing it.

## 2. Requirements

| System | Formats | Notes |
|---|---|---|
| Windows 10 or later, 64-bit | VST3, standalone | Installer or zip |
| macOS 11 or later, Apple silicon and Intel | VST3, AU, AAX, standalone | AAX loads only in Pro Tools Developer |
| Linux, x64 | VST3, LV2, standalone | Built on Ubuntu 24.04 |

One stereo instance at 44.1 kHz uses about a fifth of one processor core. That figure comes from the development machine; yours will differ.

## 3. Install

Close the audio host first. Afterwards, rescan plugins if the host does not find the new one by itself.

The builds have no commercial code signature, so Windows and macOS warn about them.

### Windows

1. Run `wavRely-Assemblage-DAC-3.1-Platinum-PMD200-Test-1.4.0-Windows-x64-Setup.exe`.
2. If SmartScreen appears, choose **More info**, then **Run anyway**.
3. Choose the VST3 plugin alone, or the plugin and the standalone app.

The plugin goes to `C:\Program Files\Common Files\VST3\`. To install by hand, copy the `.vst3` folder from the Windows zip to that location.

### macOS

Unzip the macOS package and copy the formats you need:

| Format | Copy to |
|---|---|
| `.vst3` | `~/Library/Audio/Plug-Ins/VST3/` |
| `.component` (AU) | `~/Library/Audio/Plug-Ins/Components/` |
| `.aaxplugin` | `/Library/Application Support/Avid/Audio/Plug-Ins/` |
| `.app` (standalone) | `/Applications/` |

Then clear the download flag once on each copied item, or macOS will block it:

```
xattr -dr com.apple.quarantine "$HOME/Library/Audio/Plug-Ins/VST3/wavRely Assemblage DAC 3.1 Platinum PMD200 Test.vst3"
xattr -dr com.apple.quarantine "$HOME/Library/Audio/Plug-Ins/Components/wavRely Assemblage DAC 3.1 Platinum PMD200 Test.component"
sudo xattr -dr com.apple.quarantine "/Library/Application Support/Avid/Audio/Plug-Ins/wavRely Assemblage DAC 3.1 Platinum PMD200 Test.aaxplugin"
```

### Pro Tools

The AAX build is for testing, on macOS only. It has no PACE signature, so regular Pro Tools will not load it. It needs Pro Tools Developer, which comes with an [Avid AAX developer account](https://developer.avid.com/aax/). The binary has been checked to load on macOS, but it has not been tested in Pro Tools. It is listed under **Harmonic**.

### Linux

Copy the `.vst3` folder to `~/.vst3/` and the `.lv2` folder to `~/.lv2/`.

## 4. Quick start

1. Insert the plugin as the last one in the chain, or on a track that plays the file you want to hear through the unit.
2. Play. The **LOCK** light comes on.
3. Click **PHASE** to compare the two filter sets, and **MUTE** to compare with and without background noise.
4. For an HDCD disc rip, follow [Playing HDCD](#8-playing-hdcd).

When you export, choose the final bit depth in the host. If you export to 16 or 24 bits, use the host's dither as usual.

## 5. The front panel

The panel is a render of the real unit's black faceplate. Two buttons and four lights are live. The rest is part of the picture.

| Panel item | Works | What it does |
|---|---|---|
| INPUT button, I²S / ST / TOS / XLR / BNC / RCA lights | No | Always shows XLR selected |
| **PHASE** button | Yes | Switches the PMD-200 filters |
| **180°** light | Yes | On when the new filters play |
| Blue power light | No | Always on |
| **MUTE** light | Yes | On when the background noise is off |
| **MUTE** button | Yes | Switches the background noise |
| DE-EMPH light | No | Always off: a host does not send an emphasis flag |
| **LOCK** light | Yes | On once the host has sent audio to the plugin |
| **HDCD** light | Yes | On while HDCD is being decoded |
| ON / OFF button | No | Use the host's bypass instead |

A caption under each working button shows its state. Hold the pointer over the button for a reminder of what it does.

> **PHASE does not invert polarity, and MUTE does not mute the music.** The plugin reuses these two buttons of the hardware panel for its own switches.

With both switches on, the panel looks like this:

![Front panel with the new filters on and the noise off](images/faceplate-new-filters-noise-off.png)

## 6. The filter switch (PHASE)

The real unit's PMD-200 chip was never fully documented. The plugin holds two sets of filters, and you can switch between them while audio plays.

* **FILTERS: OLD** (180° light off, the default): the filters used up to version 1.2.0.
* **FILTERS: NEW** (180° light on): follows the published papers and data sheets more closely.

| Material | Difference between OLD and NEW |
|---|---|
| 44.1 / 48 kHz | None, except on HDCD recordings that use the transient filter |
| 44.1 / 48 kHz HDCD, transient filter in use | NEW is flat to 16 kHz and cuts above 22.05 kHz far more strongly |
| 88.2 / 96 kHz | NEW is gentler, with less ringing: −3 dB at 0.441 of the sample rate (42.3 kHz at 96 kHz) |
| 176.4 / 192 kHz | None |

The change is a 10 ms crossfade, so it does not click.

## 7. The noise switch (MUTE)

* **NOISE: ON** (MUTE light off, the default): the unit as it is, with about −112 dBFS of hiss, measured from 20 Hz to 20 kHz.
* **NOISE: OFF** (MUTE light on): no hiss and no mains hum. Silence in gives silence out.

Only the noise changes. The filters, converter and op-amp distortion, power-supply sag and clock jitter stay as they are. The change fades over 10 ms.

Turn the noise off when you use several instances, or when a later stage adds a lot of gain. Leave it on for the most faithful emulation.

## 8. Playing HDCD

HDCD hides its control code in the lowest bit of a 16-bit recording. The plugin decodes it, as the unit does, but only when that bit arrives untouched.

1. Use a bit-exact 16-bit file, such as a lossless rip of an HDCD disc. MP3, AAC and other lossy files lose the code.
2. Keep the project at the file's own sample rate, so that the host does not resample it.
3. Put the plugin first. Add no gain, fade, pan, dither, time-stretch or other plugin before it, and leave the clip gain at 0 dB.
4. Play. The **HDCD** light comes on when the code is found.

A pan law or fader placed after the plugin does no harm.

If the light stays off, the disc may not be HDCD, or something before the plugin is changing the audio. HDCD recordings with peak extension can come out as high as +6 dBFS, so leave headroom after the plugin and lower the level before you export to a fixed-point file.

## 9. Levels, bit depth and sample rates

* **Level.** Material without HDCD passes at unity gain: 0 dBFS in is 0 dBFS out, within 0.05 dB per channel. The small difference between the channels belongs to the emulated unit.
* **Bit depth.** Audio is never rounded inside the plugin. Processing is 64-bit. The output is 32-bit float, or 64-bit in hosts that support it.
* **Sample rates.** Use 44.1, 48, 88.2, 96, 176.4 or 192 kHz.
* **Channels.** Stereo in and out, mono in and out, or mono in and stereo out.

## 10. Automation, sessions and latency

| Parameter in the host | Values | Default |
|---|---|---|
| New PMD-200 Filters | Off, On | Off |
| Noise | Off, On | On |

* Both can be automated and are saved with the session. There are no factory presets.
* Sessions saved before a switch existed open with that switch at its default.
* Latency is 183 samples at every sample rate, which is 4.1 ms at 44.1 kHz. Hosts with delay compensation correct for it automatically.
* Every instance is the same unit. Part tolerances and noise come from fixed seeds.

**Known issue with bypass.** When a host uses the plugin's own bypass call, the audio passes without the 183-sample delay, so bypassed audio plays 183 samples early. This matters when you compare bypassed and processed audio, or run parallel tracks. Compare against a duplicate track without the plugin instead.

## 11. The standalone app

The standalone app processes live input from an audio interface. It cannot open or play files.

Its input starts muted to prevent feedback. To hear it, choose **Options > Audio/MIDI Settings** and untick **Mute audio input**. Select the audio device and sample rate in the same window. Use headphones if a microphone is the input.

## 12. Specifications

Measured on the emulation with `tools/measure.py`, with the noise on:

| Measurement | Result |
|---|---|
| Frequency response, 44.1 kHz | −0.02 dB at 20 Hz, −0.06 dB at 15 kHz, −0.09 dB at 20 kHz |
| THD+N, 1 kHz, 0 dBFS | −102.5 dB (0.0008 %) |
| THD+N, 1 kHz, −20 dBFS | −77.5 dB left, −79.2 dB right |
| Noise with digital silence | −112 dB, unweighted, 20 Hz to 20 kHz |
| Hum | Below −150 dBFS |
| Linearity | Within 0.1 dB down to −80 dBFS |
| Clock jitter | 2.0 ps rms above 10 Hz |
| Latency | 183 samples |

## 13. How it differs from the hardware

* **No 24-bit rounding.** The real unit accepts at most 24 bits and rounds inside its filter chip. The plugin keeps everything below the 24th bit.
* **Two switches the hardware does not have.** PHASE and MUTE on the panel do other jobs here, as described above.
* **Estimated values.** No schematic is public, so the analog filter values are estimates, and so are the HDCD transient filter and the 88.2 / 96 kHz filter. [DESIGN.md](DESIGN.md#estimates-no-schematic-is-public) lists every estimate.
* **No measurement against a real unit.** The figures come from data sheets, reviews and the emulation itself.

## 14. Troubleshooting

| Problem | What to do |
|---|---|
| The host does not list the plugin | Check the folder in [Install](#3-install), then rescan. On macOS, run the `xattr` command. |
| macOS says the plugin is damaged or cannot be checked | Run the `xattr` command for that file. |
| Windows blocks the installer | Choose **More info**, then **Run anyway**. |
| Pro Tools does not load the plugin | Regular Pro Tools needs a PACE signature, which this build does not have. |
| LOCK stays off | The host is not sending audio. Press play, and check that the plugin and track are active. |
| HDCD stays off | Follow [Playing HDCD](#8-playing-hdcd). |
| PHASE makes no audible difference | At 44.1, 48, 176.4 and 192 kHz the two filter sets are identical, apart from HDCD material that uses the transient filter. |
| Hiss builds up over several instances | Turn the noise off with **MUTE**. |
| Level goes above 0 dBFS | Peak-extended HDCD does this. Lower the level after the plugin. |
| The standalone app is silent | Untick **Mute audio input**, as described in [The standalone app](#11-the-standalone-app). |
| Playback crackles | Raise the host's buffer size, or freeze or render the track. |

## 15. Uninstall

* **Windows:** open **Settings > Apps > Installed apps** and uninstall **wavRely Assemblage DAC 3.1 Platinum PMD200 Test**. If you copied the plugin by hand, delete its folder.
* **macOS and Linux:** delete the files you copied in [Install](#3-install).

## 16. License

The plugin is free software under the [GNU Affero General Public License, version 3](../LICENSE), and comes with no warranty. [THIRD-PARTY-NOTICES.txt](../THIRD-PARTY-NOTICES.txt) lists the other software in it.

This is an independent emulation. It is not made or endorsed by the makers of the original hardware, and their product names and trademarks belong to their owners.
