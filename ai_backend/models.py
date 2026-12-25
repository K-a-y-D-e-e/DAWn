"""The JSON documents of the API. Times are in ticks at PPQ 960, and a bar is 3840 ticks."""

from typing import Annotated, Literal

from pydantic import BaseModel, ConfigDict, Field, StringConstraints

PPQ = 960
STEPS = 16
STEP_TICKS = PPQ // 4
BAR_TICKS = STEPS * STEP_TICKS

MAX_PATTERN_BARS = 8
MAX_SONG_BARS = 256
MAX_SEED = 2**31 - 1

# A pitch_bend value of 8192 is this many semitones up.
BEND_RANGE_SEMITONES = 12

# builtin: genre rules. model: drums from the trained drum model, and the rest from the rules.
Engine = Literal["builtin", "model"]
LaneId = Literal["kick", "snare", "closed_hat", "open_hat"]
Mode = Literal["major", "minor", "dorian", "phrygian"]
Root = Literal["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]

LANE_NOTES: dict[LaneId, int] = {"kick": 36, "snare": 38, "closed_hat": 42, "open_hat": 46}


class Document(BaseModel):
    model_config = ConfigDict(extra="forbid", populate_by_name=True)


class EngineStatus(Document):
    id: Engine
    available: bool
    message: str


class Health(Document):
    schema_: Literal["ai-daw.health"] = Field("ai-daw.health", alias="schema")
    version: Literal[1] = 1
    engines: list[EngineStatus]


class BeatRequest(Document):
    schema_: Literal["ai-daw.beat-request"] = Field(alias="schema")
    version: Literal[1]
    prompt: Annotated[str, StringConstraints(strip_whitespace=True, min_length=1, max_length=2000)]
    engine: Engine = "builtin"
    seed: int | None = Field(None, ge=0, le=MAX_SEED)


class Key(Document):
    root: Root
    mode: Mode


class AnalysisRequest(Document):
    schema_: Literal["ai-daw.analysis-request"] = Field(alias="schema")
    version: Literal[1]
    path: Annotated[str, StringConstraints(min_length=1, max_length=4096)]


class Lane(Document):
    id: LaneId
    midi_note: int
    enabled: list[bool]
    velocities: list[int]
    micro_offsets_ticks: list[int]


class StepPattern(Document):
    schema_: Literal["ai-daw.step-pattern"] = Field("ai-daw.step-pattern", alias="schema")
    version: Literal[1] = 1
    steps: Literal[16] = 16
    step_length_ticks: int = STEP_TICKS
    swing_percent: float = Field(ge=50, le=75)
    lanes: list[Lane]


class PitchBend(Document):
    offset_ticks: int = Field(ge=0)
    value: int = Field(ge=-8192, le=8192)


class NoteEvent(Document):
    type: Literal["note"] = "note"
    start_tick: int = Field(ge=0)
    duration_ticks: int = Field(ge=1)
    note: int = Field(ge=0, le=127)
    velocity: int = Field(ge=1, le=127)
    pitch_bend: list[PitchBend] = []


class Melody(Document):
    bars: int = Field(ge=1, le=MAX_PATTERN_BARS)
    events: list[NoteEvent]


class Lead(Document):
    events: list[NoteEvent]


class Pattern(Document):
    """`melody` is the bass, as in a project file, and also says how long the pattern is."""

    name: str
    drums: StepPattern
    melody: Melody
    lead: Lead = Lead(events=[])


class Clip(Document):
    pattern: int
    track: int
    start_bar: int


class Beat(Document):
    """A generated beat. `patterns` and `playlist` are the same as in a project file."""

    schema_: Literal["ai-daw.beat"] = Field("ai-daw.beat", alias="schema")
    version: Literal[1] = 1
    name: str
    engine: Engine
    seed: int
    tempo_bpm: float = Field(ge=20, le=300)
    key: Key
    patterns: list[Pattern]
    playlist: list[Clip]


class KeyGuess(Document):
    key: Key
    confidence: float = Field(ge=0, le=1)


class Chord(Document):
    """A major or minor chord, such as F#m. Beats are counted from the first downbeat."""

    name: str
    start_beat: int
    beats: int


class Analysis(Document):
    """What a reference track is like. It has none of the track's audio or melody."""

    schema_: Literal["ai-daw.analysis"] = Field("ai-daw.analysis", alias="schema")
    version: Literal[1] = 1
    duration_seconds: float
    tempo_bpm: float = Field(ge=20, le=300)
    tempo_steadiness: float = Field(ge=0, le=1)
    first_downbeat_seconds: float
    keys: list[KeyGuess]  # the likeliest first
    chords: list[Chord]
    groove: StepPattern
    separated: bool  # whether the instruments were separated first
