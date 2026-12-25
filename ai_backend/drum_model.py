"""The trained drum model: a small recurrent network that writes one bar, step by step.

For each step it picks one of the 16 combinations of the 4 drums, and then how hard and how early
or late each of them is hit. It only needs numpy here. `training/train.py` trains it.
"""

from collections.abc import Mapping
from typing import Any

import numpy as np

STEPS, LANES = 16, 4
COMBINATIONS = np.array([[(index >> lane) & 1 for lane in range(LANES)] for index in range(2**LANES)], np.float32)
MAX_DENSITY = 32  # hits in a bar

Weights = Mapping[str, Any]


def initial_weights(rng: np.random.Generator, styles: int, size: int = 128) -> dict[str, np.ndarray]:
    inputs = 3 * LANES + STEPS + size // 4 + 2

    def matrix(rows: int, columns: int) -> np.ndarray:
        return (rng.standard_normal((rows, columns)) / np.sqrt(rows)).astype(np.float32)

    return {
        "style": 0.1 * matrix(styles, size // 4),
        "update": matrix(inputs + size, size),
        "update_bias": np.zeros(size, np.float32),
        "reset": matrix(inputs + size, size),
        "reset_bias": np.zeros(size, np.float32),
        "candidate": matrix(inputs + size, size),
        "candidate_bias": np.zeros(size, np.float32),
        "hits": 0.1 * matrix(size, 2**LANES),
        "hits_bias": np.zeros(2**LANES, np.float32),
        "feel_hidden": matrix(size + LANES, size // 2),
        "feel_hidden_bias": np.zeros(size // 2, np.float32),
        # For each drum: mean and log deviation of the velocity, and of the offset.
        "feel": 0.1 * matrix(size // 2, 4 * LANES),
        "feel_bias": np.tile(np.array([0.5, 0.0, -1.5, -1.5], np.float32).repeat(LANES), 1),
    }


def step_inputs(weights: Weights, previous: Any, step: int, style: Any, tempo: Any, density: Any, xp: Any = np) -> Any:
    """`previous` has the hits, velocities and offsets of the step before. One row for each bar."""
    place = xp.broadcast_to(xp.eye(STEPS, dtype=np.float32)[step], (len(style), STEPS))
    numbers = xp.stack([tempo / 120 - 1, density / 16 - 1], axis=1)
    return xp.concatenate([previous, place, weights["style"][style], numbers], axis=1)


def advance(weights: Weights, state: Any, inputs: Any, xp: Any = np) -> Any:
    """One step of a gated recurrent unit."""
    joined = xp.concatenate([inputs, state], axis=1)
    update = 1 / (1 + xp.exp(-(joined @ weights["update"] + weights["update_bias"])))
    reset = 1 / (1 + xp.exp(-(joined @ weights["reset"] + weights["reset_bias"])))
    candidate = xp.concatenate([inputs, reset * state], axis=1) @ weights["candidate"] + weights["candidate_bias"]
    return (1 - update) * state + update * xp.tanh(candidate)


def hit_scores(weights: Weights, state: Any) -> Any:
    return state @ weights["hits"] + weights["hits_bias"]


def feel(weights: Weights, state: Any, hits: Any, xp: Any = np) -> tuple[Any, Any, Any, Any]:
    """Mean velocity, mean offset, and their log deviations, for each drum."""
    hidden = xp.tanh(xp.concatenate([state, hits], axis=1) @ weights["feel_hidden"] + weights["feel_hidden_bias"])
    numbers = hidden @ weights["feel"] + weights["feel_bias"]
    velocity, offset, velocity_spread, offset_spread = (numbers[:, i * LANES : (i + 1) * LANES] for i in range(4))
    return velocity, offset, xp.clip(velocity_spread, -4, 0), xp.clip(offset_spread, -5, 0)


def sample(
    weights: Weights,
    rng: np.random.Generator,
    style: np.ndarray,
    tempo: np.ndarray,
    density: np.ndarray,
    temperature: float = 1.0,
    start: np.ndarray | None = None,
) -> np.ndarray:
    """Writes one bar for each style: [bar, step, 12], with the hits, velocities (0-1) and offsets
    (in steps) of the 4 drums. All bars begin with the steps of `start`.
    """
    count = len(style)
    state = np.zeros((count, weights["update_bias"].shape[0]), np.float32)
    previous = np.zeros((count, 3 * LANES), np.float32)
    bars = np.zeros((count, STEPS, 3 * LANES), np.float32)

    for step in range(STEPS):
        state = advance(weights, state, step_inputs(weights, previous, step, style, tempo, density))

        if start is not None and step < len(start):
            previous = np.tile(start[step], (count, 1))
            bars[:, step] = previous
            continue

        # Adding this noise to the scores and taking the best is the same as drawing from their probabilities.
        scores = hit_scores(weights, state) / temperature + rng.gumbel(size=(count, 2**LANES))
        hits = COMBINATIONS[np.argmax(scores, axis=1)]
        velocity, offset, velocity_spread, offset_spread = feel(weights, state, hits)
        velocity = velocity + temperature * np.exp(velocity_spread) * rng.standard_normal(velocity.shape)
        offset = offset + temperature * np.exp(offset_spread) * rng.standard_normal(offset.shape)
        previous = np.concatenate(
            [hits, hits * np.clip(velocity, 0.05, 1), hits * np.clip(offset, -0.5, 0.5)], axis=1
        ).astype(np.float32)
        bars[:, step] = previous

    return bars
