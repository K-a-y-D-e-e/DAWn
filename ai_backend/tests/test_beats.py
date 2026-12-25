from typing import Any

import pytest

from ai_backend.builtin_planner import find_key, plan_beat
from ai_backend.drummer import load_drummer
from ai_backend.errors import BackendError
from ai_backend.melodist import load_melodist
from ai_backend.models import BAR_TICKS, LANE_NOTES, STEP_TICKS
from ai_backend.plan import BassNote, BeatPlan, MelodyNote, PatternPlan, Section
from ai_backend.render import render_beat
from ai_backend.styles import STYLES

SEEDS = range(12)
SCALE = {"major": {0, 2, 4, 5, 7, 9, 11}, "minor": {0, 2, 3, 5, 7, 8, 10}}


def make_plan(**changes) -> BeatPlan:
    pattern: dict[str, Any] = dict(
        name="A", bars=1, kick="X---x---x---x---", snare="", closed_hat="", open_hat="", bass=[]
    )
    pattern.update(changes)
    return BeatPlan(
        title="Test", tempo_bpm=120, key_root="C", key_mode="minor", swing_percent=50, feel="tight",
        patterns=[PatternPlan(**pattern)], arrangement=[Section(pattern=0, repeats=2)],
    )  # fmt: skip


def bass_note(step=0, length=4, note=36, glide_to=None) -> BassNote:
    return BassNote(step=step, length=length, note=note, accent=False, glide_to=glide_to)


def melody_note(step=0, length=2, note=72) -> MelodyNote:
    return MelodyNote(step=step, length=length, note=note, accent=False)


@pytest.mark.parametrize("style", STYLES, ids=lambda style: style.name)
@pytest.mark.parametrize("drummer", [None, load_drummer()], ids=["rules", "model"])
def test_every_style_makes_a_beat_that_the_app_can_open(style, drummer):
    for seed in SEEDS:
        beat = render_beat(plan_beat(f"a {style.words[0]} beat", seed, drummer), "builtin", seed)
        assert style.tempo[0] <= beat.tempo_bpm <= style.tempo[1]

        for pattern in beat.patterns:
            assert [lane.id for lane in pattern.drums.lanes] == list(LANE_NOTES)

            for lane in pattern.drums.lanes:
                assert len(lane.enabled) == len(lane.velocities) == len(lane.micro_offsets_ticks) == 16
                assert all((velocity > 0) == on for on, velocity in zip(lane.enabled, lane.velocities, strict=True))
                assert all(abs(offset) < STEP_TICKS for offset in lane.micro_offsets_ticks)
                assert lane.micro_offsets_ticks[0] >= 0

            end = 0
            for event in pattern.melody.events:
                assert event.start_tick >= end, "bass notes must not overlap"
                end = event.start_tick + event.duration_ticks
                assert all(0 <= bend.offset_ticks < event.duration_ticks for bend in event.pitch_bend)
            assert end <= pattern.melody.bars * BAR_TICKS

        bar = 0
        for clip in beat.playlist:
            assert clip.start_bar == bar
            bar += beat.patterns[clip.pattern].melody.bars


def test_prompt_words_are_followed():
    for seed in SEEDS:
        plan = plan_beat("Dark UK drill, 142.5 BPM, in F# minor", seed)
        assert (plan.tempo_bpm, plan.key_root, plan.key_mode) == (142.5, "F#", "minor")
        assert plan.patterns[1].snare[6] in "Xx"  # drill's late snare

        assert plan_beat("happy lofi", seed).key_mode == "major"
        assert not any(p.bass for p in plan_beat("trap drums only", seed).patterns)
        assert all(set(p.closed_hat + p.open_hat) == {"-"} for p in plan_beat("trap, no hats", seed).patterns)
        assert len(plan_beat("trap loop", seed).patterns) == 2


@pytest.mark.parametrize(
    ("prompt", "key"),
    [
        ("trap in C minor", ("C", "minor")),
        ("in Bb major", ("A#", "major")),
        ("Ebm drill", ("D#", "minor")),
        ("G sharp phrygian", ("G#", "phrygian")),
        ("key of a minor", ("A", "minor")),
        ("a major banger", None),
        ("a minimal beat", None),
        ("dam good", None),
        ("trap in C Minor", ("C", "minor")),
        ("D MAJOR house", ("D", "major")),
        ("remain a minor detail", None),
        ("in A minor", ("A", "minor")),
    ],
)
def test_find_key(prompt, key):
    assert find_key(prompt) == key


def test_built_in_bass_stays_in_key():
    for seed in SEEDS:
        plan = plan_beat("trap in C minor", seed)
        for note in (n for p in plan.patterns for n in p.bass):
            assert note.note % 12 in SCALE["minor"]
            assert note.glide_to is None or note.glide_to % 12 in SCALE["minor"]


def test_same_seed_gives_the_same_beat_and_another_seed_a_different_one():
    def make(seed):
        return render_beat(plan_beat("trap", seed), "builtin", seed)

    assert make(5) == make(5)
    assert make(5) != make(6)


def test_a_beat_is_humanized():
    beat = render_beat(plan_beat("boom bap", 1), "builtin", 1)
    lanes = {lane.id: lane for lane in beat.patterns[1].drums.lanes}
    hats = [v for v in lanes["closed_hat"].velocities if v]
    assert len(set(hats)) > 3
    assert beat.patterns[1].drums.swing_percent >= 57
    assert max(lanes["snare"].micro_offsets_ticks) > 0
    assert set(lanes["kick"].micro_offsets_ticks) == {0}


def test_values_out_of_range_are_repaired():
    notes = [bass_note(step=99), bass_note(step=2, length=50, note=200), bass_note(step=4, note=30, glide_to=99)]
    plan = make_plan(name="  \n ", bars=0, kick="X?x" + "x" * 30, bass=notes)
    plan.tempo_bpm, plan.swing_percent = 9999, -4
    plan.arrangement = [Section(pattern=7, repeats=1), Section(pattern=0, repeats=9999)]
    beat = render_beat(plan, "builtin", 0)

    pattern = beat.patterns[0]
    assert (beat.tempo_bpm, pattern.drums.swing_percent) == (300, 50)
    assert (pattern.name, pattern.melody.bars) == ("Pattern 1", 1)
    assert pattern.drums.lanes[0].enabled[:3] == [True, False, True]
    assert [(e.start_tick, e.duration_ticks, e.note) for e in pattern.melody.events] == [(480, 480, 60), (960, 960, 30)]
    assert pattern.melody.events[1].pitch_bend[-1].value == 8192
    assert len(beat.playlist) == 16


def test_glide():
    beat = render_beat(make_plan(bass=[bass_note(length=8, note=36, glide_to=41)]), "builtin", 0)
    bends = [(b.offset_ticks, b.value) for b in beat.patterns[0].melody.events[0].pitch_bend]
    assert bends == [(960, 0), (1200, round(5 * 8192 / 12))]


def test_bass_swings_with_the_drums():
    plan = make_plan(bass=[bass_note(step=3, length=1)])
    plan.swing_percent = 60
    assert render_beat(plan, "builtin", 0).patterns[0].melody.events[0].start_tick == 3 * STEP_TICKS + 48


def test_an_empty_beat_is_an_error():
    with pytest.raises(BackendError):
        render_beat(make_plan(kick=""), "builtin", 0)


def test_the_model_plays_the_drums():
    def grooves(prompt, seed=1):
        plan = plan_beat(prompt, seed, load_drummer())
        assert plan.uses_model()
        return plan

    plan = grooves("boom bap")
    assert plan == grooves("boom bap") != grooves("boom bap", 2)
    verse_a, verse_b = plan.patterns[1:3]
    assert verse_a.kick[:12] == verse_b.kick[:12]

    beat = render_beat(plan, "model", 1)
    for touches, lane in zip(verse_a.touches.values(), beat.patterns[1].drums.lanes, strict=True):
        assert [i for i, on in enumerate(lane.enabled) if on] == list(touches)
        assert all(lane.velocities[step] == touch.velocity for step, touch in touches.items())

    # The bass holds the kick, whoever plays it.
    assert {note.step for note in verse_a.bass if note.step < 16} == {
        i for i, c in enumerate(verse_a.kick) if c in "Xx"
    }


def test_prompt_words_reach_the_model():
    drummer = load_drummer()

    def hits(prompt):
        plans = [plan_beat(prompt, seed, drummer) for seed in SEEDS]
        return sum(len(steps) for plan in plans for steps in plan.patterns[1].touches.values())

    assert hits("minimal boom bap") < hits("boom bap") < hits("busy boom bap")
    assert plan_beat("straight boom bap", 1, drummer).swing_percent == 50

    beat = render_beat(plan_beat("boom bap, no hats", 1, drummer), "model", 1)
    assert not any(any(lane.enabled) for pattern in beat.patterns for lane in pattern.drums.lanes[2:])
    assert not plan_beat("boom bap, no drums", 1, drummer).uses_model()


def test_trap_keeps_its_backbeat_and_is_humanized():
    drummer = load_drummer()

    for seed in SEEDS:
        beat = render_beat(plan_beat("trap", seed, drummer), "model", seed)
        kick, snare, closed_hat, _ = beat.patterns[1].drums.lanes
        assert kick.enabled[0] and snare.enabled[8]
        # Its training loops are exactly on the grid, so the timing is added afterwards.
        assert any(closed_hat.micro_offsets_ticks)


def test_the_model_writes_a_melody_that_fits():
    clashes = downbeats = 0

    for seed in SEEDS:
        plan = plan_beat("trap in C minor", seed, load_drummer(), load_melodist())
        assert plan == plan_beat("trap in C minor", seed, load_drummer(), load_melodist())
        intro, verse_a, verse_b, hook_a, _ = plan.patterns
        assert intro.melody == verse_a.melody != hook_a.melody

        # The second half answers the first in the same rhythm, and ends in its own way.
        assert [n.step for n in verse_a.melody if n.step < 24] == [n.step for n in verse_b.melody if n.step < 24]

        for pattern in plan.patterns:
            roots = {note.step // 16: note.note for note in pattern.bass if note.step % 16 == 0}
            end = 0

            for note in pattern.melody:
                assert note.step >= end, "notes must not overlap"
                end = note.step + note.length
                assert end <= 2 * 16
                assert note.note % 12 in SCALE["minor"]
                assert note.step % 2 == 0
                assert 47 <= note.note <= 90

                if note.step % 16 == 0:
                    downbeats += 1
                    clashes += (note.note - roots[note.step // 16]) % 12 not in (0, 3, 4, 7)

    assert clashes < 0.2 * downbeats


def test_the_melody_is_rendered_above_the_bass():
    beat = render_beat(plan_beat("trap in C minor", 3, load_drummer(), load_melodist()), "model", 3)

    for pattern in beat.patterns:
        assert pattern.lead.events
        end = 0
        for event in pattern.lead.events:
            assert event.start_tick >= end
            end = event.start_tick + event.duration_ticks
        assert end <= pattern.melody.bars * BAR_TICKS


@pytest.mark.parametrize("prompt", ["trap, no melody", "trap drums only"])
def test_a_melody_can_be_left_out(prompt):
    assert not any(pattern.melody for pattern in plan_beat(prompt, 1, None, load_melodist()).patterns)


def test_every_style_and_mode_gets_a_melody():
    for style in STYLES:
        for mode in ("minor", "major", "dorian", "phrygian"):
            plan = plan_beat(f"{style.words[0]} in D {mode}", 1, None, load_melodist())
            assert all(len(pattern.melody) >= 2 for pattern in plan.patterns), (style.name, mode)


def test_melody_notes_out_of_range_are_repaired():
    notes = [melody_note(step=-1), melody_note(step=2, note=200, length=99), melody_note(step=4, note=1)]
    events = render_beat(make_plan(melody=notes), "builtin", 0).patterns[0].lead.events
    assert [event.note for event in events] == [96, 48]
    assert events[0].start_tick + events[0].duration_ticks <= events[1].start_tick
