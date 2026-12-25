# AI Driven DAW — Product Specification

## 1. Vision

A commercial-grade, FL Studio-inspired DAW for beat production and song arrangement.

Core capabilities:

- Channel Rack / 16-step drum sequencer
- Piano Roll and editable MIDI
- Playlist arrangement
- Mixer and routing
- VST3 instrument/effect hosting
- 24-bit/48 kHz or higher WAV and stem export
- Local Python AI Beat Co-Producer
- AI-generated editable MIDI, patterns, grooves, and trigger events only
- No generated copyrighted audio

## 2. Architecture

### C++ Audio Application

Location: `src/`

Responsibilities:

- JUCE application and dark desktop UI
- Tracktion Engine edit, transport, playback, and rendering
- Real-time audio processing
- MIDI event scheduling and playback
- Sample playback
- Mixer, routing, metering, and VST3 hosting
- WAV and stem export
- Local JSON/HTTP communication with `ai_backend`

Real-time callback rules:

- No heap allocation or container resizing
- No mutexes or blocking locks
- No file I/O
- No network calls
- No AI inference
- Use preallocated data, atomics, lock-free FIFOs, and message-thread Edit operations

### Python AI Backend

Location: `ai_backend/`

Technology:

- Python 3.11
- FastAPI
- Pydantic models
- Local analysis and inference services

Responsibilities:

- Text-to-Beat orchestration
- Reference-track analysis
- BPM and beat-grid detection
- Key and chord extraction
- Groove and velocity analysis
- Optional Demucs stem separation
- Optional Basic Pitch or librosa MIDI extraction

The backend returns structured musical data, never rendered copyrighted audio.

### Engine Boundary

C++ owns:

- Playback
- Scheduling
- Editing
- Rendering
- Plugin hosting
- User interface

Python owns:

- AI inference
- Audio analysis
- Musical interpretation
- Pattern generation

Communication uses versioned JSON over localhost HTTP.

## 3. JSON MIDI and Pattern Schema

All musical positions use integer ticks. The default resolution is PPQ 960.

```json
{
  "schema": "ai-daw.pattern",
  "version": 1,
  "name": "basic_groove",
  "tempo_bpm": 140.0,
  "time_signature": {
    "numerator": 4,
    "denominator": 4
  },
  "ppq": 960,
  "length_ticks": 3840,
  "key": {
    "root": "C",
    "mode": "minor"
  },
  "tracks": [
    {
      "id": "drums",
      "name": "Drums",
      "channel": 10,
      "events": [
        {
          "type": "note",
          "start_tick": 0,
          "duration_ticks": 120,
          "note": 36,
          "velocity": 112,
          "micro_offset_ticks": 0
        }
      ]
    },
    {
      "id": "bass",
      "name": "Bass",
      "channel": 1,
      "events": [
        {
          "type": "note",
          "start_tick": 0,
          "duration_ticks": 720,
          "note": 36,
          "velocity": 96,
          "micro_offset_ticks": -8,
          "pitch_bend": [
            {
              "offset_ticks": 480,
              "value": 4096
            }
          ]
        }
      ]
    }
  ]
}
```

## 4. Step Pattern Schema

```json
{
  "schema": "ai-daw.step-pattern",
  "version": 1,
  "steps": 16,
  "step_length_ticks": 240,
  "swing_percent": 54.0,
  "lanes": [
    {
      "id": "kick",
      "midi_note": 36,
      "enabled": [
        true, false, false, false,
        true, false, false, false,
        true, false, false, false,
        true, false, false, false
      ],
      "velocities": [
        112, 0, 0, 0,
        108, 0, 0, 0,
        112, 0, 0, 0,
        108, 0, 0, 0
      ],
      "micro_offsets_ticks": [
        0, 0, 0, 0,
        0, 0, 0, 0,
        0, 0, 0, 0,
        0, 0, 0, 0
      ]
    }
  ]
}
```

### Project File

A saved song is one JSON document. It holds the patterns, the playlist that arranges them,
the tempo and each channel's sample and mixer settings. The numbers below are examples.

```json
{
  "schema": "ai-daw.project",
  "version": 2,
  "tempo_bpm": 143.0,
  "master_volume_db": -3.0,
  "master_effects": [],
  "channels": [
    {
      "id": "kick",
      "sample": {
        "path": "C:\\Beats\\samples\\kick.wav",
        "relative_path": "samples/kick.wav"
      },
      "volume_db": -7.5,
      "pan": -0.25,
      "muted": false,
      "soloed": false,
      "effects": [
        {
          "format": "VST3",
          "name": "Some Compressor",
          "manufacturer": "Some Company",
          "unique_id": "8df5a1fc",
          "file": "C:\\Program Files\\Common Files\\VST3\\Some Compressor.vst3",
          "bypassed": false,
          "state": "3.abc"
        }
      ]
    }
  ],
  "patterns": [
    {
      "name": "Verse",
      "drums": { "schema": "ai-daw.step-pattern", "version": 1 },
      "melody": {
        "bars": 4,
        "events": [
          { "type": "note", "start_tick": 0, "duration_ticks": 960, "note": 36, "velocity": 100 }
        ]
      },
      "piano": {
        "events": [
          { "type": "note", "start_tick": 0, "duration_ticks": 960, "note": 60, "velocity": 80 }
        ]
      },
      "lead": {
        "events": [
          { "type": "note", "start_tick": 480, "duration_ticks": 480, "note": 67, "velocity": 90 }
        ]
      }
    }
  ],
  "playlist": [
    { "pattern": 0, "track": 0, "start_bar": 0 }
  ]
}
```

- `effects` and `master_effects` have up to 8 plugins each, in the order that the sound passes
  through them. `state` is what the plugin saved, in JUCE's base 64 format. The `bass`, `piano`
  and `lead` channels can also have an `instrument`, which is a plugin or `null`.
- A plugin is matched by `format`, `name` and `unique_id` with the plugins that the user has
  scanned. `file` only decides between copies, and is never opened because a project names it.
  A plugin that is not found is kept in the project.
- `patterns` has 1-99 entries. Each has a name, `drums`, a `melody`, a `piano` and a `lead`.
- `drums` is a complete step-pattern document, shortened here.
- `playlist` may be empty. `pattern` is an index into `patterns`, `track` is 0-7 and
  `start_bar` is 0-255, in bars of 3840 ticks. Tracks only affect the layout.
- `sample` is `null` for a channel without one. Samples are referenced, not copied.
- `relative_path` is relative to the project file and is tried first, so a folder holding
  the project and its samples can be moved. It is left out across different drives.
- `tempo_bpm` is 20-300, `volume_db` is -60 to 6 and `pan` is -1 to 1.
- `master_volume_db` is -60 to 6. It is -3 if left out.
- `channels` holds the four drum lanes, `bass`, which plays `melody`, `piano` and `lead`. Without a
  sample, `bass` uses a built-in sine synth. Its sample sounds at its own pitch on note 36.
  Without a sample, `piano` uses the grand piano in `instruments/`. Its sample sounds at its own pitch on note 60.
  Without a sample, `lead` uses a built-in bell. Its sample sounds at its own pitch on note 60 as well.
- `melody` holds the notes of the bass. It got its name when that was the only channel with notes. `bars` is 1-8: how many times the drums play before the
  pattern loops. Events have the same fields as in the MIDI schema above. It may be left out.
  `pitch_bend` may hold one glide: a single entry jumps to a new pitch, and two entries, of which
  the first has the value 0, slide to it. A value of 8192 is 12 semitones up, and glides are
  kept in whole semitones.
- `piano` and `lead` hold the notes of the piano channel and of the one that the app calls Melody,
  as `events` like those of `melody`, over the same bars. They and their channels may be left out,
  as in files from before they existed.
- A plain step-pattern file can also be opened. It replaces only the drums of the
  selected pattern.
- Version 1 files had a single `pattern` and `melody` at the top level. They can still be opened.

### Backend API

The backend listens on `127.0.0.1` only, on port 47830. Every request needs an `X-AI-DAW` header,
which web pages cannot send, so that a page in a browser cannot use the service.

- `GET /v1/health` returns an `ai-daw.health` document with the engines and whether each can be used.
- `POST /v1/beats` takes an `ai-daw.beat-request` and returns an `ai-daw.beat`.
- `POST /v1/analyses` takes an `ai-daw.analysis-request` and returns an `ai-daw.analysis`.
- Every problem is returned as an `ai-daw.error` with a `code` and a `message` for the user.

```json
{
  "schema": "ai-daw.beat-request",
  "version": 1,
  "prompt": "dark drill in F# minor, 142 BPM",
  "engine": "builtin",
  "seed": 7
}
```

- `prompt` has 1-2000 characters.
- `engine` is `builtin` for genre rules, or `model` for the trained models, which play the drums
  and write a melody. Both work offline. In the answer, `engine` says who played the drums: it is
  `builtin` if the drum model has not learned the genre. Only `model` writes a melody, in `lead`.
- `seed` may be left out. An engine gives the same beat for the same prompt and seed.

```json
{
  "schema": "ai-daw.beat",
  "version": 1,
  "name": "Grey Estate",
  "engine": "builtin",
  "seed": 7,
  "tempo_bpm": 142.0,
  "key": { "root": "F#", "mode": "minor" },
  "patterns": [],
  "playlist": []
}
```

- `patterns` and `playlist` are the same as in a project file.
- `mode` is `major`, `minor`, `dorian` or `phrygian`.
- A note may have a `pitch_bend` list. Each entry has an `offset_ticks` from the start of the note
  and a `value` from -8192 to 8192, where 8192 is 12 semitones up. The pitch moves in a straight
  line from one entry to the next.

An `ai-daw.analysis-request` has the `path` of an audio file on this computer, which is 8 seconds to
15 minutes long. The answer describes the track, without its audio or melody:

```json
{
  "schema": "ai-daw.analysis",
  "version": 1,
  "duration_seconds": 184.2,
  "tempo_bpm": 142.0,
  "tempo_steadiness": 0.97,
  "first_downbeat_seconds": 0.412,
  "keys": [{ "key": { "root": "F#", "mode": "minor" }, "confidence": 0.71 }],
  "chords": [{ "name": "F#m", "start_beat": 0, "beats": 4 }],
  "groove": {},
  "separated": false
}
```

- `keys` has the three likeliest keys, the best first.
- `chords` are major or minor. `start_beat` counts from the first downbeat.
- `groove` is an `ai-daw.step-pattern` with the steps that are played in at least half of the bars.
- `separated` tells whether Demucs separated the instruments first. It is optional.

The app starts the service when a request finds none running, and talks to it on a background thread. It uses the
Python in `ai_backend/python` of the installed app, or the one in `ai_backend/.venv` that `setup.bat` makes. It checks a beat with the same rules as a project file before using it.

## 5. Milestone Roadmap

### M1 — Compiling Window & Engine Shell

Deliverables:

- Root CMake project
- JUCE application target
- Tracktion Engine integration
- Main window with dark theme
- Basic Tracktion Engine initialization
- Minimal Edit and transport shell
- Clean Windows build using MSVC
- No submodule modifications

Exit criteria:

- Application compiles with zero errors
- Window launches successfully
- Engine shell initializes safely
- No unintended repository changes exist

### M2 — FL-Style 16-Step Drum Sequencer & Sample Playback

Deliverables:

- 16-step Channel Rack
- Drum lanes and MIDI note mapping
- Per-step enable, velocity, and micro-timing
- Swing control
- JSON pattern import/export
- Sample playback through Tracktion Engine
- Basic transport and tempo controls

Exit criteria:

- User can program and play a drum pattern
- Pattern timing follows the transport accurately
- Patterns can be saved and reloaded
- No real-time thread violations occur

### M3 — Piano Roll, Mixer, VST3 Hosting & 24-bit WAV Export

Deliverables:

- Editable piano roll
- MIDI note drawing, deletion, velocity, and timing editing
- Playlist arrangement foundation
- Mixer channels, gain, pan, mute, solo, and meters
- VST3 instrument/effect hosting
- Master and stem rendering
- 24-bit WAV export at 48 kHz or higher

Exit criteria:

- MIDI remains editable after arrangement
- VST3 plugins load safely
- Master and stems render as valid 24-bit WAV files
- Export timing and tempo match the project

### M4 — Python AI Co-Producer

Deliverables:

- FastAPI service in `ai_backend`
- Versioned JSON API
- Text-to-Beat generation
- Reference-track BPM, key, chord, and groove extraction
- Optional Demucs stem separation
- Optional Basic Pitch/librosa analysis
- C++ import and preview workflow
- Humanized MIDI generation with velocities, swing, micro-timing, and pitch glides

Exit criteria:

- Text prompts produce editable pattern/MIDI JSON
- Reference analysis produces structured musical metadata
- C++ imports and auditions generated material
- AI never runs inside the real-time audio callback
- Generated project data remains editable

## 6. Engineering Rules

- Never modify anything inside `modules/tracktion_engine`.
- Keep C++ and Python responsibilities strictly separated.
- Every milestone must compile and be tested before the next begins.
- Use small, reviewable changes and commit after each working milestone.
- Prefer deterministic timing and explicit sample-rate/PPQ conversions.
- Validate all external input as versioned JSON.
