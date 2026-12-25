# AI co-producer service

A small local service that turns a text prompt into an editable beat: drum patterns with velocities, swing and small timing changes, a bass line with 808 glides, and an arrangement. It returns musical data, never audio.

It only listens on this computer, and only answers requests made by the app.

## Setup on Windows

Install Python 3.11, then double-click `setup.bat` in this folder. Run it again after an update.

The app starts the service when it is needed, and stops it when the app closes. To run it yourself instead:

```bat
ai_backend\.venv\Scripts\python -m ai_backend
```

## What it understands

It works offline and is free. It knows ten genres (trap, drill, boom bap, lo-fi, house, afrobeats, R&B, reggaeton, drum & bass and phonk), and understands tempo ("142 BPM"), key ("F# minor"), moods such as dark, sad or happy, and words such as minimal, busy, loop, "no hats" and "drums only". It ignores everything else.

A trained AI model plays the drums of boom bap, lo-fi and R&B. The bass, the arrangement and the other genres follow rules and some randomness.

## The drum model

`drum_model.npz` is a small neural network (about 200,000 numbers) that was trained for this project. It writes the hits, their loudness and their timing. It runs on this computer, without a graphics card.

- **Data:** the [Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove) by Google LLC, licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), which allows commercial use with this credit. The performances were cut into bars of 16 steps and reduced to four drums. Source: Jon Gillick, Adam Roberts, Jesse Engel, Douglas Eck and David Bamman, "Learning to Groove with Inverse Sequence Transformations", ICML 2019.
- **What it lacks:** the data has no trap, drill, house or phonk, and no bass. That is why rules still write those.
- **Results:** it was measured on 117 hip-hop bars that it had not seen, by how far the beats are from them, where 0 is the same (`training/evaluate.py`). The loudness of the hits is much closer to the drummers than with the rules (0.58 against 1.71), and so are the quiet snare hits (0.23 against 0.48). Timing (0.39 against 0.42) and where the drums are hit (0.17 against 0.18) are about even, and off-beat kicks are slightly worse (1.59 against 1.52). The test set is small, and its temperature setting was picked on these same bars. Nobody has rated the beats by ear.
- **Copying:** 11% of its bars have the same hits as some training bar, against 9% of the real unseen ones. Common grooves are shared by everybody.

To train it again, unpack the MIDI-only version of the dataset, and run this in the repository folder. It takes a few minutes:

```bat
ai_backend\.venv\Scripts\pip install -r ai_backend\requirements-training.txt
ai_backend\.venv\Scripts\python -m ai_backend.training.train groove ai_backend\drum_model.npz
ai_backend\.venv\Scripts\python -m ai_backend.training.evaluate groove ai_backend\drum_model.npz
```

No tool can promise that a short groove or bass line does not resemble an existing one, so listen before you release.

## Reference tracks

The service finds the tempo, key, chords and typical drum bar of a WAV, MP3, FLAC or OGG file with librosa, on this computer. It does not transcribe melodies or bass lines, because those belong to whoever wrote the track. For the same reason, Basic Pitch is not used.

Drums are found more reliably if the instruments are separated first. For that, install [Demucs](https://pypi.org/project/demucs/), which is a very large download. It is then used for every track, and needs minutes for each without a fast graphics card:

```bat
.venv\Scripts\pip install demucs
```

## Structure

A planner (`builtin_planner.py`) decides which hits and notes to play. `drummer.py` plays the drums with the model (`drum_model.py`), which `training/` trains. `render.py` checks the plan and humanizes it. `analysis.py` analyzes reference tracks. The API is described in [SPEC.md](../SPEC.md).

## Tests

```bat
ai_backend\.venv\Scripts\pip install -r ai_backend\requirements-dev.txt
cd ai_backend
.venv\Scripts\python -m pytest
```
