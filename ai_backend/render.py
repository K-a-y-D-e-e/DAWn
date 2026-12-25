"""Turns a plan into an editable beat, and humanizes it.

The plan may come from a trained model, so everything in it is brought into range here. The
same plan and seed always give the same beat.
"""

import random
from dataclasses import dataclass

from .errors import BackendError
from .models import (
    BAR_TICKS,
    BEND_RANGE_SEMITONES,
    LANE_NOTES,
    MAX_PATTERN_BARS,
    MAX_SONG_BARS,
    STEP_TICKS,
    STEPS,
    Beat,
    Clip,
    Engine,
    Key,
    Lane,
    LaneId,
    Lead,
    Melody,
    NoteEvent,
    Pattern,
    PitchBend,
    StepPattern,
)
from .plan import BassNote, BeatPlan, Feel, MelodyNote, PatternPlan, Touch

MAX_PATTERNS = 16
MAX_OFFSET = STEP_TICKS // 2 - 1  # a hit stays closest to its own step
LOWEST_BASS_NOTE, HIGHEST_BASS_NOTE = 24, 60
LOWEST_MELODY_NOTE, HIGHEST_MELODY_NOTE = 48, 96


@dataclass(frozen=True)
class Humanizer:
    """How far a player strays from the grid. All in ticks; one tick is about 0.45 ms at 140 BPM."""

    snare_delay: int
    hat_spread: int
    snare_spread: int
    velocity_spread: int


FEELS: dict[Feel, Humanizer] = {
    "tight": Humanizer(snare_delay=0, hat_spread=4, snare_spread=2, velocity_spread=4),
    "natural": Humanizer(snare_delay=6, hat_spread=9, snare_spread=6, velocity_spread=7),
    "laid_back": Humanizer(snare_delay=22, hat_spread=14, snare_spread=8, velocity_spread=9),
}

VELOCITIES: dict[LaneId, dict[str, int]] = {
    "kick": {"X": 120, "x": 108, "g": 62},
    "snare": {"X": 118, "x": 108, "g": 44},
    "closed_hat": {"X": 104, "x": 84, "g": 50},
    "open_hat": {"X": 104, "x": 90, "g": 58},
}


def _clamp(value: float, low: int, high: int) -> int:
    return max(low, min(high, round(value)))


def _spread(rng: random.Random, amount: int) -> int:
    """A small random amount, near zero most of the time and never more than twice `amount`."""
    return _clamp(rng.gauss(0, amount), -2 * amount, 2 * amount) if amount else 0


def _render_lane(lane: LaneId, steps: str, touches: dict[int, Touch], feel: Humanizer, rng: random.Random) -> Lane:
    symbols = [c if c in "Xxg" else "-" for c in steps[:STEPS].ljust(STEPS, "-")]
    velocities, offsets = [], []

    for step, symbol in enumerate(symbols):
        if symbol == "-":
            velocities.append(0)
            offsets.append(0)
            continue

        velocity = VELOCITIES[lane][symbol] + _spread(rng, feel.velocity_spread)
        offset = 0  # the kick holds the grid, together with the bass

        if lane in ("closed_hat", "open_hat"):
            # Hands lean on the beat, and play the notes between lighter.
            velocity += 6 if step % 4 == 0 else (-7 if step % 2 else 0)
            offset = _spread(rng, feel.hat_spread)
        elif lane == "snare":
            offset = feel.snare_delay + _spread(rng, feel.snare_spread)

        if touch := touches.get(step):
            velocity = touch.velocity
            if touch.offset_ticks is not None:
                offset = _clamp(touch.offset_ticks, -MAX_OFFSET, MAX_OFFSET)

        velocities.append(_clamp(velocity, 1, 127))
        offsets.append(max(0, offset) if step == 0 else offset)

    return Lane(
        id=lane,
        midi_note=LANE_NOTES[lane],
        enabled=[symbol != "-" for symbol in symbols],
        velocities=velocities,
        micro_offsets_ticks=offsets,
    )


def _swing_ticks(step: int, swing_percent: float) -> int:
    """The same delay that the app gives to every second drum step."""
    return round((swing_percent - 50) / 50 * STEP_TICKS) if step % 2 else 0


def _render_glide(note: BassNote, pitch: int, duration: int) -> list[PitchBend]:
    if note.glide_to is None:
        return []

    semitones = _clamp(note.glide_to - pitch, -BEND_RANGE_SEMITONES, BEND_RANGE_SEMITONES)

    if semitones == 0 or duration < 4:
        return []

    # The note is heard first, slides quickly, and then stays at its new pitch.
    start = duration // 2
    length = min(STEP_TICKS, duration - start - 1)
    return [
        PitchBend(offset_ticks=start, value=0),
        PitchBend(offset_ticks=start + length, value=round(semitones * 8192 / BEND_RANGE_SEMITONES)),
    ]


def _render_bass(plan: PatternPlan, bars: int, swing: float, feel: Humanizer, rng: random.Random) -> list[NoteEvent]:
    # One note at a time, as a bass plays. The first of the notes at one step is kept.
    by_step: dict[int, BassNote] = {}

    for note in plan.bass:
        if 0 <= note.step < bars * STEPS and note.length > 0:
            by_step.setdefault(note.step, note)

    steps = sorted(by_step)
    starts = [step * STEP_TICKS + _swing_ticks(step, swing) for step in steps] + [bars * BAR_TICKS]
    events = []

    for i, step in enumerate(steps):
        note = by_step[step]
        duration = min(note.length * STEP_TICKS, starts[i + 1] - starts[i])
        pitch = _clamp(note.note, LOWEST_BASS_NOTE, HIGHEST_BASS_NOTE)
        velocity = (116 if note.accent else 102) + _spread(rng, feel.velocity_spread // 2)
        events.append(
            NoteEvent(
                start_tick=starts[i],
                duration_ticks=duration,
                note=pitch,
                velocity=_clamp(velocity, 1, 127),
                pitch_bend=_render_glide(note, pitch, duration),
            )
        )

    return events


def _render_melody(plan: PatternPlan, bars: int, swing: float, feel: Humanizer, rng: random.Random) -> list[NoteEvent]:
    # One note at a time, as it is sung or whistled. The first of the notes at one step is kept.
    by_step: dict[int, MelodyNote] = {}

    for note in plan.melody:
        if 0 <= note.step < bars * STEPS and note.length > 0:
            by_step.setdefault(note.step, note)

    steps = sorted(by_step)
    # Hands are never exactly on the grid, but the first note cannot be early, and each has to stay in order.
    starts = [
        step * STEP_TICKS
        + _swing_ticks(step, swing)
        + max(0 if step == 0 else -MAX_OFFSET, _spread(rng, feel.hat_spread))
        for step in steps
    ] + [bars * BAR_TICKS]
    events = []

    for i, step in enumerate(steps):
        note = by_step[step]
        velocity = (100 if note.accent else 88) + (-8 if step % 2 else 0) + _spread(rng, feel.velocity_spread)
        events.append(
            NoteEvent(
                start_tick=starts[i],
                duration_ticks=max(1, min(note.length * STEP_TICKS, starts[i + 1] - starts[i])),
                note=_clamp(note.note, LOWEST_MELODY_NOTE, HIGHEST_MELODY_NOTE),
                velocity=_clamp(velocity, 1, 127),
            )
        )

    return events


def _short_name(name: str, fallback: str) -> str:
    printable = "".join(c if c.isprintable() else " " for c in name)
    return " ".join(printable.split())[:40].strip() or fallback


def _render_playlist(plan: BeatPlan, patterns: list[Pattern]) -> list[Clip]:
    clips: list[Clip] = []
    bar = 0

    for section in plan.arrangement:
        if not 0 <= section.pattern < len(patterns):
            continue

        for _ in range(_clamp(section.repeats, 1, 16)):
            bars = patterns[section.pattern].melody.bars

            if bar + bars > MAX_SONG_BARS:
                return clips

            clips.append(Clip(pattern=section.pattern, track=section.pattern % 8, start_bar=bar))
            bar += bars

    return clips


def render_beat(plan: BeatPlan, engine: Engine, seed: int) -> Beat:
    rng = random.Random(seed)
    feel = FEELS[plan.feel]
    swing = round(max(50.0, min(75.0, plan.swing_percent)), 1)
    patterns = []

    for i, item in enumerate(plan.patterns[:MAX_PATTERNS]):
        bars = _clamp(item.bars, 1, MAX_PATTERN_BARS)
        lanes: dict[LaneId, str] = {
            "kick": item.kick,
            "snare": item.snare,
            "closed_hat": item.closed_hat,
            "open_hat": item.open_hat,
        }
        patterns.append(
            Pattern(
                name=_short_name(item.name, f"Pattern {i + 1}"),
                drums=StepPattern(
                    swing_percent=swing,
                    lanes=[
                        _render_lane(lane, steps, item.touches.get(lane, {}), feel, rng)
                        for lane, steps in lanes.items()
                    ],
                ),
                melody=Melody(bars=bars, events=_render_bass(item, bars, swing, feel, rng)),
                lead=Lead(events=_render_melody(item, bars, swing, feel, rng)),
            )
        )

    if not any(p.melody.events or p.lead.events or any(any(lane.enabled) for lane in p.drums.lanes) for p in patterns):
        raise BackendError(502, "empty_beat", "The co-producer returned an empty beat. Try again or change the prompt.")

    return Beat(
        name=_short_name(plan.title, "New beat"),
        engine=engine,
        seed=seed,
        tempo_bpm=round(max(20.0, min(300.0, plan.tempo_bpm)), 1),
        key=Key(root=plan.key_root, mode=plan.key_mode),
        patterns=patterns,
        playlist=_render_playlist(plan, patterns),
    )
