# AI co-producer service

A small local service that turns a text prompt into an editable beat: drum patterns with velocities, swing and small timing changes, a bass line with 808 glides, a melody, and an arrangement. It returns musical data, never audio.

It only listens on this computer, and only answers requests made by the app.

## Setup on Windows

The installed app already includes this service, and needs no setup. If you build the app yourself, install Python 3.11, then double-click `setup.bat` in this folder. Run it again after an update.

The app starts the service when it is needed, and stops it when the app closes. To run it yourself instead:

```bat
ai_backend\.venv\Scripts\python -m ai_backend
```

## What it understands

It works offline and is free. It knows ten genres (trap, drill, boom bap, lo-fi, house, afrobeats, R&B, reggaeton, drum & bass and phonk), and understands tempo ("142 BPM"), key ("F# minor"), moods such as dark, sad or happy, and words such as minimal, busy, loop, "no hats", "no melody" and "drums only". It ignores everything else.

A trained AI model plays the drums of trap, boom bap, lo-fi and R&B, and another one writes the melody for every genre. The bass, the arrangement and the other genres follow rules and some randomness.

## The drum model

`drum_model.npz` is a small neural network (about 200,000 numbers) that was trained for this project. It writes the hits, their loudness and their timing. It runs on this computer, without a graphics card.

- **Human playing:** the [Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove) by Google LLC, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The performances were cut into bars of 16 steps and reduced to four drums. Source: Jon Gillick, Adam Roberts, Jesse Engel, Douglas Eck and David Bamman, "Learning to Groove with Inverse Sequence Transformations", ICML 2019.
- **Trap:** the [HH-TRP Dataset](https://doi.org/10.5281/zenodo.15734094) by WaivOps (Patchbanks), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). It is audio, so `training/transcribe.py` first finds the notes in it. Of 2,500 loops, the 1,230 that only have kick, snare, clap, rimshot and hats were used.
- **License:** CC BY 4.0 allows commercial use with this credit. Keep it with the model.
- **What it lacks:** the data has no 808 or bass lines, and almost no drill patterns. Rules still write those, and the drums of house, afrobeats, reggaeton, drum & bass and phonk.

It was measured on bars that it had not seen, by how far its beats are from them. 0 is the same, and lower is closer (`training/evaluate.py`):

| | Trap, model | Trap, rules | Boom bap, model | Boom bap, rules |
|---|---|---|---|---|
| Hits in a bar | 0.66 | 1.56 | 1.18 | 1.21 |
| Loudness spread | 0.47 | 0.48 | 0.53 | 1.71 |
| Off-beat kicks | 0.31 | 1.78 | 1.55 | 1.52 |
| Where drums are hit | 0.06 | 0.14 | 0.16 | 0.18 |
| Timing spread | - | - | 0.18 | 0.42 |

This says how typical the beats are, not how good. Nobody has rated them by ear. The boom bap test has only 117 bars. The trap test uses notes that were found in audio, with a few percent of errors, and the loudness there is a rough estimate. The trap loops have no human timing, so the service adds its own.

Of the trap bars, 22% have the same hits as some training bar, as do 22% of the real unseen ones, because simple trap patterns are shared by everybody. For boom bap it is 8% against 9%.

To train it again, unpack the MIDI-only version of the Groove dataset into `groove`, and the audio and labels of HH-TRP into `loops` and `labels`. Run this in the repository folder:

```bat
ai_backend\.venv\Scripts\pip install -r ai_backend\requirements-training.txt
ai_backend\.venv\Scripts\python -m ai_backend.training.transcribe loops labels trap.npz
ai_backend\.venv\Scripts\python -m ai_backend.training.train groove trap.npz ai_backend\drum_model.npz
ai_backend\.venv\Scripts\python -m ai_backend.training.evaluate groove trap.npz ai_backend\drum_model.npz
```

## The melody model

`melody_model.npz` is a second small network (about 300,000 numbers). It writes four bars at a time, hears the bass note of each bar, and remembers what it played one and two bars ago. `melodist.py` lets it write 64 melodies for the verse and 64 for the hook. It only allows notes of the key, gives bars 3 and 4 the rhythm of bars 1 and 2 with a new ending, and keeps the one that fits the 808s best. The intro plays the start of the verse melody.

- **Data:** [PDMX](https://doi.org/10.5281/zenodo.15571083) by Phillip Long, Zachary Novack, Taylor Berg-Kirkpatrick and Julian McAuley, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). It is a collection of scores that users of MuseScore marked as public domain.
- **What was used:** 5,886 of its 254,000 pieces. Some scores in PDMX are wrongly marked, and are really from games or films. So `training/melody_data.py` only takes traditional tunes and composers who died long ago, and no arrangements. It relies on the names that the users gave, so a few mistakes may remain.
- **What it lacks:** the pieces are folk and classical music, and not hip-hop. The rhythm that a beat needs comes from the rules around the model.

On pieces that it had not seen (`training/evaluate_melody.py`):

| | Real pieces | Model |
|---|---|---|
| Notes in the key | 93% | 92% |
| First note of a bar fits the bass (43% by chance) | 64% | 53% |
| Same rhythm in both halves | 80% | 79% |
| Semitones between two notes | 2.5 | 2.8 |
| Two bars that are also in the training data | 6.5% | 1.8% |

In finished beats, every note is in the key, and 92% of the first notes of a bar fit the 808. This says how well the notes fit, not how good the tune is.

To train it again, download `PDMX.csv` and `mid.tar.gz` of PDMX, and unpack the second into `pdmx`:

```bat
ai_backend\.venv\Scripts\python -m ai_backend.training.melody_data PDMX.csv pdmx melodies.npz
ai_backend\.venv\Scripts\python -m ai_backend.training.train_melody melodies.npz ai_backend\melody_model.npz --epochs 10
ai_backend\.venv\Scripts\python -m ai_backend.training.evaluate_melody melodies.npz ai_backend\melody_model.npz
```

No tool can promise that a short groove, bass line or melody does not resemble an existing one, so listen before you release.

## Reference tracks

The service finds the tempo, key, chords and typical drum bar of a WAV, MP3, FLAC or OGG file with librosa, on this computer. It does not transcribe melodies or bass lines, because those belong to whoever wrote the track. For the same reason, Basic Pitch is not used.

Drums are found more reliably if the instruments are separated first. This is only possible in an app that you build yourself. For that, install [Demucs](https://pypi.org/project/demucs/), which is a very large download. It is then used for every track, and needs minutes for each without a fast graphics card:

```bat
.venv\Scripts\pip install demucs
```

## Structure

A planner (`builtin_planner.py`) decides which hits and notes to play. `drummer.py` plays the drums with the model (`drum_model.py`), and `melodist.py` writes the melody with the other one (`melody_model.py`). `training/` trains both. `render.py` checks the plan and humanizes it. `analysis.py` analyzes reference tracks. The API is described in [SPEC.md](../SPEC.md).

## Tests

```bat
ai_backend\.venv\Scripts\pip install -r ai_backend\requirements-dev.txt
cd ai_backend
.venv\Scripts\python -m pytest
```
