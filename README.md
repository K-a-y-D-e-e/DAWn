# AI Driven DAW

A commercial-grade, FL Studio-inspired Digital Audio Workstation built for beat production, arrangement, mixing, and AI-assisted music creation.

The project is designed around editable musical data—MIDI, drum patterns, grooves, and synth/plugin triggers—so generated material remains controllable and suitable for commercial production.

## Install

1. Download `AI-Driven-DAW-Setup.exe` from the [latest release](https://github.com/K-a-y-D-e-e/DAWn/releases/latest).
2. Run it. Windows may say that it protected your PC, because the installer is not signed. Choose **More info**, then **Run anyway**.
3. Start **AI Driven DAW** from the Start menu or the desktop.

It needs 64-bit Windows 10 or 11, and nothing else: the grand piano, the co-producer and its Python are included. It installs for your user account only, without administrator rights. To update, run a newer installer. To remove it, use **Installed apps** in the Windows settings.

## Current Status

Milestone 1 and Milestone 2 are complete and merged into `main`. The features of Milestone 3 are built and under review.

Implemented in Milestone 1:

- JUCE desktop application
- Tracktion Engine integration
- Dark application window
- In-memory Tracktion Engine `Edit`
- Basic transport shell
- Windows/MSVC CMake build
- Verified application launch and clean shutdown

Implemented in Milestone 2:

- 16-step Channel Rack
- Four drum lanes
- Step enable/disable
- Per-step velocity
- Swing and micro-timing
- Step editor for the velocity and timing of each step, and swing
- JSON save/load of the whole beat: pattern, tempo, sample references and mixer settings
- WAV sample loading
- Tracktion Engine clip generation
- Play/Stop transport
- Looping playback
- Duplicate clip prevention
- Edits, samples and tempo changes heard at once, including during playback

Implemented from Milestone 3:

- Piano roll for an 808 or bass channel: draw, move, resize and delete notes, set velocities, and make a note glide to another pitch
- Up to 99 named patterns, arranged into a song of up to 256 bars in the playlist. Clips refer to their pattern, so later edits to the pattern are heard everywhere it is placed
- Play and export either the selected pattern or the whole song
- Loops of 1 to 8 bars, with the drum pattern repeating under the melody
- A piano channel with its own notes in the piano roll. It plays a sampled grand piano, a WAV of your own or a VST3 instrument
- A melody channel with a built-in bell, which can also play a WAV of your own or a VST3 instrument
- A built-in sine bass, or any WAV played at the pitch of each note, both with 808 glides
- Mixer with a fader, pan, mute, solo and stereo peak meter for each channel, and a master fader and meter
- VST3 effects on each channel and the master, and a VST3 instrument for the bass, piano and melody channels. Plugins are scanned in a separate process, and their settings are saved with the project
- 24-bit stereo WAV export at 44.1, 48 or 96 kHz, with optional stems for each channel

An export matches what is heard, including the master volume, which starts at -3 dB. The status bar says if a file clips. Stems leave out the master's effects. In an export, tails carry over from one repeat to the next, while looped playback cuts them at the end of the pattern.

Implemented from Milestone 4:

- Co-Producer panel: describe a beat, listen to it with your own samples and mixer, then replace your patterns with it or add it after your song. Everything it makes can be edited
- Analysis of a reference track: tempo, key, chords and the typical drum bar. Use them in the description of a beat, or add the drum bar as a pattern
- It is free and works offline. Two small AI models were trained for this project. One learned from real drummers and trap loops, and plays the drums of trap, boom bap, lo-fi and R&B beats. The other learned from traditional and classical pieces, and writes a melody that follows the key and the 808s. Genre rules write the rest: the bass, the arrangement, and the drums of the other genres. It does not write piano parts yet

The installed app includes the co-producer. If you build the app yourself, install Python 3.11 and run `ai_backend/setup.bat` once. The app starts and stops the service by itself. See [ai_backend/README.md](ai_backend/README.md).

### Known Limitations

- An app that you build yourself finds the co-producer through the repository folder, so it has to stay inside it. The installed app does not need the repository.
- The installed app cannot use Demucs, which is optional for reference tracks. For that, build the app yourself.
- The analysis assumes a steady tempo in 4/4. It often gets the key right, but can confuse keys that share most of their notes. Without Demucs, bass notes can appear as extra kicks.
- Generated drums are silent until each drum channel has a sample.

- There is no undo or multiple selection yet.
- A VST3 instrument only plays glides at the right pitch if its pitch bend range is set to 12 semitones.
- Playlist clips play their whole pattern. They cannot be trimmed.
- Saved beats refer to sample files on disk and do not contain them.
- Negative offsets before time zero are clamped.
- Sample tails are not yet choked.
- There is no built-in master limiter. A VST3 one can be used on the master.
- Drum channels cannot use a VST3 instrument yet, and plugin settings cannot be automated.
- The UI is functional but still requires a professional DAW visual redesign.

Current stable branch: `main`

Next planned branch:

```text
codex/ui-foundation
```

## Next Focus

The next development phase is a professional DAW UI foundation, including reusable colors, typography, spacing, panels, transport controls, meters, and layout conventions. M3 audio features will be built on top of that foundation.

In progress on `codex/ui-foundation`: a shared theme (`src/StudioLookAndFeel.h`), a transport header with a draggable BPM display, per-channel mute, solo, volume and pan, a playhead step highlight, and a resizable Channel Rack over a placeholder dock.

## Planned Features

- Mixer routing: sends and groups

## Architecture

### C++ Application

Located in `src/`.

Responsibilities:

- JUCE desktop UI
- Tracktion Engine integration
- Audio playback and scheduling
- MIDI editing and playback
- Sample playback
- Mixer routing: sends and groups
- VST3 hosting
- WAV and stem rendering
- Local communication with the Python backend

### Python AI Backend

Located in `ai_backend/`.

A local FastAPI service. It turns a text prompt into an editable beat, offline and for free. See [ai_backend/README.md](ai_backend/README.md).

It also analyzes reference tracks:

- BPM and the first downbeat
- Key and chords
- Drum groove with velocities and swing
- Optional Demucs stem separation

The AI backend generates structured musical data. It does not generate or distribute copyrighted audio.

### Tracktion Engine

Tracktion Engine is included as a Git submodule:

```text
modules/tracktion_engine
```

The submodule must never be modified directly.

## Credits

The grand piano is the Salamander Grand Piano by Alexander Holm, licensed under
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Credit it in songs that use it. See
[instruments/grand-piano/README.md](instruments/grand-piano/README.md).

The data that the AI models learned from is credited in [ai_backend/README.md](ai_backend/README.md).

## Real-Time Audio Rules

The real-time audio thread must remain deterministic and non-blocking.

Do not perform the following inside an audio callback:

- Heap allocation
- Container resizing
- Mutex locking
- File I/O
- Network requests
- AI inference
- Blocking operations

Use preallocated memory, atomics, lock-free FIFOs, and message-thread operations where appropriate.

## Build Requirements

- Windows
- Visual Studio with MSVC
- CMake
- Python 3.11
- Git
- JUCE through Tracktion Engine
- Tracktion Engine submodule initialized

## Build

From the repository root:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

To build the application target explicitly:

```powershell
cmake --build build --config Release --target AIDrivenDAW --parallel
```

The executable is generated under a configuration-specific artefacts directory, typically:

```text
build\AIDrivenDAW_artefacts\Release\AIDrivenDAW.exe
```

If CMake requires an explicit Visual Studio generator, use the generator installed on the machine:

```powershell
cmake -S . -B build -G "<installed Visual Studio generator>" -A x64
cmake --build build --config Release --target AIDrivenDAW --parallel
```

### Build the installer

This needs [Inno Setup 6](https://jrsoftware.org/isinfo.php) and an internet connection. Build the app first, then run:

```powershell
powershell -ExecutionPolicy Bypass -File installer\package.ps1
```

It writes `build\installer\AI-Driven-DAW-Setup.exe`.

GitHub also builds and tests the installer for every pull request, and keeps it for 30 days under **Artifacts** on the page of the "Windows build" run. To release a version, raise `VERSION` in `CMakeLists.txt`, then publish a release on GitHub. The installer is added to the release about half an hour later.

## Tests

The tests cover project files, playback and WAV export, and open no audio device:

```powershell
cmake --build build --config Release --target AIDrivenDAWTests --parallel
ctest --test-dir build -C Release --output-on-failure
```

## Milestone Roadmap

### M1 — Compiling Window & Engine Shell (Completed)

- JUCE application
- Tracktion Engine initialization
- Dark main window
- In-memory Edit
- Basic transport shell
- Verified Windows build

### M2 — FL-Style Drum Sequencer & Sample Playback (Completed)

- 16-step Channel Rack
- Drum lanes and MIDI note mapping
- Velocity and micro-timing
- Swing control
- JSON pattern import/export
- Sample playback
- Tempo and transport controls

### M3 — Piano Roll, Mixer, VST3 Hosting & WAV Export (Planned)

- Editable Piano Roll
- Playlist foundation
- Mixer channels and meters
- VST3 instrument/effect hosting
- Master and stem rendering
- 24-bit WAV export at 48 kHz or higher

### M4 — Python AI Co-Producer (Planned)

- FastAPI service
- Text-to-Beat generation
- Reference-track analysis
- Chord, key, BPM, and groove extraction
- Humanized MIDI generation
- C++ import and audition workflow

## Branching Strategy

`main` contains only verified milestone work.

Each milestone or development phase is developed on its own branch:

```text
main
codex/m2-drum-sequencer
codex/ui-foundation
codex/m3-piano-roll-mixer-vst3
codex/m4-ai-co-producer
```

Milestone branches are pushed to GitHub during development and merged into `main` only after:

- The project builds successfully
- Runtime behavior is verified
- The relevant milestone acceptance criteria are satisfied
- The Tracktion Engine submodule remains clean
- The branch has been reviewed

## Project Rules

- Never modify files inside `modules/tracktion_engine`.
- Keep C++ audio/UI responsibilities separate from Python AI responsibilities.
- Keep AI inference and audio analysis inside `ai_backend/`.
- Preserve deterministic audio timing.
- Use versioned JSON for C++/Python communication.
- Work in small, compilable milestones.
- Commit after every verified milestone slice.
- Do not merge incomplete milestone work into `main`.

## Musical Data and Copyright

The AI Co-Producer is designed to generate editable musical instructions:

- MIDI notes
- Drum patterns
- Velocities
- Micro-timing offsets
- Swing and groove values
- Pitch-bend events
- Synth and sample trigger data

The system is not designed to generate raw copyrighted audio. Final ownership and publishing rights depend on the project’s source material, plugins, samples, and applicable licenses.

## License

See [`LICENSE`](LICENSE) for the repository license and third-party licensing information.
