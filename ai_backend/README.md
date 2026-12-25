# AI co-producer service

A small local service that turns a text prompt into an editable beat: drum patterns with velocities, swing and small timing changes, a bass line with 808 glides, and an arrangement. It returns musical data, never audio.

It only listens on this computer, and only answers requests made by the app.

## Setup on Windows

Install Python 3.11, then double-click `setup.bat` in this folder. Run it again after an update.

The app starts the service when it is needed, and stops it when the app closes. To run it yourself instead:

```bat
ai_backend\.venv\Scripts\python -m ai_backend
```

## Engines

- **Built-in** works offline and is free. It knows ten genres (trap, drill, boom bap, lo-fi, house, afrobeats, R&B, reggaeton, drum & bass and phonk), and understands tempo ("142 BPM"), key ("F# minor"), moods such as dark, sad or happy, and words such as minimal, busy, loop, "no hats" and "drums only". It ignores everything else.
- **Claude** understands free text. It needs an account with Anthropic, and each beat costs a small amount. The prompt is sent to Anthropic, which keeps requests for up to 30 days. To sign in, use `ant auth login` or set `ANTHROPIC_API_KEY` ([ant CLI](https://platform.claude.com/docs/en/cli-sdks-libraries/cli/quickstart)). Never put the key in this repository.

`AI_DAW_CLAUDE_MODEL` selects another Claude model than `claude-opus-5-6`.

Claude is told to write original parts, and to use only the general style if a prompt names a song or an artist. No tool can promise that a short groove or bass line does not resemble an existing one, so listen before you release.

## Reference tracks

The service finds the tempo, key, chords and typical drum bar of a WAV, MP3, FLAC or OGG file with librosa, on this computer. It does not transcribe melodies or bass lines, because those belong to whoever wrote the track. For the same reason, Basic Pitch is not used.

Drums are found more reliably if the instruments are separated first. For that, install [Demucs](https://pypi.org/project/demucs/), which is a very large download. It is then used for every track, and needs minutes for each without a fast graphics card:

```bat
.venv\Scripts\pip install demucs
```

## Structure

A planner (`builtin_planner.py` or `claude_planner.py`) decides which hits and notes to play. `render.py` checks the plan and humanizes it. `analysis.py` analyzes reference tracks. The API is described in [SPEC.md](../SPEC.md).

## Tests

```bat
ai_backend\.venv\Scripts\pip install -r ai_backend\requirements-dev.txt
cd ai_backend
.venv\Scripts\python -m pytest
```

The tests never contact Anthropic.
