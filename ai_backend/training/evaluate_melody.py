"""Measures the trained melody model on pieces that it never saw:
`python -m ai_backend.training.evaluate_melody MELODIES.npz MODEL.npz`.
"""

import argparse
from pathlib import Path

import jax
import numpy as np

from ai_backend import melody_model as model
from ai_backend.builtin_planner import plan_beat
from ai_backend.melodist import CHORD_NOTES, load_melodist
from ai_backend.training.train_melody import load, losses

MELODIES = 400
SCALES = ((0, 2, 3, 5, 7, 8, 10, 11), (0, 2, 4, 5, 7, 9, 11))  # minor has two sevenths


def statistics_loss(training: dict[str, np.ndarray], test: dict[str, np.ndarray]) -> float:
    """The surprise of a model that only knows what usually follows the last note, in each mode."""
    counts = np.full((2, 16, 3, model.TOKENS), 0.1)

    def places(data: dict[str, np.ndarray]) -> tuple[np.ndarray, ...]:
        before = np.pad(data["tokens"], ((0, 0), (1, 0)))[:, :-1]
        step = np.broadcast_to(np.arange(model.STEPS) % model.BAR_STEPS, before.shape)
        return data["mode"][:, None], step, np.minimum(before, model.FIRST_NOTE), data["tokens"]

    np.add.at(counts, places(training), 1)
    chances = counts / counts.sum(axis=-1, keepdims=True)
    return float(-np.log(chances[places(test)]).sum(axis=1).mean())


def describe(tokens: np.ndarray, bass: np.ndarray, mode: np.ndarray) -> dict[str, float]:
    starts = tokens >= model.FIRST_NOTE
    pitch = tokens - model.FIRST_NOTE + model.LOWEST
    in_key = [np.isin(p[s] % 12, SCALES[m]) for p, s, m in zip(pitch, starts, mode, strict=True)]
    downbeat = starts[:, :: model.BAR_STEPS] & (bass != model.NO_BASS)
    interval = (pitch[:, :: model.BAR_STEPS] - bass) % 12
    leaps = [np.abs(np.diff(p[s])) for p, s in zip(pitch, starts, strict=True)]
    half = model.STEPS // 2
    return {
        "notes in key": float(np.concatenate(in_key).mean()),
        "downbeats that fit the bass": float(np.isin(interval, CHORD_NOTES)[downbeat].mean()),
        "same rhythm in both halves": float((starts[:, :half] == starts[:, half:]).mean()),
        "semitones between notes": float(np.concatenate(leaps).mean()),
        "notes": float(starts.sum(axis=1).mean()),
    }


def report(name: str, values: dict[str, float]) -> None:
    print(f"{name}: " + ", ".join(f"{what} {value:.2f}" for what, value in values.items()))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("melodies", type=Path)
    parser.add_argument("model", type=Path)
    options = parser.parse_args()

    data = load(options.melodies)
    test, training = data["test"], data["train"]
    melodist = load_melodist(options.model)
    rng = np.random.default_rng(0)

    print(
        f"surprise: model {np.mean(jax.jit(losses)(melodist.weights, test)):.1f}, "
        f"statistics {statistics_loss(training, test):.1f}"
    )

    chosen = rng.choice(len(test["mode"]), MELODIES)
    bass, mode = test["bass"][chosen], test["mode"][chosen]
    written, _ = model.sample(melodist.weights, rng, bass, mode, test["notes"][chosen], temperature=1.0)
    report("real", describe(test["tokens"], test["bass"], test["mode"]))
    report("real, with the bass of another", describe(test["tokens"][chosen], rng.permutation(bass), mode))
    report("model", describe(written, bass, mode))

    known = {half.tobytes() for melody in training["tokens"] for half in np.split(melody, 2)}

    def copied(melodies: np.ndarray) -> float:
        return float(np.mean([melody[: model.STEPS // 2].astype(np.int32).tobytes() in known for melody in melodies]))

    print(f"two bars that are in the training data: model {copied(written):.3f}, real {copied(test['tokens']):.3f}")

    # What a beat gets, after the best of many was chosen.
    fits = []
    for seed in range(MELODIES // 4):
        for pattern in plan_beat("trap in C minor", seed, None, melodist).patterns[1:]:
            roots = {note.step: note.note for note in pattern.bass if note.step % model.BAR_STEPS == 0}
            fits += [(n.note - roots[n.step]) % 12 in CHORD_NOTES for n in pattern.melody if n.step in roots]
    print(f"in beats, downbeats that fit the 808: {np.mean(fits):.2f}")


if __name__ == "__main__":
    main()
