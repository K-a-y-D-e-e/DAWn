"""Splits a track into its instruments with Demucs, if the user has installed it.

It is optional because it is a very large download, and needs minutes for each track without a
fast graphics card.
"""

import importlib.util
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
import soundfile

from .errors import BackendError

MODEL = "htdemucs"
TIMEOUT_SECONDS = 30 * 60

Stem = tuple[np.ndarray, int]


def is_available() -> bool:
    return importlib.util.find_spec("demucs") is not None


def separate(file: Path) -> tuple[Stem, Stem]:
    """The drums, and the bass and other instruments together. Vocals are left out."""
    with tempfile.TemporaryDirectory(prefix="ai-daw-") as folder:
        command = [sys.executable, "-m", "demucs", "-n", MODEL, "-o", folder, "--filename", "{stem}.{ext}"]

        try:
            subprocess.run(
                [*command, "--", str(file.resolve())], check=True, capture_output=True, timeout=TIMEOUT_SECONDS
            )
            stems = {stem: _read(Path(folder) / MODEL / f"{stem}.wav") for stem in ("drums", "bass", "other")}
        except (subprocess.SubprocessError, OSError) as error:
            raise BackendError(502, "separation_failed", "Demucs could not separate this track.") from error

    (bass, rate), (other, _) = stems["bass"], stems["other"]
    return stems["drums"], (bass + other, rate)


def _read(file: Path) -> Stem:
    audio, rate = soundfile.read(file, dtype="float32", always_2d=True)
    return audio.mean(axis=1), rate
