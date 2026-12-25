"""Plans a beat offline, from genre knowledge and the words of the prompt. It is not a language
model: it knows genres, moods, tempo, key and a few instructions, and ignores the rest.
"""

import random
import re
from dataclasses import replace

from .drummer import Drummer, Groove
from .melodist import Melodist, Phrase
from .models import STEPS, Mode, Root
from .plan import BassNote, BeatPlan, MelodyNote, PatternPlan, Section
from .styles import STYLES, Style

ROOTS: tuple[Root, ...] = ("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")
SCALES: dict[Mode, tuple[int, ...]] = {
    "major": (0, 2, 4, 5, 7, 9, 11),
    "minor": (0, 2, 3, 5, 7, 8, 10),
    "dorian": (0, 2, 3, 5, 7, 9, 10),
    "phrygian": (0, 1, 3, 5, 7, 8, 10),
}

DARK_WORDS = ("dark", "sinister", "evil", "scary", "menacing", "aggressive", "angry", "hard", "gritty")
SAD_WORDS = ("sad", "melancholic", "melancholy", "emotional", "lonely", "moody", "heartbreak")
BRIGHT_WORDS = ("happy", "uplifting", "bright", "joyful", "sunny", "feel good", "cheerful")
SPARSE_WORDS = ("sparse", "minimal", "simple", "stripped", "empty", "spacious")
BUSY_WORDS = ("busy", "complex", "energetic", "hype", "intense", "bouncy", "aggressive")
NO_MELODY_WORDS = ("no melody", "without melody", "without a melody", "drums only", "only drums", "drums and bass only")
LOOP_WORDS = ("loop", "just a pattern", "one pattern")

MODE_NAMES: dict[str, Mode] = {
    "m": "minor",
    "min": "minor",
    "minor": "minor",
    "maj": "major",
    "major": "major",
    "dorian": "dorian",
    "phrygian": "phrygian",
}
KEY_PATTERN = re.compile(
    r"(?<![A-Za-z])([A-Ga-g])\s?(#|♯|b|♭|sharp|flat)?\s?((?i:minor|min|major|maj|dorian|phrygian)|m)(?![A-Za-z])"
)


def _has(text: str, words: tuple[str, ...]) -> bool:
    return any(re.search(rf"(?<![a-z0-9]){re.escape(word)}(?![a-z0-9])", text) for word in words)


def find_style(text: str, rng: random.Random) -> Style:
    """The genre with the longest name in the text, so that "uk drill" wins over "808"."""
    best: Style | None = None
    best_length = 0

    for style in STYLES:
        for word in style.words:
            if len(word) > best_length and _has(text, (word,)):
                best, best_length = style, len(word)

    # Without a genre, stay with the styles that this workstation's 808 suits.
    return best or rng.choice(STYLES[:3])


def find_tempo(text: str) -> float | None:
    match = re.search(r"(?<![\d.])(\d{2,3}(?:\.\d)?)\s*bpm", text)
    return float(match.group(1)) if match and 20 <= float(match.group(1)) <= 300 else None


def find_key(prompt: str) -> tuple[Root, Mode] | None:
    for match in KEY_PATTERN.finditer(prompt):
        letter, accidental, quality = match.groups()

        # "a major" and "a minor" are more often ordinary words than the key of A.
        if letter == "a" and not accidental and not re.search(r"\b(key of|in)\s*$", prompt[: match.start()], re.I):
            continue

        index = ROOTS.index(letter.upper())  # type: ignore[arg-type]
        index += {"#": 1, "♯": 1, "sharp": 1, "b": -1, "♭": -1, "flat": -1}.get(accidental or "", 0)
        return ROOTS[index % 12], MODE_NAMES[quality.lower()]

    return None


def _thin(steps: str) -> str:
    """Leaves out the quiet hits and the ones between the eighths."""
    return "".join("-" if c == "g" or (c != "-" and i % 2) else c for i, c in enumerate(steps))


def _add(steps: str, hits: str) -> str:
    return "".join(b if a == "-" else a for a, b in zip(steps, hits, strict=True))


class _Bass:
    """Writes the bass line of a phrase, one chord for each bar."""

    def __init__(self, root: Root, mode: Mode, style: Style, rng: random.Random) -> None:
        self._scale = SCALES[mode]
        # Between F1 and E2, where an 808 is both deep and audible on small speakers.
        self._tonic = 29 + (ROOTS.index(root) - 5) % 12
        self._style = style
        self._rng = rng

    def _pitch(self, degree: int) -> int:
        octave, step = divmod(degree, 7)
        return self._tonic + 12 * octave + self._scale[step]

    def _root_of(self, degree: int) -> int:
        note = self._pitch(degree)
        return note - 12 if note > 41 else note

    def write(self, degrees: tuple[int, ...], rhythm: str, busy: bool) -> list[BassNote]:
        rng = self._rng
        hits = [i for i, c in enumerate(rhythm) if c in "Xx"] or [0]
        notes: list[BassNote] = []

        for bar, degree in enumerate(degrees):
            root = self._root_of(degree)
            following = self._root_of(degrees[(bar + 1) % len(degrees)])

            for i, step in enumerate(hits):
                gap = (hits[i + 1] if i + 1 < len(hits) else STEPS) - step
                length = min(gap, 8) if self._style.sustained else min(gap, 2)
                pitch = root
                chance = rng.random()

                # The first note of a bar states the chord. Later ones may move away from it.
                if i > 0 and chance < (0.4 if busy else 0.2):
                    pitch = root + rng.choice((12, 7, 12) if self._has_fifth(root) else (12,))

                glide = None

                if length >= 2 and rng.random() < self._style.glide_chance and i > 0:
                    is_last = i == len(hits) - 1
                    glide = following if is_last and following != pitch else pitch + (12 if pitch < 41 else -12)

                notes.append(
                    BassNote(step=bar * STEPS + step, length=length, note=pitch, accent=i == 0, glide_to=glide)
                )

        return notes

    def _has_fifth(self, root: int) -> bool:
        return (root + 7 - self._tonic) % 12 in self._scale


def plan_beat(prompt: str, seed: int, drummer: Drummer | None = None, melodist: Melodist | None = None) -> BeatPlan:
    """With a `drummer`, the trained model plays the drums of a genre that it has learned. There is
    only a melody with a `melodist`.
    """
    rng = random.Random(seed)
    text = prompt.lower()
    style = find_style(text, rng)
    sparse = _has(text, SPARSE_WORDS)
    busy = _has(text, BUSY_WORDS) and not sparse

    mode: Mode = rng.choice(style.modes)
    if _has(text, BRIGHT_WORDS):
        mode = "major"
    elif _has(text, DARK_WORDS):
        mode = rng.choice(("minor", "phrygian"))
    elif _has(text, SAD_WORDS):
        mode = "minor"

    root, mode = find_key(prompt) or (rng.choice(ROOTS), mode)

    low, high = style.tempo
    if _has(text, ("slow", "slower")):
        high = low + (high - low) // 3
    elif _has(text, ("fast", "faster")):
        low = high - (high - low) // 3

    tempo = find_tempo(text) or rng.randint(low, high)

    # Two grooves: a restrained one for the verse, and a fuller one for the hook.
    kick_a = rng.choice(style.kicks)
    kick_b = rng.choice([k for k in style.kicks if k != kick_a] or [kick_a])
    snare = rng.choice(style.snares)
    hat_a, hat_b = style.closed_hats[0], rng.choice(style.closed_hats[1:] or style.closed_hats)
    open_a, open_b = style.open_hats[0], rng.choice(style.open_hats)

    silent = "-" * STEPS

    if sparse:
        kick_b, hat_a, hat_b, snare = kick_a, _thin(hat_a), _thin(hat_b), snare.replace("g", "-")
    if busy:
        hat_a, kick_b = hat_b, _add(kick_b, rng.choice(("-------------x--", "-----x----------")))

    straight = _has(text, ("straight",))
    swing: float = 50 if straight else rng.randint(*style.swing)
    pickup = silent if sparse else rng.choice(("-------------g-g", "---------------g", "-------g-----g--"))
    extra_kick = silent if sparse else rng.choice(("--------------x-", "-------------x--"))
    # A phrase is four bars: an A pattern, then a B pattern that leads back with extra hits.
    verse_a = Groove(kick_a, snare, hat_a, open_a)
    verse_b = Groove(kick_a, _add(snare, pickup), hat_a, open_a)
    hook_a = Groove(kick_b, snare, hat_b, open_b)
    hook_b = Groove(_add(kick_b, extra_kick), _add(snare, pickup), hat_b, open_b)

    if drummer and style.drummer_style:
        played = drummer.play(style.drummer_style, tempo, -1 if sparse else int(busy), straight, seed)
        verse_a, verse_b, hook_a, hook_b = played.grooves
        swing = swing if played.swing_percent is None else played.swing_percent

    no_bass = _has(text, ("no bass", "no 808", "no 808s", "without bass", "without 808", "drums only", "only drums"))
    no_drums = _has(text, ("no drums", "without drums", "drumless"))

    grooves = [verse_a, verse_b, hook_a, hook_b]

    if _has(text, ("no hats", "no hi-hats", "no hi hats", "without hats")):
        grooves = [replace(groove, closed_hat=silent, open_hat=silent) for groove in grooves]
    if no_drums:
        grooves = [Groove(silent, silent, silent, silent)] * 4

    verse_a, verse_b, hook_a, hook_b = grooves

    moves = rng.choice(style.progressions)
    bass = _Bass(root, mode, style, rng)

    def write_bass(degrees: tuple[int, ...], kick: str, lively: bool) -> list[BassNote]:
        if no_bass:
            return []
        followed = kick if kick != silent else style.kicks[0]
        return bass.write(degrees, rng.choice(style.bass_rhythms) if style.bass_rhythms else followed, lively)

    def write_melody(more: int, part: int) -> tuple[list[MelodyNote], list[MelodyNote]]:
        if not melodist or _has(text, NO_MELODY_WORDS):
            return [], []
        chords = tuple(SCALES[mode][degree % 7] for degree in moves)
        count = style.melody_notes + more + (-4 if sparse else 4 if busy else 0)
        # From G#3 to G4, so that most notes are in the octave above middle C.
        tonic = 56 + (ROOTS.index(root) - 8) % 12
        notes = melodist.write(Phrase(SCALES[mode], chords, count, style.melody_on_eighths), tonic, 2 * seed + part)
        half = 2 * STEPS
        # A pattern is half the phrase, so a note that is held across the middle ends there.
        first = [
            note.model_copy(update={"length": min(note.length, half - note.step)}) for note in notes if note.step < half
        ]
        return first, [note.model_copy(update={"step": note.step - half}) for note in notes if note.step >= half]

    def pattern(name: str, groove: Groove, notes: list[BassNote], melody: list[MelodyNote]) -> PatternPlan:
        return PatternPlan(
            name=name,
            bars=2,
            kick=groove.kick,
            snare=groove.snare,
            closed_hat=groove.closed_hat,
            open_hat=groove.open_hat,
            touches=groove.touches,
            bass=notes,
            melody=melody,
        )

    verse = write_bass(moves[:2], verse_a.kick, busy), write_bass(moves[2:], verse_a.kick, busy)
    hook = write_bass(moves[:2], hook_a.kick, not sparse), write_bass(moves[2:], hook_a.kick, not sparse)
    intro_bass = (
        []
        if no_bass
        else [
            BassNote(step=bar * STEPS, length=12, note=note.note, accent=False, glide_to=None)
            for bar in range(2)
            for note in [bass.write((moves[0], moves[1]), "x" + silent[1:], False)[bar]]
        ]
    )

    verse_melody, hook_melody = write_melody(0, 0), write_melody(3, 1)

    intro_hat = _thin(verse_a.closed_hat)
    patterns = [
        pattern(
            "Intro",
            replace(verse_a, kick=silent, snare=silent, closed_hat=intro_hat, open_hat=silent),
            intro_bass,
            verse_melody[0],
        ),
        pattern("Verse A", verse_a, verse[0], verse_melody[0]),
        pattern("Verse B", verse_b, verse[1], verse_melody[1]),
        pattern("Hook A", hook_a, hook[0], hook_melody[0]),
        pattern("Hook B", hook_b, hook[1], hook_melody[1]),
    ]

    if _has(text, LOOP_WORDS):
        patterns = patterns[3:]
        order = [(0, 1), (1, 1)]
    else:
        phrase_verse, phrase_hook = [(1, 1), (2, 1)] * 2, [(3, 1), (4, 1)] * 2
        order = [(0, 2), *phrase_verse, *phrase_hook, *phrase_verse, *phrase_hook, (0, 2)]

    return BeatPlan(
        title=rng.choice(style.titles),
        tempo_bpm=tempo,
        key_root=root,
        key_mode=mode,
        swing_percent=swing,
        feel=style.feel,
        patterns=patterns,
        arrangement=[Section(pattern=index, repeats=repeats) for index, repeats in order],
    )
