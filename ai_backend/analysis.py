"""Finds the tempo, key, chords and drum groove of a reference track.

It assumes a steady tempo in 4/4, as in music made in a workstation. It describes the track, and
never returns any of its audio or its melody.
"""

import warnings
from dataclasses import dataclass
from pathlib import Path

import librosa
import numpy as np

from . import separation
from .errors import BackendError
from .models import LANE_NOTES, STEP_TICKS, STEPS, Analysis, Chord, Key, KeyGuess, Lane, LaneId, Mode, StepPattern

MIN_SECONDS, MAX_SECONDS = 8, 15 * 60
RATE = 22050
HOP = 128  # about 6 ms

NOTE_NAMES = ("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")

# How well each note fits a key, from Temperley's study of real music, and the notes of its scale.
MAJOR_PROFILE = (0.748, 0.060, 0.488, 0.082, 0.670, 0.460, 0.096, 0.715, 0.104, 0.366, 0.057, 0.400)
MINOR_PROFILE = (0.712, 0.084, 0.474, 0.618, 0.049, 0.460, 0.105, 0.747, 0.404, 0.067, 0.133, 0.330)
DORIAN_PROFILE = (*MINOR_PROFILE[:8], MINOR_PROFILE[9], MINOR_PROFILE[8], *MINOR_PROFILE[10:])
KEYS: dict[Mode, tuple[tuple[float, ...], set[int]]] = {
    "major": (MAJOR_PROFILE, {0, 2, 4, 5, 7, 9, 11}),
    "minor": (MINOR_PROFILE, {0, 2, 3, 5, 7, 8, 10}),
    "dorian": (DORIAN_PROFILE, {0, 2, 3, 5, 7, 9, 10}),
}

# In Hz. A hit has to be heard in every band of its drum at once. This tells a kick from a bass
# note, and a snare, which has both a body and noise, from a kick or a hat.
BANDS: dict[LaneId, tuple[tuple[float, float], ...]] = {
    "kick": ((30, 110), (110, 300)),
    "snare": ((150, 500), (2000, 5000)),
    "closed_hat": ((7000, 11000),),
}

HIT = 0.45  # of an ordinary hit; anything quieter is probably another instrument

Envelopes = dict[LaneId, np.ndarray]


@dataclass(frozen=True)
class Grid:
    """Where the beats are. `start` is the time of the first downbeat, in seconds."""

    bpm: float
    start: float
    steadiness: float  # 0-1

    @property
    def beat(self) -> float:
        return 60 / self.bpm


def analyze(path: str) -> Analysis:
    file = Path(path)
    audio = _load(file)
    stems = separation.separate(file) if separation.is_available() else None

    if stems is None:
        harmonic, drums = librosa.effects.hpss(audio, margin=(3.0, 1.5))
        # The low end of a kick counts as harmonic, so it is taken from the whole track.
        low = audio
    else:
        drums, harmonic = (_resample(stem) for stem in stems)
        low = drums

    envelopes = _find_hits(drums, low)

    if sum(len(_find_peaks(envelope, HIT)) for envelope in envelopes.values()) < 8:
        raise BackendError(422, "no_rhythm", "No drums or rhythm were found in this file.")

    chroma = librosa.feature.chroma_cqt(y=harmonic, sr=RATE, hop_length=1024, bins_per_octave=36)
    bass = librosa.feature.chroma_cqt(
        y=harmonic, sr=RATE, hop_length=1024, bins_per_octave=36, fmin=librosa.note_to_hz("C1"), n_octaves=3
    )
    grid = _find_grid(envelopes, chroma, bass)
    chords = _find_chords(grid, chroma, bass)

    return Analysis(
        duration_seconds=round(len(audio) / RATE, 2),
        tempo_bpm=grid.bpm,
        tempo_steadiness=round(grid.steadiness, 2),
        first_downbeat_seconds=round(grid.start, 3),
        keys=_find_keys(chroma, bass, chords),
        chords=chords,
        groove=_find_groove(grid, envelopes),
        separated=stems is not None,
    )


def _load(file: Path) -> np.ndarray:
    if not file.is_file():
        raise BackendError(404, "file_not_found", "The file does not exist.")

    try:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            audio, _ = librosa.load(file, sr=RATE, mono=True, duration=MAX_SECONDS + 1)
    except Exception as error:
        raise BackendError(
            422, "unreadable_file", "This file cannot be read. Use a WAV, MP3, FLAC or OGG file."
        ) from error

    if not MIN_SECONDS <= len(audio) / RATE <= MAX_SECONDS:
        raise BackendError(422, "wrong_length", "Choose a file between 8 seconds and 15 minutes long.")

    peak = float(np.max(np.abs(audio)))

    if not np.isfinite(peak) or peak < 1e-4:
        raise BackendError(422, "silent_file", "This file is silent.")

    return audio / peak


def _resample(stem: tuple[np.ndarray, int]) -> np.ndarray:
    audio, rate = stem
    return librosa.resample(audio, orig_sr=rate, target_sr=RATE)


def _find_hits(drums: np.ndarray, low: np.ndarray) -> Envelopes:
    """How strongly each drum is being hit over time. An ordinary hit is a peak of about 1."""
    spectra = [np.abs(librosa.stft(audio, n_fft=1024, hop_length=HOP)) for audio in (drums, low)]
    frequencies = librosa.fft_frequencies(sr=RATE, n_fft=1024)
    loudest = float(np.sqrt((spectra[1] ** 2).sum(axis=0)).max())
    envelopes: Envelopes = {}

    for lane, bands in BANDS.items():
        rises = []
        for bottom, top in bands:
            spectrum = spectra[1] if top <= 110 else spectra[0]
            level = np.sqrt((spectrum[(frequencies >= bottom) & (frequencies <= top)] ** 2).sum(axis=0))
            # Over 4 frames, because a hit takes that long to fill the window.
            rises.append(np.pad(np.maximum(0, level[4:] - level[:-4]), 2))

        hits = np.prod(rises, axis=0) ** (1 / len(rises))
        hits[hits < 0.002 * loudest] = 0  # the noise of an unused band
        peaks = _find_peaks(hits)

        if lane == "closed_hat":  # a snare sounds in this band too, and louder
            peaks = peaks[~_is_near(peaks, _find_peaks(envelopes["snare"], HIT))]

        strengths = hits[peaks]
        # The quietest peaks are other instruments.
        ordinary = float(np.median(strengths[strengths > 0.3 * np.percentile(strengths, 95)])) if len(peaks) else 1.0
        envelopes[lane] = hits / ordinary

    return envelopes


def _find_peaks(envelope: np.ndarray, lowest: float = 0.0) -> np.ndarray:
    reach = 5  # about 30 ms on each side
    windows = np.lib.stride_tricks.sliding_window_view(np.pad(envelope, reach), 2 * reach + 1)
    return np.flatnonzero((envelope >= windows.max(axis=1)) & (envelope > max(lowest, 1e-3 * float(envelope.max()))))


def _is_near(frames: np.ndarray, others: np.ndarray) -> np.ndarray:
    """Whether each frame is within about 25 ms of any of the others."""
    if len(others) == 0:
        return np.zeros(len(frames), bool)
    return np.abs(frames[:, None] - others[None, :]).min(axis=1) <= 4


def _find_grid(envelopes: Envelopes, chroma: np.ndarray, bass: np.ndarray) -> Grid:
    combined = np.sum([np.minimum(envelope, 1.5) for envelope in envelopes.values()], axis=0)
    times = np.arange(len(combined)) * HOP / RATE
    seconds = times[-1]

    guess = float(np.atleast_1d(librosa.feature.tempo(onset_envelope=combined, sr=RATE, hop_length=HOP))[0])

    def strength(bpm: np.ndarray) -> np.ndarray:
        """How well the hits line up with a steady pulse, on beats, eighths and sixteenths."""
        frames = np.flatnonzero(combined > 0.05)
        weights, at = combined[frames], times[frames]
        total = np.zeros(len(bpm))
        for multiple in (1, 2, 4):
            for part in range(0, len(bpm), 64):
                turns = np.outer(bpm[part : part + 64] * multiple / 60, at)
                total[part : part + 64] += np.abs(np.exp(-2j * np.pi * turns) @ weights)
        return total / (3 * weights.sum())

    # The first guess can be a multiple of the pulse, such as two thirds of it.
    centres = [guess * ratio for ratio in (1, 2, 0.5, 1.5, 2 / 3, 4 / 3, 0.75)]
    best_score, bpm = -1.0, guess
    step = min(0.1, 6 / seconds)

    for centre in {round(_into_range(c), 3) for c in centres}:
        options = np.arange(centre * 0.96, centre * 1.04, step)
        scores = strength(options)
        index = int(np.argmax(scores))
        if scores[index] > best_score * 1.02:
            best_score, bpm = float(scores[index]), float(options[index])

    fine = np.arange(bpm - step, bpm + step, step / 25)
    bpm = float(fine[int(np.argmax(strength(fine)))])

    # Most tracks are made at a whole number.
    if abs(bpm - round(bpm)) < max(0.03, 1.5 / seconds):
        bpm = float(round(bpm))

    bpm = round(_choose_octave(bpm, envelopes), 2)
    start = _find_downbeat(bpm, envelopes, chroma, bass)
    return Grid(bpm, start, min(1.0, best_score / 0.6))


def _choose_octave(bpm: float, envelopes: Envelopes) -> float:
    """Slow and fast readings of a pulse can both fit. Hats are usually played on every eighth."""
    hats = _find_peaks(envelopes["closed_hat"], HIT)

    if len(hats) < 8:
        return bpm

    interval = float(np.median(np.diff(hats))) * HOP / RATE
    options = [option for option in (bpm / 2, bpm, bpm * 2) if 75 <= option < 180]
    return min(options, key=lambda option: abs(np.log2(interval * option / 60 * 2)))


def _into_range(bpm: float) -> float:
    while bpm < 75:
        bpm *= 2
    while bpm >= 180:
        bpm /= 2
    return bpm


def _find_downbeat(bpm: float, envelopes: Envelopes, chroma: np.ndarray, bass: np.ndarray) -> float:
    beat = 60 / bpm
    bins = 96  # for each beat
    times = np.arange(len(envelopes["kick"])) * HOP / RATE
    position = np.round(times / beat * bins).astype(int) % (4 * bins)

    def fold(envelope: np.ndarray) -> np.ndarray:
        """The average of a bar."""
        total = np.bincount(position, np.minimum(envelope, 2.0), 4 * bins)
        average = total / np.maximum(1, np.bincount(position, minlength=4 * bins))
        kernel = np.array([1, 2, 3, 2, 1]) / 9
        return np.convolve(np.concatenate([average[-2:], average, average[:2]]), kernel, "valid")

    folded = {lane: fold(envelope) for lane, envelope in envelopes.items()}

    # First where the eighths are, and then which of the 8 in a bar is the first.
    half = bins // 2
    in_eighth = (2 * folded["kick"] + 2 * folded["snare"] + folded["closed_hat"]).reshape(8, half).sum(axis=0)
    phase = int(np.argmax(in_eighth))
    first = phase / bins * beat

    # It is where the harmony changes, and often has a kick, but never a snare.
    harmony = np.concatenate([chroma, bass])
    harmony = harmony / (np.linalg.norm(harmony, axis=0) + 1e-6)
    change = np.zeros(8)
    frame = RATE / 1024

    for index in range(2, int((harmony.shape[1] / frame - first) / beat * 2) - 2):
        at = first + index * beat / 2
        before = harmony[:, int((at - beat) * frame) : int(at * frame)]
        after = harmony[:, int(at * frame) + 1 : int((at + beat) * frame) + 1]
        change[index % 8] += float(np.linalg.norm(before.mean(axis=1) - after.mean(axis=1)))

    def at_eighths(values: np.ndarray) -> np.ndarray:
        return values[phase + np.arange(8) * half]

    def share(values: np.ndarray) -> np.ndarray:
        return values / (values.max() + 1e-9)

    score = share(at_eighths(folded["kick"])) - share(at_eighths(folded["snare"])) + 2 * share(change)
    return first + int(np.argmax(score)) * beat / 2


def _find_keys(chroma: np.ndarray, bass: np.ndarray, chords: list[Chord]) -> list[KeyGuess]:
    """The three likeliest keys. Keys that share their notes, such as A minor and C major, are easily confused."""
    notes = chroma.mean(axis=1) + 0.5 * bass.mean(axis=1)
    beats = sum(chord.beats for chord in chords)
    shares = [
        (NOTE_NAMES.index(chord.name.removesuffix("m")), chord.name[-1] == "m", chord.beats / beats) for chord in chords
    ]
    scores = []

    for root in range(12):
        for mode, (profile, scale) in KEYS.items():
            fit = float(np.corrcoef(np.roll(notes, -root), profile)[0, 1])
            if mode == "dorian":  # rarer, so it needs a reason
                fit -= 0.1

            for index, (chord, is_minor, share) in enumerate(shares):
                tones = {(chord - root + step) % 12 for step in (0, 3 if is_minor else 4, 7)}
                if tones <= scale:
                    fit += 0.3 * share
                # A track usually starts with the chord of its key, and returns to it.
                if chord == root and is_minor == (mode != "major"):
                    fit += 0.3 * share + (0.15 if index == 0 else 0)

            scores.append((fit, root, mode))

    scores.sort(reverse=True)
    weights = np.exp(12 * np.array([score for score, _, _ in scores]))
    weights /= weights.sum()
    return [
        KeyGuess(key=Key.model_validate({"root": NOTE_NAMES[root], "mode": mode}), confidence=round(float(weight), 2))
        for weight, (_, root, mode) in zip(weights[:3], scores[:3], strict=True)
    ]


def _find_chords(grid: Grid, chroma: np.ndarray, bass: np.ndarray) -> list[Chord]:
    """The likeliest major or minor chord of each half bar, where one chord is likelier to stay than to change."""
    frame = RATE / 1024
    length = 2 * grid.beat
    count = int((chroma.shape[1] / frame - grid.start) / length)

    if count < 1:
        return []

    names, templates = [], []
    for root in range(12):
        for suffix, third in (("", 4), ("m", 3)):
            template = np.zeros(24)
            template[[root, (root + third) % 12, (root + 7) % 12]] = 1.0, 0.9, 0.9
            template[12 + root] = 0.8
            names.append(NOTE_NAMES[root] + suffix)
            templates.append(template / np.linalg.norm(template))

    segments = np.zeros((count, 24))
    levels = np.zeros(count)
    for index in range(count):
        part = slice(
            int((grid.start + index * length) * frame), max(1, int((grid.start + (index + 1) * length) * frame))
        )
        # The median ignores drum hits, which are short.
        notes = np.concatenate([np.median(chroma[:, part], axis=1), np.median(bass[:, part], axis=1)])
        levels[index] = np.linalg.norm(notes)
        segments[index] = notes / (levels[index] + 1e-6)

    fit = 10 * segments @ np.array(templates).T
    change_cost = np.where(np.arange(count) % 2 == 0, 0.7, 1.4)  # chords rarely change in the middle of a bar

    best = fit[0].copy()
    came_from = np.zeros((count, 24), int)
    for index in range(1, count):
        other = int(np.argmax(best))
        stays = best >= best[other] - change_cost[index]
        came_from[index] = np.where(stays, np.arange(24), other)
        best = np.maximum(best, best[other] - change_cost[index]) + fit[index]

    path = [int(np.argmax(best))]
    for index in range(count - 1, 0, -1):
        path.append(int(came_from[index][path[-1]]))
    path.reverse()

    chords: list[Chord] = []
    for index, chord in enumerate(path):
        if chords and chords[-1].name == names[chord]:
            chords[-1].beats += 2
        else:
            chords.append(Chord(name=names[chord], start_beat=index * 2, beats=2))
    return chords


def _guess_hidden_hats(enabled: list[bool], velocities: list[int], snares: list[bool]) -> None:
    """A snare hides the hat below it, so that hat follows the ones an eighth before and after it."""
    for step in range(STEPS):
        if snares[step]:
            near = [(step + by) % STEPS for by in (-2, 2)]
            heard = [velocities[other] for other in near if enabled[other] and not snares[other]]
            enabled[step] = bool(heard)
            velocities[step] = sum(heard) // len(heard) if heard else 0


def _find_groove(grid: Grid, envelopes: Envelopes) -> StepPattern:
    """The typical bar: each step that is played in at least half of the bars that have drums."""
    ticks_per_second = 960 / grid.beat
    found: dict[LaneId, tuple[np.ndarray, np.ndarray, np.ndarray]] = {}

    for lane, envelope in envelopes.items():
        peaks = _find_peaks(envelope, HIT)
        ticks = (peaks * HOP / RATE - grid.start) * ticks_per_second
        steps = np.round(ticks / STEP_TICKS).astype(int)
        found[lane] = steps, ticks - steps * STEP_TICKS, envelope[peaks]

    # Swing moves every second step by the same amount, in all lanes.
    odd = np.concatenate([late[steps % 2 == 1] for steps, late, _ in found.values()])
    even = np.concatenate([late[steps % 2 == 0] for steps, late, _ in found.values()])
    base = float(np.median(even)) if len(even) else 0.0
    swing_ticks = float(np.clip(np.median(odd) - base, 0, STEP_TICKS / 2)) if len(odd) else 0.0
    swing_ticks = swing_ticks if swing_ticks > 8 else 0.0  # less than can be measured

    lanes: list[Lane] = []
    for lane in LANE_NOTES:
        enabled, velocities, offsets = [False] * STEPS, [0] * STEPS, [0] * STEPS

        if lane in found:
            steps, late, strengths = found[lane]
            bars = np.floor_divide(steps, STEPS)
            _, counts = np.unique(bars, return_counts=True)
            active = int((counts >= np.median(counts) / 2).sum()) if len(counts) else 0

            for step in range(STEPS):
                here = steps % STEPS == step
                if active == 0 or len(np.unique(bars[here])) < active / 2:
                    continue

                enabled[step] = True
                velocities[step] = int(np.clip(round(100 * float(np.median(strengths[here])) ** 0.5), 35, 120))
                offset = float(np.median(late[here])) - base - (swing_ticks if step % 2 else 0)
                offsets[step] = int(np.clip(round(offset), -60, 60)) if abs(offset) > 8 else 0

        if lane == "closed_hat":
            _guess_hidden_hats(enabled, velocities, lanes[-1].enabled)

        lanes.append(
            Lane(
                id=lane,
                midi_note=LANE_NOTES[lane],
                enabled=enabled,
                velocities=velocities,
                micro_offsets_ticks=offsets,
            )
        )

    return StepPattern(swing_percent=round(50 + 100 * swing_ticks / (2 * STEP_TICKS), 1), lanes=lanes)
