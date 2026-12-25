"""Cuts the melodies of old, unprotected pieces out of PDMX:
`python -m ai_backend.training.melody_data PDMX.csv MIDI_FOLDER MELODIES.npz`.

PDMX is made of scores that users of MuseScore marked as public domain. Some of them are wrong about
that, so only traditional tunes and composers who died long ago are used, and no arrangements.
"""

import argparse
import csv
import hashlib
import re
from multiprocessing import get_context
from pathlib import Path

import mido
import numpy as np

from ai_backend.melody_model import BAR_STEPS, BARS, FIRST_NOTE, HIGHEST, HOLD, LOWEST, NO_BASS, STEPS

TRADITIONAL = re.compile(
    r"trad\.?|traditional|anon\.?|anonymous|tradicional|traditionell|traditionnel|unattributed|trad\. \w+"
    r"|traditional (irish|scottish|english|folk|folk song|tune|french|german|russian|jewish|klezmer|swedish|welsh)"
    r"|carolan|turlough o'?carolan|niel gow|nathaniel gow|william marshall"
)
LONG_DEAD = re.compile(
    r"johann sebastian bach|j\. ?s\. ?bach|beethoven|mozart|chopin|schubert|schumann|brahms|vivaldi|h[aä]ndel|haydn"
    r"|tchaikovsky|grieg|satie|liszt|mendelssohn|corelli|telemann|scarlatti|purcell|dowland|couperin|rameau|albinoni"
    r"|pachelbel|t[aá]rrega|fernando sor|giuliani|carulli|carcassi|clementi|czerny|burgm[uü]ller|dvo[rř][aá]k"
    r"|mussorgsky|borodin|faur[eé]|alb[eé]niz|granados|paganini|weiss|sanz|buxtehude|susato|diabelli|debussy"
)
SOMEBODY_ELSE = re.compile(
    r"\barr|feat|&| and |remix|/|transcri|adapt|after|based|style|theme by|inspired|meme", re.IGNORECASE
)
RECENT = re.compile(
    r"remix|meme|undertale|mario|zelda|anime|minecraft|pokemon|jazz|\barr|variation on|medley", re.IGNORECASE
)

# How much each note belongs to a key (Krumhansl and Kessler, 1982).
KEY_PROFILES = (
    np.array([6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17]),  # minor
    np.array([6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88]),  # major
)
PARTS = 20  # the first is for testing and the second for validation

Note = tuple[float, float, int]  # start and length in steps, and pitch
Phrase = tuple[np.ndarray, np.ndarray, int, int]  # tokens, bass of each bar, mode, part


def is_free(row: dict[str, str]) -> bool:
    if row["license_conflict"] != "False" or row["subset:all_valid"] != "True" or row["subset:deduplicated"] != "True":
        return False
    composer = row["composer_name"].lower().strip()
    if RECENT.search(f"{row['title']} {row['song_name']} {row['subtitle']}"):
        return False
    if TRADITIONAL.fullmatch(composer):
        return True
    return bool(LONG_DEAD.search(composer)) and not SOMEBODY_ELSE.search(composer)


def read_tracks(file: Path) -> list[list[Note]]:
    """The notes of each track, without drums. Empty unless every bar has two or four beats."""
    midi = mido.MidiFile(file)
    step = midi.ticks_per_beat / 4
    tracks, meters = [], set()

    for track in midi.tracks:
        tick = 0
        held: dict[int, int] = {}
        notes: list[Note] = []

        for event in track:
            tick += event.time
            if event.type == "time_signature":
                meters.add((event.numerator, event.denominator))
            elif event.type not in ("note_on", "note_off") or event.channel == 9:
                continue
            elif event.type == "note_on" and event.velocity > 0:
                held.setdefault(event.note, tick)
            elif event.note in held:
                start = held.pop(event.note)
                notes.append((start / step, (tick - start) / step, event.note))

        if notes:
            tracks.append(sorted(notes))

    return tracks if meters and meters <= {(4, 4), (2, 2), (2, 4)} else []


def find_key(notes: list[Note]) -> tuple[int, int]:
    """The tonic, and the mode as an index into MODES."""
    weight = np.zeros(12)
    for _, length, pitch in notes:
        weight[pitch % 12] += min(length, 8)
    fits = [
        (np.corrcoef(np.roll(profile, tonic), weight)[0, 1], tonic, mode)
        for tonic in range(12)
        for mode, profile in enumerate(KEY_PROFILES)
    ]
    _, tonic, mode = max(fits)
    return tonic, mode


def find_bass(notes: list[Note]) -> dict[int, int]:
    """The lowest pitch in the first half of each bar."""
    lowest: dict[int, int] = {}
    for start, length, pitch in notes:
        for bar in range(round(start) // BAR_STEPS, int((start + length - 0.5) // BAR_STEPS) + 1):
            if start < bar * BAR_STEPS + BAR_STEPS / 2:
                lowest[bar] = min(lowest.get(bar, 999), pitch)
    return lowest


def cut(piece: tuple[Path, str]) -> list[Phrase]:
    """Every four bars of the highest part of a piece, starting at every second bar."""
    file, title = piece
    try:
        tracks = read_tracks(file)
    except (OSError, ValueError, EOFError, KeyError, IndexError):
        return []
    if not tracks:
        return []

    everything = [note for track in tracks for note in track]
    tonic, mode = find_key(everything)
    part = int(hashlib.sha256(title.encode()).hexdigest(), 16) % PARTS

    lead = max(tracks, key=lambda track: np.mean([pitch for *_, pitch in track]))
    if np.mean([abs(start - round(start)) > 0.2 for start, *_ in lead]) > 0.1:
        return []  # triplets do not fit the steps

    highest: dict[int, tuple[int, int]] = {}  # length and pitch at each step
    for start, length, pitch in lead:
        if round(start) not in highest or pitch > highest[round(start)][1]:
            highest[round(start)] = (max(1, round(length)), pitch)

    has_bass = len(tracks) > 1 or len(lead) > 1.25 * len(highest)
    bass = find_bass(everything) if has_bass else {}
    phrases = []

    for first_bar in range(0, max(highest) // BAR_STEPS - 2, 2):
        begin = first_bar * BAR_STEPS
        steps = [step for step in sorted(highest) if begin <= step < begin + STEPS]
        if not 6 <= len(steps) <= 48:
            continue

        middle = float(np.median([highest[step][1] for step in steps]))
        if has_bass:
            steps = [step for step in steps if highest[step][1] >= middle - 9]  # the rest is accompaniment
        pitches = np.array([highest[step][1] for step in steps])
        relative = pitches - (tonic + 12 * round((pitches.mean() - tonic - 6) / 12))
        if relative.min() < LOWEST or relative.max() > HIGHEST:
            continue
        if np.unique(relative, return_counts=True)[1].max() > 0.8 * len(relative):
            continue  # one note over and over

        tokens = np.zeros(STEPS, np.int8)
        ends = [*steps[1:], begin + STEPS]
        for step, end, pitch in zip(steps, ends, relative, strict=True):
            start = step - begin
            tokens[start] = pitch - LOWEST + FIRST_NOTE
            tokens[start + 1 : min(end - begin, start + highest[step][0])] = HOLD

        roots = [bass.get(bar, 999) for bar in range(first_bar, first_bar + BARS)]
        heard = [(root - tonic) % 12 if root <= middle - 7 else NO_BASS for root in roots]
        phrases.append((tokens, np.array(heard, np.int8), mode, part))

    return phrases


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("table", type=Path, help="PDMX.csv")
    parser.add_argument("midi", type=Path, help="the folder in which mid.tar.gz was unpacked")
    parser.add_argument("output", type=Path)
    options = parser.parse_args()

    with options.table.open(encoding="utf-8", newline="") as file:
        # Pieces with the same title stay in the same part, because they may be the same tune.
        pieces = [
            (options.midi / row["mid"], re.sub(r"[^a-z]", "", row["title"].lower()))
            for row in csv.DictReader(file)
            if is_free(row)
        ]

    with get_context("spawn").Pool() as pool:
        phrases = [phrase for found in pool.imap(cut, pieces, chunksize=20) for phrase in found]

    tokens, bass, mode, split = (np.array(values) for values in zip(*phrases, strict=True))
    _, unique = np.unique(tokens, axis=0, return_index=True)
    np.savez_compressed(
        options.output, tokens=tokens[unique], bass=bass[unique], mode=mode[unique], split=split[unique]
    )
    print(f"{len(unique)} melodies from {len(pieces)} pieces")


if __name__ == "__main__":
    main()
