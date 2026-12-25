"""What a planner decides: which hits and notes, but not yet how hard or how exactly in time."""

from typing import Literal

from pydantic import BaseModel, Field

from .models import LaneId, Mode, Root

Feel = Literal["tight", "natural", "laid_back"]

_DRUMS = "16 characters, one for each 1/16 step: X accented hit, x hit, g quiet ghost hit, - silence."


class BassNote(BaseModel):
    step: int = Field(description="Start, in 1/16 steps from the start of the pattern. Bar 2 starts at 16.")
    length: int = Field(description="Length in 1/16 steps.")
    note: int = Field(description="MIDI note, 24 to 60. C1 is 24 and C2 is 36.")
    accent: bool
    glide_to: int | None = Field(
        description="MIDI note that the pitch slides to during the note, at most 12 semitones away. Null for none."
    )


class MelodyNote(BaseModel):
    step: int = Field(description="Start, in 1/16 steps from the start of the pattern. Bar 2 starts at 16.")
    length: int = Field(description="Length in 1/16 steps.")
    note: int = Field(description="MIDI note, 48 to 96. Middle C is 60.")
    accent: bool


class Touch(BaseModel):
    """How a drummer played one hit."""

    velocity: int = Field(description="1 to 127.")
    offset_ticks: int | None = Field(
        description="How early or late, apart from the swing. 240 ticks are 1/16. Null to humanize it."
    )


class PatternPlan(BaseModel):
    name: str = Field(description="Short, such as Verse A.")
    bars: int = Field(description="1 to 8. The drums repeat in every bar, and the bass runs through all of them.")
    kick: str = Field(description=_DRUMS)
    snare: str = Field(description=_DRUMS)
    closed_hat: str = Field(description=_DRUMS)
    open_hat: str = Field(description=_DRUMS)
    bass: list[BassNote]
    melody: list[MelodyNote] = Field(default_factory=list, description="One note at a time, above the bass.")
    touches: dict[LaneId, dict[int, Touch]] = Field(
        default_factory=dict, description="By drum and step. Hits without one are humanized instead."
    )


class Section(BaseModel):
    pattern: int = Field(description="Index into patterns, from 0.")
    repeats: int = Field(description="How many times the pattern plays in a row, 1 to 16.")


class BeatPlan(BaseModel):
    title: str = Field(description="A short original working title.")
    tempo_bpm: float
    key_root: Root
    key_mode: Mode
    swing_percent: float = Field(description="50 is straight, 66 is a triplet feel, 75 is the most.")
    feel: Feel
    patterns: list[PatternPlan]
    arrangement: list[Section] = Field(description="The song, in order.")

    def uses_model(self) -> bool:
        return any(pattern.touches for pattern in self.patterns)
