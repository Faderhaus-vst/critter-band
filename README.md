# Critter Band

Sing, hum or beatbox into your microphone and your DAW plays it. Critter Band is a standalone Windows app that runs
next to FL Studio (or any other DAW) and shows up there as a MIDI keyboard.

![Critter Band: Hummingbird, Live](docs/screenshot.png)

![Critter Band in dark mode: Bee, Live](docs/screenshot-dark.png)

Three animals, three roles. Each has a **Live** mode (play as you sing) and an **Edit Mode** (record, place notes by
hand, play back, drag to the DAW). Only the animal you have open sounds.

| Animal | Role | MIDI |
|---|---|---|
| **Hummingbird** | Lead: the pitch you sing, optionally snapped to the key (retune in ms) | channel 1 |
| **Bee** | Chords: a diatonic chord under every note you sing (3 or 4 notes), or hold one from the palette | channel 2 |
| **Frog** | Drums: beatbox becomes kick, snare and hi-hat (36 · 38 · 42 like GM/FPC, changeable), with learning | channel 10 |

- **Key:** root and scale (major, minor, modes, harmonic minor, pentatonics, chromatic) are shared by all animals.
  *Find key* suggests keys that fit the notes you placed.
- **Follows your voice:** the visible note range scrolls smoothly with what you sing (or stays fixed).
- **Slides:** when you glide between notes, the note (Hummingbird) or chord (Bee) waits until your voice lands, so
  passing notes don't retrigger. *Reaction* sets how long it waits (fast, medium, calm).
- **Microphone:** a short calibration (2 s silence, 3 s singing or beatbox) sets sensitivity and voice range.
- **Instruments:** each animal has its own instrument and volume: built-in flute, honeycomb pad and pond kit, or any
  VST3 instrument.
- **Edit Mode:** piano roll (Hummingbird, Bee) and drum lanes (Frog) with undo, eraser, grid, quantize, tempo with tap,
  count-in and metronome. *Drag to DAW* exports a MIDI file.
- **English and German** (switch in the settings).
- **Own track per animal:** Hummingbird, Bee and Frog each have their own notes, recording and undo. To reuse a
  melody in another animal, drag it over as MIDI (it is copied, not linked).
- **Drag MIDI in:** drop a `.mid` file (from Explorer, FL Studio or *Drag to DAW*) onto an animal. Bee turns simultaneous
  notes into chords (top note = melody) and harmonizes a plain melody, Hummingbird takes the top voice, Frog maps the
  notes to kick, snare and hi-hat. Notes snap to the grid, the import starts where you drop it and is one undo step.
  While dragging, hold over an animal tab for a moment to switch to it.
- **Light and dark:** *Appearance* in the settings (System, Light, Dark); System follows the Windows app mode.

## MIDI port "Critter Band"

Critter Band creates its own virtual MIDI port **"Critter Band"** through **Windows MIDI Services** (Windows 11 25H2 or
later, no extra driver). The Microsoft library `Windows.Devices.Midi2.dll` ships next to `Critter Band.exe`. You can
also pick any existing MIDI output in the settings (for example a loopMIDI port).

### In FL Studio

1. Start **Critter Band.exe** and choose microphone and audio device in the settings (gear icon).
2. FL Studio: **Options → MIDI settings → Input**, select **Critter Band**, turn on **Enable**.
3. Pick an instrument in the Channel Rack and sing with **Hummingbird**. Use **Bee** for chords, and **Frog** with
   FPC (or another drum instrument) for beatbox.

> **Known Windows issue (Nov 2026):** when a program closes a virtual MIDI device, the Windows MIDI service can hang
> (microsoft/MIDI #1047, #1236, #1348). If it does, restart Windows, or run
> `Stop-Process -Name midisrv -Force; Start-Service midisrv` in an admin PowerShell.

## Build

Requirements: Windows 10/11 x64, Visual Studio 2022 (C++), CMake 3.22+, Windows SDK 10.0.17134 or later.

```powershell
git clone --recursive https://github.com/Faderhaus-vst/critter-band.git
cd critter-band
.\third_party\get-midi2.ps1      # Windows MIDI Services API (NuGet Windows.Devices.Midi2, MIT)
cmake -S . -B build -A x64
cmake --build build --config Release --target Hummingbird_Standalone
```

If the JUCE download breaks off (it is a large repository), fetch only the pinned commit with
`git submodule update --init --depth 1`.

The app is then in `build\Hummingbird_artefacts\Release\Standalone\` (`Critter Band.exe` with
`Windows.Devices.Midi2.dll`). Without `third_party\midi2` it builds without its own MIDI port. (The internal target
is still called `Hummingbird`, the app's earlier name.)

### Tests

```powershell
cmake --build build --config Release --target PitchTest HummingbirdHostTest HummingbirdI18nTest DesignSystemTest
build\PitchTest_artefacts\Release\PitchTest.exe            # pitch tracking, chords, beatbox
build\Release\HummingbirdHostTest.exe                       # app, editor, MIDI output, animations
build\HummingbirdI18nTest_artefacts\Release\HummingbirdI18nTest.exe   # no missing translation
```

## How it works

| Part | Files | In short |
|---|---|---|
| Live tracker | `Source/Dsp/LiveNoteEngine.*` | YIN at ~16 kHz, a result every 2 ms, multi-scale windows, level gate, median against octave jumps, hysteresis (vibrato stays one note), optional pitch bend and key snapping |
| Offline analysis | `Source/Dsp/OfflineTranscriber.*` | pYIN with an HMM and Viterbi, tuning compensation, segmentation with hysteresis |
| Chords | `Source/Dsp/ChordEngine.*`, `Source/Dsp/Harmony.h` | diatonic chord per sung note, voiced under the melody; atomic chord changes, slide detection |
| Beatbox | `Source/Dsp/BeatboxDetector.*` | onset from fast/slow envelopes, spectral features, fixed rules or learned centroids |
| MIDI output | `Source/App/MidiSender.*`, `Source/App/VirtualMidiPort.*` | lock-free queue from the audio thread; Windows MIDI Services virtual device (C++/WinRT) or a WinMM output |
| UI | `Source/Ui/*`, `Source/PluginEditor.*` | flat, light look; animated scenes (flight, swarm, pond) drawn as vectors |

Settings are stored in `%APPDATA%\Faderhaus\Critter Band\`.

Note names follow FL Studio: MIDI 60 = C5.

## License

Critter Band is free software under the **GNU Affero General Public License v3.0** (see [LICENSE](LICENSE)).
It uses [JUCE](https://juce.com) (AGPLv3), the Manrope font (SIL Open Font License 1.1, `Resources/fonts`), Source Sans 3
(SIL OFL 1.1, `design/fonts`) and Microsoft's Windows MIDI Services API (MIT, downloaded at build time).

Deutsch: Eine deutsche Anleitung steht in [docs/README.de.md](docs/README.de.md).
