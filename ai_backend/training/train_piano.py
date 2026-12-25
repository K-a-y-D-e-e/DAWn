"""Trains the piano model on the notes that were found in the WaivOps Lo-Fi Chords loops.

python -m ai_backend.training.train_piano LOOPS.npz OUTPUT.npz
"""

import argparse
from typing import Any

import jax
import jax.numpy as jnp
import numpy as np
import optax

from .. import piano_model as model

MAX_NOTES = 64
DROPOUT = 0.15


def load(path: str) -> list[np.ndarray]:
    """One array for each loop: [note, 4], with the step, length, pitch and velocity."""
    with np.load(path) as file:
        notes, sizes = file["notes"], file["sizes"]

    return np.split(notes, np.cumsum(sizes)[:-1])


def bass_of(notes: np.ndarray) -> np.ndarray:
    """The pitch class of the lowest note that sounds on each beat."""
    bass = np.full(model.BEATS, model.NO_BASS)

    for beat in range(model.BEATS):
        sounding = notes[(notes[:, 0] < 4 * beat + 4) & (notes[:, 0] + notes[:, 1] > 4 * beat)]
        starting = sounding[sounding[:, 0] >= 4 * beat]
        there = starting if len(starting) > 1 else sounding

        if len(there):
            bass[beat] = there[:, 2].min() % 12

    return bass


def prepare(loops: list[np.ndarray], rng: np.random.Generator | None) -> tuple[np.ndarray, ...]:
    """A batch: the bass, the notes the model sees, and what it should write after each of them."""
    basses, changes, seen, wanted = [], [], [], []

    for notes in loops:
        notes = notes[np.lexsort((notes[:, 2], notes[:, 0]))]

        if rng is not None:  # any key, and sometimes another place to start
            notes = notes + np.array([0, 0, rng.integers(-6, 6), 0])

            if rng.random() < 0.35:  # twice as fast, for beats whose chords change more often
                half = np.stack([notes[:, 0] // 2, np.maximum(notes[:, 1] // 2, 1), notes[:, 2], notes[:, 3]], axis=1)
                notes = np.concatenate([half, half + [model.STEPS // 2, 0, 0, 0]])

            shift = 16 * rng.integers(0, 8) if rng.random() < 0.3 else 0
            notes = np.concatenate(
                [
                    notes[notes[:, 0] >= shift] - [shift, 0, 0, 0],
                    notes[notes[:, 0] < shift] + [model.STEPS - shift, 0, 0, 0],
                ]
            )
            notes[:, 1] = np.minimum(notes[:, 1], model.STEPS - notes[:, 0])

        notes = notes[: MAX_NOTES - 1]
        bass = bass_of(notes)

        if rng is not None:
            bass[rng.random(model.BEATS) < rng.choice([0, 0, 0.1, 0.5])] = model.NO_BASS

        steps, lengths = notes[:, 0], notes[:, 1].clip(1, model.LENGTHS)
        pitches = (notes[:, 2] - model.LOWEST).clip(0, model.PITCHES - 1)
        loudness = np.round((notes[:, 3] - 35) / 9).clip(0, model.LOUDNESSES - 1)
        rows = np.zeros((MAX_NOTES, 4), int)
        rows[0, 1] = model.PITCHES
        rows[1 : len(notes) + 1] = np.stack([steps, pitches, lengths, loudness], axis=1)
        targets = np.zeros((MAX_NOTES, 6), int)  # gap, step, pitch, length, loudness, and 1 for a note or 2 for the end
        targets[: len(notes)] = np.stack(
            [np.diff(steps, prepend=0).clip(0, 64), steps, pitches, lengths, loudness, np.ones(len(notes))], axis=1
        )
        targets[len(notes)] = [model.END, 0, 0, 1, 0, 2]
        basses.append(bass)
        changes.append(model.beats_until_change(bass))
        seen.append(rows)
        wanted.append(targets)

    return np.array(basses), np.array(changes), np.array(seen), np.array(wanted)


def losses(weights, bass, changes, seen, wanted, keep=None):
    gap, step, pitch, length, loudness, kind = (wanted[:, :, i] for i in range(6))
    known = model.encode(weights, bass, seen, jnp, keep)

    def surprise(name, known, answer, smoothing=0.0):
        chances = jax.nn.log_softmax(model.scores(weights, name, known, jnp))
        exact = -jnp.take_along_axis(chances, answer[..., None], axis=-1)[..., 0]
        return (1 - smoothing) * exact - smoothing * chances.mean(axis=-1)

    is_note = kind == 1
    result = [(surprise("gap", known, gap) * (kind > 0)).sum()]
    there = jnp.take_along_axis(bass, step // 4, axis=1)
    until_change = jnp.take_along_axis(changes, step // 4, axis=1)
    known = model.add_gap(weights, known, there, until_change, step, gap)
    result.append((surprise("pitch", known, pitch) * is_note).sum())
    known = known + weights["pitch"][pitch] + weights["pitch_class"][pitch % 12]
    result.append((surprise("length", known, length - 1) * is_note).sum())
    known = known + weights["length"][length]
    result.append((surprise("loudness", known, loudness) * is_note).sum())
    return jnp.stack(result) / is_note.sum()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("loops")
    parser.add_argument("output")
    parser.add_argument("--start", help="weights to go on from")
    parser.add_argument("--steps", type=int, default=5000)
    arguments = parser.parse_args()
    rng = np.random.default_rng(0)
    loops = load(arguments.loops)
    held_out, training = loops[::10], [loop for i, loop in enumerate(loops) if i % 10]
    test = prepare(held_out, None)
    weights = {name: jnp.array(value) for name, value in model.initial_weights(rng).items()}

    if arguments.start:
        with np.load(arguments.start) as file:
            weights |= {name: jnp.array(file[name], jnp.float32) for name in file.files}

    schedule = optax.warmup_cosine_decay_schedule(0, 1.5e-3, 200, arguments.steps, 2e-5)
    optimizer = optax.chain(optax.clip_by_global_norm(1.0), optax.adamw(schedule, weight_decay=0.03))
    state = optimizer.init(weights)

    @jax.jit
    def improve(weights, state, key, bass, changes, seen, wanted):
        shape = (2 * model.LAYERS, len(bass), 1, model.WIDTH)
        keep = jax.random.bernoulli(key, 1 - DROPOUT, shape) / (1 - DROPOUT)
        loss, slopes = jax.value_and_grad(lambda w: losses(w, bass, changes, seen, wanted, keep).sum())(weights)
        step, state = optimizer.update(slopes, state, weights)
        return optax.apply_updates(weights, step), state, loss

    measure = jax.jit(losses)
    best, best_weights = np.inf, weights

    for step in range(arguments.steps):
        batch = prepare([training[i] for i in rng.integers(0, len(training), 32)], rng)
        weights, state, loss = improve(weights, state, jax.random.PRNGKey(step), *batch)

        if (step + 1) % 250 == 0:
            parts = np.array(measure(weights, *test))
            print(step + 1, f"training {float(loss):.3f}, held out {parts.sum():.3f}", parts.round(3), flush=True)

            if parts.sum() < best:
                best, best_weights = parts.sum(), weights
                halved: dict[str, Any] = {n: np.asarray(w, np.float16) for n, w in best_weights.items()}
                np.savez_compressed(arguments.output, **halved)


if __name__ == "__main__":
    main()
