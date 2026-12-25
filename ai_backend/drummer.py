"""Plays the drums of a beat with the trained drum model."""

from dataclasses import dataclass, field
from functools import lru_cache
from pathlib import Path

import numpy as np

from . import drum_model
from .models import STEP_TICKS, STEPS, LaneId
from .plan import Touch

LANES: tuple[LaneId, ...] = ("kick", "snare", "closed_hat", "open_hat")
TRAINED_MODEL = Path(__file__).with_name("drum_model.npz")
CANDIDATES = 64
TEMPERATURE = 0.85  # below 1, the model stays closer to what it finds likely
KEPT_STEPS = 12  # a B pattern starts like its A pattern, and ends in its own way


@dataclass(frozen=True)
class Habits:
    """What a verse needs to carry a song, and how full it is."""

    verse_hits: int = 14
    hook_hits: int = 18
    backbeat: tuple[int, ...] = (4, 12)
    is_programmed: bool = False  # learned from loops on an exact grid, so there is no timing to copy


HABITS = {"trap": Habits(verse_hits=10, hook_hits=13, backbeat=(8,), is_programmed=True)}


@dataclass(frozen=True)
class Groove:
    """One bar of drums, in the same notation as a plan."""

    kick: str
    snare: str
    closed_hat: str
    open_hat: str
    touches: dict[LaneId, dict[int, Touch]] = field(default_factory=dict)


@dataclass(frozen=True)
class Performance:
    grooves: tuple[Groove, Groove, Groove, Groove]  # verse A and B, hook A and B
    swing_percent: float | None  # None if the model has not learned any


class Drummer:
    def __init__(self, weights: dict[str, np.ndarray], styles: list[str]) -> None:
        self.weights = weights
        self._styles = styles

    def play(self, style: str, tempo: float, energy: int, straight: bool, seed: int) -> Performance:
        """`energy` is -1 for a sparse beat, 0 for a normal one and 1 for a busy one."""
        rng = np.random.default_rng(seed)
        habits = HABITS.get(style, Habits())
        bars = []

        for hits in (habits.verse_hits, habits.hook_hits):
            bars.append(self._write(rng, style, tempo, hits + 3 * energy, None))
            bars.append(self._write(rng, style, tempo, hits + 3 * energy + 1, bars[-1][:KEPT_STEPS]))

        if habits.is_programmed:
            verse_a, verse_b, hook_a, hook_b = (_to_groove(bar, None) for bar in bars)
            return Performance((verse_a, verse_b, hook_a, hook_b), None)

        # The app delays every second step by one amount, so the drummer's own swing is found first.
        hit = np.concatenate([bar[1::2, :4] for bar in bars]) > 0
        late = np.concatenate([bar[1::2, 8:] for bar in bars])
        delay = float(np.clip(late[hit].mean(), 0, 0.5)) if hit.any() else 0.0
        swing = 50.0 if straight else round(50 + 50 * delay, 1)
        verse_a, verse_b, hook_a, hook_b = (_to_groove(bar, delay) for bar in bars)
        return Performance((verse_a, verse_b, hook_a, hook_b), swing)

    def _write(
        self, rng: np.random.Generator, style: str, tempo: float, hits: int, start: np.ndarray | None
    ) -> np.ndarray:
        """The best of many bars: [step, hits and velocities and offsets of the 4 drums]."""
        written = drum_model.sample(
            self.weights,
            rng,
            np.full(CANDIDATES, self._styles.index(style)),
            np.full(CANDIDATES, tempo, np.float32),
            np.full(CANDIDATES, hits, np.float32),
            TEMPERATURE,
            start,
        )
        # A verse has to carry a song: a kick on the one, a backbeat, and the number of hits that was
        # asked for. Among equals, the first is taken, which is random.
        played = written[:, :, :4]
        backbeat = list(HABITS.get(style, Habits()).backbeat)
        misses = 1 - played[:, 0, 0] + (1 - played[:, backbeat, 1]).sum(axis=1)
        return written[np.argmin(10 * misses + np.maximum(np.abs(played.sum(axis=(1, 2)) - hits) - 2, 0))]


def _to_groove(bar: np.ndarray, delay: float | None) -> Groove:
    """`delay` is what the swing already adds to every second step. None leaves the timing open."""
    steps: dict[LaneId, str] = {}
    touches: dict[LaneId, dict[int, Touch]] = {}

    for i, lane in enumerate(LANES):
        text = ""
        touches[lane] = {}

        for step in range(STEPS):
            hit, velocity, late = (float(bar[step, i + part]) for part in (0, 4, 8))

            if not hit:
                text += "-"
                continue

            text += "X" if velocity > 0.8 else "x" if velocity > 0.4 else "g"
            offset = None
            if delay is not None:
                offset = round((late - (delay if step % 2 else 0)) * STEP_TICKS)
                # Nothing can play before the start of a pattern.
                offset = max(0, offset) if step == 0 else offset
            touches[lane][step] = Touch(velocity=max(1, min(127, round(velocity * 127))), offset_ticks=offset)

        steps[lane] = text

    return Groove(steps["kick"], steps["snare"], steps["closed_hat"], steps["open_hat"], touches)


@lru_cache
def load_drummer(file_name: Path = TRAINED_MODEL) -> Drummer:
    with np.load(file_name) as file:
        weights = {name: file[name] for name in file.files}
    styles = [str(style) for style in weights.pop("styles")]
    return Drummer({name: values.astype(np.float32) for name, values in weights.items()}, styles)
