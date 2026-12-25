"""Measures a trained drum model on performances that it never saw:
`python -m ai_backend.training.evaluate DATASET_FOLDER MODEL.npz`.
"""

import argparse
from pathlib import Path

import numpy as np

from ai_backend import drum_model as model
from ai_backend.builtin_planner import plan_beat
from ai_backend.drummer import TEMPERATURE, Drummer, load_drummer
from ai_backend.models import STEP_TICKS
from ai_backend.render import render_beat
from ai_backend.training.data import STYLES, Bars, load_groove_dataset
from ai_backend.training.train import as_inputs, losses

BARS = 400


def baseline_loss(training: Bars, test: Bars) -> float:
    """The surprise of a model that only knows how often each drum is hit on each step, in each style."""
    total = 0.0
    for style in range(len(STYLES)):
        real = test.hits[test.styles == style]
        if len(real) == 0:
            continue
        seen = training.hits[training.styles == style]
        chance = (seen.sum(axis=0) + 0.5) / (len(seen) + 1)
        total -= float((real * np.log(chance) + (1 - real) * np.log(1 - chance)).sum())
    return total / len(test)


def bars_from_beats(prompt: str, drummer: Drummer | None) -> Bars:
    """What the service writes: the verse and hook patterns of many beats."""
    bars = []
    for seed in range(BARS // 4):
        beat = render_beat(plan_beat(prompt, seed, drummer), "builtin", seed)
        for pattern in beat.patterns[1:]:
            lanes = pattern.drums.lanes
            hits = np.array([lane.enabled for lane in lanes], np.float32).T
            velocities = np.array([lane.velocities for lane in lanes], np.float32).T / 127
            swing = (pattern.drums.swing_percent - 50) / 50 * (np.arange(model.STEPS) % 2)
            offsets = np.array([lane.micro_offsets_ticks for lane in lanes], np.float32).T / STEP_TICKS
            bars.append((hits, velocities * hits, (offsets + swing[:, None]) * hits))
    count = len(bars)
    hits, velocities, offsets = (np.stack(part) for part in zip(*bars, strict=True))
    return Bars(hits, velocities, offsets, np.zeros(count, int), np.full(count, 90.0))


def describe(bars: Bars) -> dict[str, np.ndarray]:
    hits, count = bars.hits, np.maximum(bars.hits.sum(axis=(1, 2)), 1)
    snare = bars.velocities[:, :, 1]
    return {
        "hits in a bar": count,
        "loudness spread": np.array([v[h > 0].std() for v, h in zip(bars.velocities, hits, strict=True)]),
        "ghost snares": ((snare > 0) & (snare < 0.4)).sum(axis=1),
        "off-beat kicks": hits[:, np.arange(16) % 4 != 0, 0].sum(axis=1),
        "timing spread": np.array([o[h > 0].std() for o, h in zip(bars.offsets, hits, strict=True)]),
    }


def distance(bars: Bars, real: Bars) -> dict[str, float]:
    """How far the spread of each quality is from that of real drummers, in standard deviations."""
    found, wanted = describe(bars), describe(real)
    points = np.linspace(0, 1, 101)
    result = {
        name: float(
            np.abs(np.quantile(found[name], points) - np.quantile(wanted[name], points)).mean() / wanted[name].std()
        )
        for name in wanted
    }
    result["where drums are hit"] = float(np.abs(bars.hits.mean(axis=0) - real.hits.mean(axis=0)).mean())
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("model", type=Path)
    options = parser.parse_args()
    data = load_groove_dataset(options.dataset)
    training, test = data["train"], data["test"]
    drummer = load_drummer(options.model)
    weights = drummer.weights

    hits, _ = losses(weights, as_inputs(test))
    print(
        f"surprise at unseen bars, lower is better: model {float(hits.mean()):.1f}, "
        f"statistics {baseline_loss(training, test):.1f}"
    )

    rng = np.random.default_rng(0)
    # The tempo and the number of hits to ask for come from training bars, so that nothing about the
    # test bars reaches the model.
    hiphop = STYLES.index("hiphop")
    asked = training.where(rng.choice(np.flatnonzero(training.styles == hiphop), BARS))
    inputs = as_inputs(asked)
    sampled = model.sample(weights, rng, inputs["style"], inputs["tempo"], inputs["density"], TEMPERATURE)
    played, velocities, offsets = np.split(sampled, 3, axis=2)
    written = Bars(played, velocities, offsets, asked.styles, asked.tempos)
    in_app = bars_from_beats("boom bap", drummer)
    real = test.where(test.styles == hiphop)
    known = {bar.tobytes() for bar in training.hits}
    for name, bars in (("model", written), ("model in the app", in_app), ("real drummers", real)):
        copies = np.mean([bar.tobytes() in known for bar in bars.hits])
        print(f"bars from the {name} with the same hits as a training bar: {copies:.0%}")

    print(f"\ndistance from {len(real)} real hip-hop bars, lower is better")
    results = {
        "model": distance(written, real),
        "model in the app": distance(in_app, real),
        "rules": distance(bars_from_beats("boom bap", None), real),
        "real training bars": distance(training.where(training.styles == hiphop), real),
    }
    for name in results["model"]:
        print(f"{name:20}", *(f"{label} {values[name]:.2f}  " for label, values in results.items()))


if __name__ == "__main__":
    main()
