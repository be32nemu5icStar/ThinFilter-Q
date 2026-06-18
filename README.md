# ThingEQ

ThingEQ is a JUCE-based VST3 equalizer for quick tone shaping, dynamic EQ work, mid/side editing, spectrum inspection, and Delta monitoring.

## Features

- Up to 12 EQ bands, with 5 bands enabled by default.
- Band types: Bell, Low Shelf, High Shelf, Low Cut, and High Cut.
- Per-band enable and type selection.
- Frequency, gain, Q, and cut slope controls.
- Low Cut and High Cut slope choices: 6, 12, 18, 24, and 48 dB/oct.
- Dynamic EQ per gain-based band, with threshold, attack, release, and ratio controls.
- Ratio choices: 2:1, 4:1, and 10:1.
- Stereo and Mid/Side edit modes.
- Real-time spectrum display fixed at 2048 FFT resolution.
- Gain-reduction overlay for dynamic EQ activity.
- Delta mode for monitoring the removed/changed signal.
- Responsive EQ curve display with draggable band nodes.
- VST3 build target.

## Usage

1. Insert ThingEQ on an audio track.
2. Choose the edit mode:
   - Stereo edits the normal stereo signal.
   - M/S enables Mid or Side editing from the channel selector.
3. Select a band from the Band menu.
4. Choose the band Type.
5. Adjust the first-row controls:
   - Frequency moves the band along the spectrum.
   - Gain adjusts Bell/Shelf boost or cut.
   - Q adjusts bandwidth or cutoff resonance.
   - Slope is active only for Low Cut and High Cut.
6. Use the graph directly:
   - Drag a node horizontally to change frequency.
   - Drag vertically to change gain for gain-based bands.
   - Drag vertically on cut bands to adjust Q.
   - Double-click empty graph space to add a band.
7. Enable Dynamic for Bell, Low Shelf, or High Shelf bands to use dynamic EQ controls.
8. Use Delta in the top-right corner to listen to the difference between dry and processed audio.

## Delta Mode

Delta mode outputs `dry - processed`, so you hear what the EQ is removing or changing. When Delta is enabled, the live spectrum switches to the Delta signal and changes to a pale pink color. Turning Delta off restores normal output and the normal blue spectrum.

## Build

This project builds with CMake and JUCE.

```sh
cmake --build Builds/CMake/build/release
```

The release build installs the VST3 to:

```text
~/Library/Audio/Plug-Ins/VST3/ThingEQ.vst3
```

If JUCE is installed somewhere other than the default local path, set `JUCE_DIR` before configuring/building.

## Version

ThingEQ 1.0.3  
2026-06-18

### 1.0.3

- Fixed Low Cut and High Cut slope control enablement when changing band type.
- The Slope knob now becomes available immediately after selecting Low Cut or High Cut.
- The Slope knob now becomes disabled immediately after switching back to Bell or Shelf modes.
