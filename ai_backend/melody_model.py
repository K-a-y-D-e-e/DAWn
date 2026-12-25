"""The trained melody model: a small recurrent network that writes four bars, step by step.

Pitches are relative to the tonic of the key. The network hears the bass note of each bar, and what
it played one and two bars before, so that it can repeat and vary its own ideas. It only needs
numpy here. `training/train_melody.py` trains it.
"""

from collections.abc import Mapping
from typing import Any

import numpy as np

from .drum_model import advance

BARS, BAR_STEPS = 4, 16
STEPS = BARS * BAR_STEPS

# What happens on a step: silence, the last note goes on, or a note starts.
REST, HOLD, FIRST_NOTE = 0, 1, 2
LOWEST, HIGHEST = -9, 22  # semitones from the tonic
TOKENS = FIRST_NOTE + HIGHEST - LOWEST + 1

NO_BASS = 12  # the other bass values are semitones from the tonic, 0 to 11
MODES = ("minor", "major")
EMBEDDING = 24

Weights = Mapping[str, Any]


def initial_weights(rng: np.random.Generator, size: int = 256) -> dict[str, np.ndarray]:
    inputs = 3 * EMBEDDING + BAR_STEPS + BARS + 2 * (NO_BASS + 1) + len(MODES) + 1

    def matrix(rows: int, columns: int) -> np.ndarray:
        return (rng.standard_normal((rows, columns)) / np.sqrt(rows)).astype(np.float32)

    weights = {"token": matrix(TOKENS, EMBEDDING), "out": 0.1 * matrix(size + 3 * EMBEDDING, TOKENS)}
    weights["out_bias"] = np.zeros(TOKENS, np.float32)
    for gate in ("update", "reset", "candidate"):
        weights[gate] = matrix(inputs + size, size)
        weights[f"{gate}_bias"] = np.zeros(size, np.float32)
    return weights


def remembered(weights: Weights, last: Any, bar_ago: Any, two_bars_ago: Any, xp: Any = np) -> Any:
    return xp.concatenate([weights["token"][last], weights["token"][bar_ago], weights["token"][two_bars_ago]], axis=1)


def step_inputs(memory: Any, step: Any, bass: Any, next_bass: Any, mode: Any, notes: Any, xp: Any = np) -> Any:
    """One row for each melody. `notes` is how many notes the whole melody has."""
    count = len(mode)

    def one_hot(value: Any, size: int) -> Any:
        return xp.eye(size, dtype=np.float32)[value]

    beat = xp.broadcast_to(one_hot(step % BAR_STEPS, BAR_STEPS), (count, BAR_STEPS))
    bar = xp.broadcast_to(one_hot(step // BAR_STEPS, BARS), (count, BARS))
    return xp.concatenate(
        [
            memory,
            beat,
            bar,
            one_hot(bass, NO_BASS + 1),
            one_hot(next_bass, NO_BASS + 1),
            one_hot(mode, len(MODES)),
            (notes / 20 - 1)[:, None],
        ],
        axis=1,
    )


def token_scores(weights: Weights, state: Any, memory: Any, xp: Any = np) -> Any:
    return xp.concatenate([state, memory], axis=1) @ weights["out"] + weights["out_bias"]


def sample(
    weights: Weights,
    rng: np.random.Generator,
    bass: np.ndarray,
    mode: np.ndarray,
    notes: np.ndarray,
    allowed: np.ndarray | None = None,
    starts: np.ndarray | None = None,
    same_rhythm: int = 0,
    temperature: float = 0.9,
) -> tuple[np.ndarray, np.ndarray]:
    """Writes one melody for each row of `bass` ([melody, bar]): the tokens, and how likely each melody is.

    `allowed` marks the tokens that may be used, and `starts` the steps of a bar on which notes may
    start. The first `same_rhythm` steps of bar 3 on repeat the rhythm of bar 1 on, not its pitches.
    """
    count = len(bass)
    state = np.zeros((count, weights["update_bias"].shape[0]), np.float32)
    tokens = np.zeros((count, STEPS), np.int64)
    likelihood = np.zeros(count)
    silence = np.zeros(count, np.int64)

    for step in range(STEPS):
        bar = step // BAR_STEPS
        last, bar_ago, two_bars_ago = (tokens[:, step - n] if step >= n else silence for n in (1, 16, 32))
        memory = remembered(weights, last, bar_ago, two_bars_ago)
        state = advance(weights, state, step_inputs(memory, step, bass[:, bar], bass[:, (bar + 1) % BARS], mode, notes))
        scores = token_scores(weights, state, memory)
        if allowed is not None:
            scores = np.where(allowed, scores, -np.inf)
        if starts is not None and not starts[step % BAR_STEPS]:
            scores[:, FIRST_NOTE:] = -np.inf
        if BARS // 2 * BAR_STEPS <= step < BARS // 2 * BAR_STEPS + same_rhythm:
            before = np.minimum(two_bars_ago, FIRST_NOTE)[:, None]
            scores = np.where(np.minimum(np.arange(TOKENS), FIRST_NOTE) == before, scores, -np.inf)
        # A note can only go on if there is one.
        scores[:, HOLD] = np.where(last == REST, -np.inf, scores[:, HOLD])
        tokens[:, step] = np.argmax(scores / temperature + rng.gumbel(size=scores.shape), axis=1)
        chances = scores - np.logaddexp.reduce(scores, axis=1, keepdims=True)
        likelihood += chances[np.arange(count), tokens[:, step]]

    return tokens, likelihood
