"""Writes the melody of a beat with the trained melody model."""

from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

import numpy as np

from . import melody_model
from .melody_model import BAR_STEPS, FIRST_NOTE, HIGHEST, HOLD, LOWEST, REST
from .plan import MelodyNote

TRAINED_MODEL = Path(__file__).with_name("melody_model.npz")
CANDIDATES = 64
TEMPERATURE = 0.85  # below 1, the model stays closer to what it finds likely
SAME_RHYTHM = 24  # bars 3 and 4 answer bars 1 and 2 in the same rhythm, and end in their own way
LONGEST_SILENCE = 12  # in steps
CHORD_NOTES = (0, 3, 4, 7)  # semitones above the bass that sound settled


@dataclass(frozen=True)
class Phrase:
    """What a melody of four bars has to fit."""

    scale: tuple[int, ...]  # semitones from the tonic
    chords: tuple[int, ...]  # the bass of each bar, in semitones from the tonic
    notes: int  # how many, about
    on_eighths: bool  # whether notes only start on every second step


class Melodist:
    def __init__(self, weights: dict[str, np.ndarray]) -> None:
        self.weights = weights

    def write(self, phrase: Phrase, tonic: int, seed: int) -> list[MelodyNote]:
        """The best of many melodies. `tonic` is a MIDI note, which most notes will be above."""
        pitches = np.arange(LOWEST, HIGHEST + 1)
        chords = np.array(phrase.chords) % 12
        tokens, likelihood = melody_model.sample(
            self.weights,
            np.random.default_rng(seed),
            np.tile(chords, (CANDIDATES, 1)),
            np.full(CANDIDATES, 1 if 4 in phrase.scale else 0),
            np.full(CANDIDATES, phrase.notes, np.float32),
            allowed=np.concatenate([[True, True], np.isin(pitches % 12, phrase.scale)]),
            starts=np.arange(BAR_STEPS) % 2 == 0 if phrase.on_eighths else None,
            same_rhythm=SAME_RHYTHM,
            temperature=TEMPERATURE,
        )
        scores = [self._rate(melody, chords, phrase.notes) for melody in tokens]
        return _to_notes(tokens[np.argmax(np.array(scores) + likelihood / melody_model.STEPS)], tonic)

    @staticmethod
    def _rate(melody: np.ndarray, chords: np.ndarray, notes: int) -> float:
        """0 for a melody that fits the beat, and less for each thing that does not."""
        starts = np.flatnonzero(melody >= FIRST_NOTE)
        if len(starts) == 0:
            return -100.0

        # On the downbeats, and on a long note, a clash with the 808 is easy to hear.
        clashes = 0.0
        for step in starts:
            length = _length(melody, int(step))
            if step % BAR_STEPS == 0 or length >= 4:
                interval = (melody[step] - FIRST_NOTE + LOWEST - chords[step // BAR_STEPS]) % 12
                clashes += interval not in CHORD_NOTES

        # The melody loops, so a silence can run over its end.
        silent = np.concatenate([melody, melody]) == REST
        longest = run = 0
        for is_silent in silent:
            run = run + 1 if is_silent else 0
            longest = max(longest, run)

        too_far = max(0, abs(len(starts) - notes) - 2)
        # A tune that stays on a pitch, or that only has one note length, is dull once it loops.
        repeated = max(0.0, float(np.mean(np.diff(melody[starts]) == 0)) - 0.25) if len(starts) > 1 else 1.0
        dull = max(0, 4 - len(set(melody[starts]))) + max(0, 3 - len(set(np.diff(starts))))
        return -0.5 * clashes - 0.5 * too_far - 3 * repeated - 0.5 * dull - 0.25 * max(0, longest - LONGEST_SILENCE)


def _length(melody: np.ndarray, start: int) -> int:
    end = start + 1
    while end < len(melody) and melody[end] == HOLD:
        end += 1
    return end - start


def _to_notes(melody: np.ndarray, tonic: int) -> list[MelodyNote]:
    return [
        MelodyNote(
            step=int(step),
            length=_length(melody, int(step)),
            note=tonic + int(melody[step]) - FIRST_NOTE + LOWEST,
            accent=bool(step % (BAR_STEPS // 2) == 0),
        )
        for step in np.flatnonzero(melody >= FIRST_NOTE)
    ]


@lru_cache
def load_melodist(file_name: Path = TRAINED_MODEL) -> Melodist:
    with np.load(file_name) as file:
        return Melodist({name: file[name].astype(np.float32) for name in file.files})
