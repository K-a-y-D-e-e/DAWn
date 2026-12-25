"""Turns MIDI drum performances, and loops from transcribe.py, into one-bar examples for the drum model.

Every example has 16 steps of 4 lanes, in the order of LANES: which drums are hit, how hard
(0-1), and how early or late (-0.5 to 0.5 of a step).
"""

import csv
import hashlib
from dataclasses import dataclass
from pathlib import Path

import mido
import numpy as np

STEPS = 16
LANES = ("kick", "snare", "closed_hat", "open_hat")

# The notes of General MIDI and of the Roland kit that the Groove MIDI Dataset was played on.
# Rides keep time like hats do, so they are read as hats. Toms and crashes are left out.
NOTES = {
    **dict.fromkeys((35, 36), 0),
    **dict.fromkeys((37, 38, 40), 1),
    **dict.fromkeys((22, 42, 44, 51, 53, 59), 2),
    **dict.fromkeys((26, 46), 3),
}

STYLES = ("hiphop", "funk", "soul", "rock", "punk", "jazz", "latin", "afro", "reggae", "pop", "other", "trap")
STYLE_OF = {
    "hiphop": "hiphop", "funk": "funk", "neworleans": "funk", "soul": "soul", "gospel": "soul", "rock": "rock",
    "punk": "punk", "jazz": "jazz", "blues": "jazz", "latin": "latin", "afrocuban": "afro", "afrobeat": "afro",
    "highlife": "afro", "reggae": "reggae", "pop": "pop", "dance": "pop",
}  # fmt: skip


@dataclass(frozen=True)
class Bars:
    hits: np.ndarray  # [bar, step, lane], 0 or 1
    velocities: np.ndarray
    offsets: np.ndarray
    styles: np.ndarray  # [bar], an index into STYLES
    tempos: np.ndarray  # [bar], in BPM

    def __len__(self) -> int:
        return len(self.hits)

    def where(self, chosen: np.ndarray) -> "Bars":
        return Bars(*(getattr(self, name)[chosen] for name in self.__dataclass_fields__))


def read_bars(file: Path) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The bars of a 4/4 performance that was played to a click."""
    midi = mido.MidiFile(file)
    step_ticks = midi.ticks_per_beat / 4
    notes = []
    for track in midi.tracks:
        tick = 0
        for message in track:
            tick += message.time
            if message.type == "note_on" and message.velocity > 0 and message.note in NOTES:
                notes.append((tick / step_ticks, NOTES[message.note], message.velocity / 127))

    count = int(max((at for at, _, _ in notes), default=0) + 0.5) // STEPS + 1
    hits, velocities, offsets = (np.zeros((count, STEPS, len(LANES)), np.float32) for _ in range(3))
    for at, lane, velocity in notes:
        step = int(np.floor(at + 0.5))
        bar, step_in_bar = divmod(step, STEPS)
        # Of a flam or roll within one step, the loudest hit is kept.
        if bar < count and velocity > velocities[bar, step_in_bar, lane]:
            hits[bar, step_in_bar, lane] = 1
            velocities[bar, step_in_bar, lane] = velocity
            offsets[bar, step_in_bar, lane] = at - step
    return hits, velocities, offsets


def load_groove_dataset(folder: Path) -> dict[str, Bars]:
    """The Groove MIDI Dataset, by its own split into train, validation and test."""
    parts: dict[str, list[tuple]] = {"train": [], "validation": [], "test": []}
    with open(folder / "info.csv", newline="") as file:
        for row in csv.DictReader(file):
            if row["time_signature"] != "4-4" or row["beat_type"] != "beat":
                continue
            hits, velocities, offsets = read_bars(folder / row["midi_filename"])
            # Nearly empty bars are count-ins, endings and breaks.
            full = (hits.sum(axis=(1, 2)) >= 4) & (hits[:, :, :2].sum(axis=(1, 2)) >= 1)
            style = STYLES.index(STYLE_OF.get(row["style"].split("/")[0], "other"))
            count = int(full.sum())
            parts[row["split"]].append(
                (hits[full], velocities[full], offsets[full], np.full(count, style), np.full(count, float(row["bpm"])))
            )
    return {
        name: Bars(*(np.concatenate(columns) for columns in zip(*rows, strict=True))) for name, rows in parts.items()
    }


def load_trap_loops(file: Path) -> dict[str, Bars]:
    """The output of transcribe.py. These loops are programmed, so every hit is exactly on its step."""
    with np.load(file) as loops:
        loudness, tempos = loops["loudness"].astype(np.float32), loops["tempos"]
    parts: dict[str, list[tuple]] = {"train": [], "validation": [], "test": []}

    for loop, tempo in zip(loudness, tempos, strict=True):
        # Many loops share a kick line. All of those go to the same part, so that the test is on new ones.
        group = hashlib.sha256((loop[:, :, 0] > 0).tobytes()).digest()[0] % 10
        # Loops repeat themselves. Each different bar counts once.
        _, first = np.unique((loop > 0).reshape(len(loop), -1), axis=0, return_index=True)
        bars = loop[np.sort(first)]
        bars = bars[((bars > 0).sum(axis=(1, 2)) >= 4) & (bars[:, :, :2].max(axis=(1, 2)) > 0)]
        count = len(bars)
        parts["test" if group == 0 else "validation" if group == 1 else "train"].append(
            (bars > 0, bars, np.zeros_like(bars), np.full(count, STYLES.index("trap")), np.full(count, float(tempo)))
        )
    return {
        name: Bars(*(np.concatenate(columns) for columns in zip(*rows, strict=True))) for name, rows in parts.items()
    }


def load_all(groove_folder: Path, trap_file: Path) -> dict[str, Bars]:
    groove, trap = load_groove_dataset(groove_folder), load_trap_loops(trap_file)
    return {
        part: Bars(
            *(np.concatenate([getattr(groove[part], name), getattr(trap[part], name)]) for name in Bars.__annotations__)
        )
        for part in groove
    }
