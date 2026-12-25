"""The trained piano model: a small transformer that writes chords for the bass of a beat, note by note.

It reads the pitch class of the bass on each of 32 beats, and then writes 8 bars. For each note it
picks how long after the last one it starts, its pitch, its length and how hard it is played. It
only needs numpy here. `training/train_piano.py` trains it.
"""

from collections.abc import Mapping, Sequence
from typing import Any, NamedTuple

import numpy as np

BEATS, STEPS = 32, 128  # 8 bars of 1/16 steps
LOWEST, PITCHES = 21, 88
NO_BASS = 12  # the bass is unknown on this beat
GAPS = 66  # 0-64 steps after the last note, and then the end
END = GAPS - 1
LENGTHS, LOUDNESSES = 64, 10
WIDTH, HEADS, LAYERS = 128, 4, 4
MAX_NOTES = 160

Weights = Mapping[str, Any]


class Note(NamedTuple):
    step: int
    length: int
    pitch: int
    velocity: int


def initial_weights(rng: np.random.Generator) -> dict[str, np.ndarray]:
    def matrix(rows: int, columns: int, scale: float = 1.0) -> np.ndarray:
        return (scale * rng.standard_normal((rows, columns)) / np.sqrt(rows)).astype(np.float32)

    def table(rows: int) -> np.ndarray:
        return (0.05 * rng.standard_normal((rows, WIDTH))).astype(np.float32)

    weights = {
        "bass": table(NO_BASS + 1),
        "beat": table(BEATS + 1),
        "step_in_beat": table(4),
        "pitch": table(PITCHES + 1),  # the last one starts the piece
        "pitch_class": table(13),
        "length": table(LENGTHS + 1),
        "loudness": table(LOUDNESSES),
        "gap": table(GAPS),
        "next_bass": table(NO_BASS + 1),
        "next_beat": table(BEATS + 1),
        "next_step": table(4),
        "until_change": table(BEATS + 1),
    }

    for layer in range(LAYERS):
        weights[f"attention_{layer}"] = matrix(WIDTH, 3 * WIDTH)
        weights[f"attention_out_{layer}"] = matrix(WIDTH, WIDTH, 0.3)
        weights[f"hidden_{layer}"] = matrix(WIDTH, 4 * WIDTH)
        weights[f"hidden_bias_{layer}"] = np.zeros(4 * WIDTH, np.float32)
        weights[f"hidden_out_{layer}"] = matrix(4 * WIDTH, WIDTH, 0.3)

    for name, size in (("gap", GAPS), ("pitch", PITCHES), ("length", LENGTHS), ("loudness", LOUDNESSES)):
        weights[f"{name}_hidden"] = matrix(WIDTH, WIDTH)
        weights[f"{name}_scores"] = matrix(WIDTH, size, 0.1)
        weights[f"{name}_bias"] = np.zeros(size, np.float32)

    return weights


def _normalize(x: Any, xp: Any) -> Any:
    return x / xp.sqrt((x * x).mean(axis=-1, keepdims=True) + 1e-5)


def encode(weights: Weights, bass: Any, notes: Any, xp: Any = np, keep: Any = None) -> Any:
    """What the model knows before each note. `bass` is [piece, 32], and `notes` is [piece, note, 4]
    with the step, pitch index, length and loudness. The first note only marks the start.
    `keep` randomly silences a part of the network in training.
    """
    count, length = notes.shape[:2]
    step, pitch, long, loud = (notes[:, :, i] for i in range(4))
    pitch_class = xp.where(pitch < PITCHES, pitch % 12, 12)
    x = xp.concatenate(
        [
            weights["bass"][bass] + weights["beat"][xp.arange(BEATS)][None],
            weights["beat"][step // 4]
            + weights["step_in_beat"][step % 4]
            + weights["pitch"][pitch]
            + weights["pitch_class"][pitch_class]
            + weights["length"][long]
            + weights["loudness"][loud],
        ],
        axis=1,
    )
    total = BEATS + length

    # The bass is known from the start, and a note only knows the ones before it.
    allowed = xp.tril(xp.ones((total, total), bool)) | (xp.arange(total) < BEATS)[None]
    mask = xp.where(allowed, 0.0, -1e9).astype(np.float32)
    size = WIDTH // HEADS

    for layer in range(LAYERS):
        joined = (_normalize(x, xp) @ weights[f"attention_{layer}"]).reshape(count, total, 3, HEADS, size)
        query, key, value = (joined[:, :, i].transpose(0, 2, 1, 3) for i in range(3))
        scores = query @ key.transpose(0, 1, 3, 2) / np.sqrt(size).astype(np.float32) + mask
        scores = xp.exp(scores - scores.max(axis=-1, keepdims=True))
        heard = (scores / scores.sum(axis=-1, keepdims=True)) @ value
        change = heard.transpose(0, 2, 1, 3).reshape(count, total, WIDTH) @ weights[f"attention_out_{layer}"]
        x = x + (change if keep is None else change * keep[2 * layer])
        hidden = _normalize(x, xp) @ weights[f"hidden_{layer}"] + weights[f"hidden_bias_{layer}"]
        change = xp.maximum(hidden, 0) @ weights[f"hidden_out_{layer}"]
        x = x + (change if keep is None else change * keep[2 * layer + 1])

    return _normalize(x[:, BEATS:], xp)


def scores(weights: Weights, name: str, known: Any, xp: Any = np) -> Any:
    hidden = xp.tanh(known @ weights[f"{name}_hidden"])
    return hidden @ weights[f"{name}_scores"] + weights[f"{name}_bias"]


def beats_until_change(bass: np.ndarray) -> np.ndarray:
    """For each beat, how long the bass keeps its pitch. Unknown beats count as no change."""
    result = np.zeros(len(bass), int)

    for beat, pitch in enumerate(bass):
        later = np.flatnonzero((bass[beat:] != pitch) & (bass[beat:] != NO_BASS))
        result[beat] = later[0] if pitch != NO_BASS and len(later) else len(bass) - beat

    return result


def add_gap(weights: Weights, known: Any, bass_there: Any, until_change: Any, step: Any, gap: Any) -> Any:
    """Adds where the note starts, the bass there, and for how many beats it stays."""
    place = weights["next_beat"][step // 4] + weights["next_step"][step % 4]
    return (
        known + weights["gap"][gap] + place + weights["next_bass"][bass_there] + weights["until_change"][until_change]
    )


def write(
    weights: Weights,
    rng: np.random.Generator,
    bass: Sequence[int],
    start: Sequence[Note] = (),
    temperature: float = 1.0,
) -> list[Note]:
    """Writes 8 bars that go on from the notes of `start`."""
    chords = np.array([bass])
    rows = [(0, PITCHES, 0, 0)]
    rows += [(n.step, n.pitch - LOWEST, n.length, _loudness(n.velocity)) for n in start]
    written = list(start)
    until_change = beats_until_change(np.array(bass))

    def pick(name: str, known: np.ndarray, allowed: np.ndarray) -> int:
        # Adding this noise to the scores and taking the best is the same as drawing from their probabilities.
        noisy = scores(weights, name, known) / temperature + rng.gumbel(size=len(allowed))
        return int(np.argmax(np.where(allowed, noisy, -np.inf)))

    while len(rows) < MAX_NOTES:
        step, last_pitch = rows[-1][0], rows[-1][1]
        known = encode(weights, chords, np.array([rows]))[0, -1]

        # Notes come in order: later, or higher at the same time.
        gaps = np.arange(GAPS) + step < STEPS
        gaps[END] = True
        gaps[0] = len(rows) == 1 or last_pitch < PITCHES - 1
        gap = pick("gap", known, gaps)

        if gap == END:
            break

        step += gap
        known = add_gap(weights, known, bass[step // 4], until_change[step // 4], step, gap)
        pitch = pick("pitch", known, np.arange(PITCHES) > (last_pitch if gap == 0 and len(rows) > 1 else -1))
        known = known + weights["pitch"][pitch] + weights["pitch_class"][pitch % 12]
        length = pick("length", known, np.arange(LENGTHS) < STEPS - step) + 1
        known = known + weights["length"][length]
        loudness = pick("loudness", known, np.ones(LOUDNESSES, bool))
        rows.append((step, pitch, length, loudness))
        written.append(Note(step, length, pitch + LOWEST, 35 + 9 * loudness))

    return written


def _loudness(velocity: int) -> int:
    return int(np.clip(round((velocity - 35) / 9), 0, LOUDNESSES - 1))
